//! Isolated, non-blocking background worker for Luau device modules.
//!
//! All subprocess IPC and HID I/O execute off the `egui` UI thread with
//! latest-wins coalescing for live lighting and DPI commits, plus `catch_unwind`
//! isolation so a crashing or hung module never crashes or freezes Perry.

use perry_sdk::{
    ApplyMode, ControlBindingState, ControlsDescriptor, DeviceCategory, DeviceConnectionInfo,
    DeviceInstance, DiagnosticReport, HostInputRule, LightingDescriptor, MacroDef,
    MaintenanceActionSpec, ModuleCapabilities, ModuleManifest, PerfSectionSpec, TelemetryFrame,
};
use serde_json::Value;
use std::collections::VecDeque;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{self, Receiver};
use std::sync::{Arc, Condvar, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

#[derive(Clone)]
pub struct DeviceSnapshot {
    pub manifest: ModuleManifest,
    pub category: DeviceCategory,
    pub capabilities: ModuleCapabilities,
    pub conn_info: DeviceConnectionInfo,
    pub default_state: Value,
    pub controls_desc: Option<ControlsDescriptor>,
    pub lighting_desc: Option<LightingDescriptor>,
    pub perf_sections: Vec<PerfSectionSpec>,
    pub maintenance_actions: Vec<MaintenanceActionSpec>,
}

impl DeviceSnapshot {
    pub fn from_instance(manifest: ModuleManifest, inst: &dyn DeviceInstance) -> Self {
        Self {
            manifest,
            category: inst.category(),
            capabilities: inst.capabilities().clone(),
            conn_info: inst.connection_info().clone(),
            default_state: inst.default_state().clone(),
            controls_desc: inst.controls_descriptor().cloned(),
            lighting_desc: inst.lighting_descriptor().cloned(),
            perf_sections: inst.performance_sections(inst.default_state()),
            maintenance_actions: inst.maintenance_actions().to_vec(),
        }
    }
}

pub enum WorkerEvent {
    Opened(Result<(DeviceSnapshot, Vec<ControlBindingState>), String>),
    BindingsUpdated(Vec<ControlBindingState>),
    BindingWritten {
        result: Result<(Value, Vec<ControlBindingState>, String), String>,
        label: String,
    },
    PerfUpdated(Vec<PerfSectionSpec>),
    HostRulesUpdated(Vec<HostInputRule>),
    Telemetry(TelemetryFrame),
    LiveLightingError(String),
    CommitDone {
        result: Result<String, String>,
        explicit_apply: bool,
    },
    PullDone(Result<(Value, Vec<String>), String>),
    DiagnosticsDone(DiagnosticReport),
    MaintenanceDone(Result<(Value, String), String>),
    UploadMacrosDone(Result<(), String>),
    Crashed(String),
}

enum QueuedCmd {
    WriteBinding {
        state: Value,
        control_id: String,
        binding: ControlBindingState,
    },
    PullState(Value),
    RunDiagnostics(Value),
    RunMaintenance { action_id: String, state: Value },
    UploadMacros(Vec<MacroDef>),
}

#[derive(Default)]
struct Mailbox {
    live_lighting: Option<Value>,
    commit: Option<(Value, ApplyMode, bool)>,
    refresh_bindings: Option<Value>,
    refresh_perf: Option<Value>,
    sync_host_rules: Option<Value>,
    queue: VecDeque<QueuedCmd>,
    shutdown: bool,
}

impl Mailbox {
    fn has_work(&self) -> bool {
        self.shutdown
            || self.live_lighting.is_some()
            || self.commit.is_some()
            || self.refresh_bindings.is_some()
            || self.refresh_perf.is_some()
            || self.sync_host_rules.is_some()
            || !self.queue.is_empty()
    }
}

pub struct ModuleWorkerHandle {
    mailbox: Arc<(Mutex<Mailbox>, Condvar)>,
    events: Receiver<WorkerEvent>,
    busy: Arc<AtomicBool>,
    join: Option<JoinHandle<()>>,
}

impl ModuleWorkerHandle {
    pub fn spawn<F>(manifest: ModuleManifest, open_fn: F) -> Self
    where
        F: FnOnce() -> Result<Box<dyn DeviceInstance>, String> + Send + 'static,
    {
        let mailbox = Arc::new((Mutex::new(Mailbox::default()), Condvar::new()));
        let mb_bg = Arc::clone(&mailbox);
        let (tx, rx) = mpsc::channel();
        let busy = Arc::new(AtomicBool::new(true));
        let busy_bg = Arc::clone(&busy);

        let join = thread::spawn(move || {
            let open_res = catch_unwind(AssertUnwindSafe(open_fn));
            let mut inst = match open_res {
                Ok(Ok(i)) => i,
                Ok(Err(e)) => {
                    busy_bg.store(false, Ordering::Release);
                    let _ = tx.send(WorkerEvent::Opened(Err(e)));
                    return;
                }
                Err(payload) => {
                    busy_bg.store(false, Ordering::Release);
                    let _ = tx.send(WorkerEvent::Opened(Err(format!(
                        "Module panicked during open: {}",
                        panic_message(payload.as_ref())
                    ))));
                    return;
                }
            };

            let init_res = catch_unwind(AssertUnwindSafe(|| {
                let snap = DeviceSnapshot::from_instance(manifest.clone(), inst.as_ref());
                let bindings = inst.read_bindings(&snap.default_state);
                (snap, bindings)
            }));
            let (snap, bindings) = match init_res {
                Ok(pair) => pair,
                Err(payload) => {
                    busy_bg.store(false, Ordering::Release);
                    let _ = tx.send(WorkerEvent::Opened(Err(format!(
                        "Module panicked while reading descriptors: {}",
                        panic_message(payload.as_ref())
                    ))));
                    return;
                }
            };
            let poll_telemetry_on = snap.capabilities.telemetry;
            busy_bg.store(false, Ordering::Release);
            if tx.send(WorkerEvent::Opened(Ok((snap, bindings)))).is_err() {
                return;
            }

            let mut last_telemetry = Instant::now();
            let mut last_edit_at: Option<Instant> = None;

            loop {
                let (lock, cvar) = &*mb_bg;
                let mut mb = lock.lock().unwrap_or_else(|e| e.into_inner());
                let mut do_telemetry = false;
                while !mb.has_work() {
                    if !poll_telemetry_on {
                        mb = cvar.wait(mb).unwrap_or_else(|e| e.into_inner());
                    } else {
                        let since = last_telemetry.elapsed();
                        let interval = Duration::from_millis(650);
                        if since >= interval {
                            do_telemetry = last_edit_at
                                .is_none_or(|t| t.elapsed() >= Duration::from_millis(900));
                            break;
                        }
                        let (next, _) = cvar
                            .wait_timeout(mb, interval.saturating_sub(since))
                            .unwrap_or_else(|e| e.into_inner());
                        mb = next;
                        if !mb.has_work() && last_telemetry.elapsed() >= interval {
                            do_telemetry = last_edit_at
                                .is_none_or(|t| t.elapsed() >= Duration::from_millis(900));
                            break;
                        }
                    }
                }
                if mb.shutdown {
                    break;
                }

                // Coalesce priority: live lighting -> bindings/perf -> commit -> FIFO queue -> host rules -> telemetry
                let live = mb.live_lighting.take();
                let bindings_st = if live.is_none() { mb.refresh_bindings.take() } else { None };
                let perf_st = if live.is_none() && bindings_st.is_none() { mb.refresh_perf.take() } else { None };
                let commit = if live.is_none() && bindings_st.is_none() && perf_st.is_none() {
                    mb.commit.take()
                } else {
                    None
                };
                let queued = if live.is_none() && bindings_st.is_none() && perf_st.is_none() && commit.is_none() {
                    mb.queue.pop_front()
                } else {
                    None
                };
                let sync_rules = if live.is_none()
                    && bindings_st.is_none()
                    && perf_st.is_none()
                    && commit.is_none()
                    && queued.is_none()
                {
                    mb.sync_host_rules.take()
                } else {
                    None
                };
                drop(mb);

                let mark_busy = commit.is_some() || queued.is_some();
                if mark_busy {
                    busy_bg.store(true, Ordering::Release);
                }

                let step_res = catch_unwind(AssertUnwindSafe(|| -> Option<String> {
                    if let Some(st) = live {
                        last_edit_at = Some(Instant::now());
                        if let Err(e) = inst.apply_live_lighting(&st) {
                            let msg = e.to_string();
                            if is_fatal_module_error(&msg) {
                                return Some(msg);
                            }
                            let _ = tx.send(WorkerEvent::LiveLightingError(msg));
                        }
                    } else if let Some(st) = bindings_st {
                        let b = inst.read_bindings(&st);
                        let _ = tx.send(WorkerEvent::BindingsUpdated(b));
                    } else if let Some(st) = perf_st {
                        let p = inst.performance_sections(&st);
                        let _ = tx.send(WorkerEvent::PerfUpdated(p));
                    } else if let Some((st, mode, explicit_apply)) = commit {
                        last_edit_at = Some(Instant::now());
                        let res = inst.apply_state(&st, mode).map_err(|e| e.to_string());
                        let fatal = res.as_ref().err().filter(|m| is_fatal_module_error(m)).cloned();
                        let _ = tx.send(WorkerEvent::CommitDone { result: res, explicit_apply });
                        if let Some(f) = fatal {
                            return Some(f);
                        }
                    } else if let Some(cmd) = queued {
                        match cmd {
                            QueuedCmd::WriteBinding {
                                mut state,
                                control_id,
                                binding,
                            } => {
                                let lbl = binding.label.clone();
                                let res = inst
                                    .write_binding(&mut state, &control_id, &binding)
                                    .map(|()| {
                                        let bindings = inst.read_bindings(&state);
                                        (state, bindings, control_id)
                                    })
                                    .map_err(|e| e.to_string());
                                let fatal = res.as_ref().err().filter(|m| is_fatal_module_error(m)).cloned();
                                let _ = tx.send(WorkerEvent::BindingWritten { result: res, label: lbl });
                                if let Some(f) = fatal {
                                    return Some(f);
                                }
                            }
                            QueuedCmd::PullState(cur) => {
                                let res = inst.pull_from_device(&cur).map_err(|e| e.to_string());
                                let fatal = res.as_ref().err().filter(|m| is_fatal_module_error(m)).cloned();
                                let _ = tx.send(WorkerEvent::PullDone(res));
                                if let Some(f) = fatal {
                                    return Some(f);
                                }
                            }
                            QueuedCmd::RunDiagnostics(cur) => {
                                let rep = match inst.run_diagnostics(&cur) {
                                    Ok(r) => r,
                                    Err(e) => {
                                        let msg = e.to_string();
                                        let rep = DiagnosticReport {
                                            ok: false,
                                            in_sync: false,
                                            summary: format!("Diagnostics error: {msg}"),
                                            ..Default::default()
                                        };
                                        let _ = tx.send(WorkerEvent::DiagnosticsDone(rep));
                                        if is_fatal_module_error(&msg) {
                                            return Some(msg);
                                        }
                                        return None;
                                    }
                                };
                                let _ = tx.send(WorkerEvent::DiagnosticsDone(rep));
                            }
                            QueuedCmd::RunMaintenance { action_id, state } => {
                                let res = inst
                                    .run_maintenance_action(&action_id, &state)
                                    .map_err(|e| e.to_string());
                                let fatal = res.as_ref().err().filter(|m| is_fatal_module_error(m)).cloned();
                                let _ = tx.send(WorkerEvent::MaintenanceDone(res));
                                if let Some(f) = fatal {
                                    return Some(f);
                                }
                            }
                            QueuedCmd::UploadMacros(macros) => {
                                let res = inst.upload_macros(&macros).map_err(|e| e.to_string());
                                let fatal = res.as_ref().err().filter(|m| is_fatal_module_error(m)).cloned();
                                let _ = tx.send(WorkerEvent::UploadMacrosDone(res));
                                if let Some(f) = fatal {
                                    return Some(f);
                                }
                            }
                        }
                    } else if let Some(st) = sync_rules {
                        let rules = inst.build_host_rules(&st);
                        let _ = tx.send(WorkerEvent::HostRulesUpdated(rules));
                    } else if do_telemetry {
                        last_telemetry = Instant::now();
                        match inst.poll_telemetry() {
                            Ok(frame) => {
                                let _ = tx.send(WorkerEvent::Telemetry(frame));
                            }
                            Err(e) => {
                                let msg = e.to_string();
                                if is_fatal_module_error(&msg) {
                                    return Some(msg);
                                }
                            }
                        }
                    }
                    None
                }));

                if mark_busy {
                    busy_bg.store(false, Ordering::Release);
                }

                match step_res {
                    Ok(None) => {}
                    Ok(Some(fatal_msg)) => {
                        let _ = tx.send(WorkerEvent::Crashed(fatal_msg));
                        break;
                    }
                    Err(payload) => {
                        let _ = tx.send(WorkerEvent::Crashed(format!(
                            "Module panicked: {}",
                            panic_message(payload.as_ref())
                        )));
                        break;
                    }
                }
            }
        });

        Self {
            mailbox,
            events: rx,
            busy,
            join: Some(join),
        }
    }

    pub fn try_recv(&self) -> Option<WorkerEvent> {
        self.events.try_recv().ok()
    }

    pub fn is_busy(&self) -> bool {
        self.busy.load(Ordering::Acquire)
    }

    pub fn send_live_lighting(&self, state: Value) {
        self.update_mailbox(|mb| mb.live_lighting = Some(state));
    }

    pub fn send_commit(&self, state: Value, mode: ApplyMode, explicit_apply: bool) {
        self.update_mailbox(|mb| mb.commit = Some((state, mode, explicit_apply)));
    }

    pub fn send_refresh_bindings(&self, state: Value) {
        self.update_mailbox(|mb| mb.refresh_bindings = Some(state));
    }

    #[allow(dead_code)]
    pub fn send_refresh_perf(&self, state: Value) {
        self.update_mailbox(|mb| mb.refresh_perf = Some(state));
    }

    pub fn send_sync_host_rules(&self, state: Value) {
        self.update_mailbox(|mb| mb.sync_host_rules = Some(state));
    }

    pub fn send_write_binding(
        &self,
        state: Value,
        control_id: String,
        binding: ControlBindingState,
    ) {
        self.update_mailbox(|mb| {
            mb.queue.push_back(QueuedCmd::WriteBinding {
                state,
                control_id,
                binding,
            })
        });
    }

    pub fn send_pull_state(&self, state: Value) {
        self.update_mailbox(|mb| mb.queue.push_back(QueuedCmd::PullState(state)));
    }

    pub fn send_run_diagnostics(&self, state: Value) {
        self.update_mailbox(|mb| mb.queue.push_back(QueuedCmd::RunDiagnostics(state)));
    }

    pub fn send_run_maintenance(&self, action_id: String, state: Value) {
        self.update_mailbox(|mb| {
            mb.queue
                .push_back(QueuedCmd::RunMaintenance { action_id, state })
        });
    }

    #[allow(dead_code)]
    pub fn send_upload_macros(&self, macros: Vec<MacroDef>) {
        self.update_mailbox(|mb| mb.queue.push_back(QueuedCmd::UploadMacros(macros)));
    }

    pub fn shutdown(&mut self) {
        self.update_mailbox(|mb| mb.shutdown = true);
        if let Some(j) = self.join.take() {
            // Detach rather than freezing the UI thread if a broken module is still winding down.
            thread::spawn(move || {
                let _ = j.join();
            });
        }
    }

    fn update_mailbox(&self, f: impl FnOnce(&mut Mailbox)) {
        let (lock, cvar) = &*self.mailbox;
        let mut mb = lock.lock().unwrap_or_else(|e| e.into_inner());
        f(&mut mb);
        cvar.notify_one();
    }
}

impl Drop for ModuleWorkerHandle {
    fn drop(&mut self) {
        self.shutdown();
    }
}

fn is_fatal_module_error(msg: &str) -> bool {
    let m = msg.to_ascii_lowercase();
    m.contains("crashed")
        || m.contains("exited")
        || m.contains("disconnected")
        || m.contains("timed out")
        || m.contains("malformed json")
        || m.contains("broken pipe")
        || m.contains("stdin closed")
}

fn panic_message(payload: &(dyn std::any::Any + Send)) -> String {
    if let Some(s) = payload.downcast_ref::<&str>() {
        (*s).to_string()
    } else if let Some(s) = payload.downcast_ref::<String>() {
        s.clone()
    } else {
        "unknown panic".into()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn worker_isolates_panic_during_open() {
        let manifest = ModuleManifest::default();
        let h = ModuleWorkerHandle::spawn(manifest, || {
            panic!("simulated module boom");
        });
        let ev = h.events.recv_timeout(Duration::from_secs(2)).expect("event");
        match ev {
            WorkerEvent::Opened(Err(msg)) => assert!(msg.contains("simulated module boom")),
            _ => panic!("expected Opened(Err(_))"),
        }
    }

    #[test]
    fn fatal_error_classifier_detects_subprocess_exit() {
        assert!(is_fatal_module_error("Module worker crashed or exited during 'apply_state'"));
        assert!(is_fatal_module_error("Module RPC 'poll_telemetry' timed out"));
        assert!(!is_fatal_module_error("Permission denied opening /dev/hidraw3"));
    }
}
