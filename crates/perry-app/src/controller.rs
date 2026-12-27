use crate::module_worker::{DeviceSnapshot, ModuleWorkerHandle, WorkerEvent};
use perry_sdk::{
    AnchorPoint, AppPreferences, ApplyMode, BackendEndpoint, BackendKind, BrokeredLuauDevice,
    CapabilityDomain, ConnectionStatus, ControlBindingState, ControlsDescriptor, DeviceCategory,
    DeviceConnectionInfo, DiagnosticReport, DiscoveredHidDevice, ExternalProbeResult, HostRuleSet,
    LightingDescriptor, MacroDef, ModuleCapabilities, ModuleManifest, ModuleRegistry,
    ModuleSavedData, ModuleStatus, PerfControlType, PerfSectionSpec, PerryProfile, PerryStorage,
    ProfileStorageKind, ServiceProbeStatus, ServiceState, UdevHotplugMonitor, UnifiedDevice,
    default_host_rules_path, discover_hid_devices, log_info, log_warn, merge_endpoints,
    open_hid_transport, probe_external_services, sanitize_host_rules, save_host_rules,
};
use serde_json::{Value, json};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::mpsc::{self, Receiver};
use std::thread;
use std::time::{Duration, Instant};

#[allow(dead_code)]
#[derive(Clone)]
pub struct ModuleCardInfo {
    pub manifest: ModuleManifest,
    pub abi_error: String,
    pub status: ConnectionStatus,
    pub status_text: String,
    pub battery_percent: Option<i32>,
    pub resolved_svg: String,
    pub simulated: bool,
}

pub struct AppController {
    global_simulate: bool,
    pub storage: PerryStorage,
    pub registry: ModuleRegistry,
    pub prefs: AppPreferences,
    pub macros: Vec<MacroDef>,
    attached_hid: Vec<DiscoveredHidDevice>,
    hotplug_rx: Option<Receiver<()>>,
    external_probe_rx: Option<Receiver<ExternalProbeResult>>,
    ext_write_rx: Option<Receiver<(String, bool, bool)>>, // (message, is_error, show_toast)
    ext_pull_rx: Option<Receiver<Result<Value, String>>>,
    pub service_statuses: Vec<ServiceProbeStatus>,
    external_endpoints: Vec<BackendEndpoint>,

    active_unified_id: Option<String>,
    active_unified: Option<UnifiedDevice>,
    active_module_id: Option<String>,
    active_manifest: Option<ModuleManifest>,
    active_simulate: bool,
    active_snapshot: Option<DeviceSnapshot>,
    cached_bindings: Vec<ControlBindingState>,
    worker: Option<ModuleWorkerHandle>,
    opening_workspace: bool,
    pub module_crashed: bool,
    pub module_error: Option<String>,
    pub module_crash_logs: Vec<String>,
    pub show_crash_popup: bool,
    pending_diag_report: Option<DiagnosticReport>,

    active_conn: DeviceConnectionInfo,
    pub active_data: ModuleSavedData,
    pub dirty: bool,
    last_live_push: Option<Instant>,
    live_push_pending: bool,
    last_instant_commit: Option<Instant>,
    instant_commit_pending: bool,
    last_edit_at: Option<Instant>,
    pub last_toast: Option<(String, bool, Instant)>,
}

impl AppController {
    pub fn new(global_simulate: bool, extra_modules_dirs: Vec<PathBuf>) -> Self {
        let storage = PerryStorage::default();
        let prefs = storage.load_preferences();
        let macros = storage.load_macros();
        let mut registry = ModuleRegistry::new();
        if !extra_modules_dirs.is_empty() {
            let mut dirs = extra_modules_dirs;
            dirs.extend(registry.search_paths().iter().cloned());
            registry.set_search_paths(dirs);
        }
        registry.rescan();

        // Spawn event-driven libudev hotplug watcher thread (zero idle CPU wakeups).
        let (tx, rx) = mpsc::channel();
        thread::spawn(move || {
            let mut mon = UdevHotplugMonitor::new();
            let Some(fd) = mon.raw_fd() else {
                return;
            };
            loop {
                let mut pfd = libc::pollfd {
                    fd,
                    events: libc::POLLIN,
                    revents: 0,
                };
                // SAFETY: `pfd` is an initialized stack struct of length 1.
                let rc = unsafe { libc::poll(&mut pfd, 1, 2000) };
                if rc > 0 && mon.drain_changes() && tx.send(()).is_err() {
                    break;
                }
            }
        });

        log_info(
            "core",
            &format!(
                "Starting Perry v{} (Rust / egui / Luau ABI 1.0)",
                perry_sdk::APP_VERSION
            ),
        );

        let initial_service_statuses = BackendKind::EXTERNAL_SERVICES
            .iter()
            .map(|&k| {
                let en = prefs.services.is_service_enabled(k);
                ServiceProbeStatus::new(
                    k,
                    en,
                    if en {
                        ServiceState::NotRunning
                    } else {
                        ServiceState::Disabled
                    },
                    if en {
                        "Checking…"
                    } else {
                        "Disabled in Settings"
                    },
                )
            })
            .collect();

        let mut c = Self {
            global_simulate,
            storage,
            registry,
            prefs,
            macros,
            attached_hid: Vec::new(),
            hotplug_rx: Some(rx),
            external_probe_rx: None,
            ext_write_rx: None,
            ext_pull_rx: None,
            service_statuses: initial_service_statuses,
            external_endpoints: Vec::new(),
            active_unified_id: None,
            active_unified: None,
            active_module_id: None,
            active_manifest: None,
            active_simulate: false,
            active_snapshot: None,
            cached_bindings: Vec::new(),
            worker: None,
            opening_workspace: false,
            module_crashed: false,
            module_error: None,
            module_crash_logs: Vec::new(),
            show_crash_popup: false,
            pending_diag_report: None,
            active_conn: DeviceConnectionInfo::default(),
            active_data: ModuleSavedData::default(),
            dirty: false,
            last_live_push: None,
            live_push_pending: false,
            last_instant_commit: None,
            instant_commit_pending: false,
            last_edit_at: None,
            last_toast: None,
        };
        c.rescan_modules_and_devices();
        c.refresh_external_services();
        c
    }

    pub fn toast(&mut self, msg: impl Into<String>, is_error: bool) {
        let s = msg.into();
        if is_error {
            log_warn("ui", &s);
        } else {
            log_info("ui", &s);
        }
        self.last_toast = Some((s, is_error, Instant::now()));
    }

    /// Drains hotplug notifications, debounced edit dispatches, and non-blocking worker events.
    pub fn tick(&mut self) -> bool {
        let mut changed = false;
        if let Some(rx) = &self.hotplug_rx {
            let mut saw = false;
            while rx.try_recv().is_ok() {
                saw = true;
            }
            if saw {
                self.rescan_modules_and_devices();
                self.refresh_external_services();
                changed = true;
            }
        }

        // Drain completed background external-service probe (non-blocking).
        let mut finished_probe = None;
        if let Some(rx) = &self.external_probe_rx {
            if let Ok(res) = rx.try_recv() {
                finished_probe = Some(res);
            }
        }
        if let Some(res) = finished_probe {
            self.service_statuses = res.statuses;
            self.external_endpoints = res.endpoints;
            self.external_probe_rx = None;
            self.sync_active_unified_snapshot();
            changed = true;
        }

        // Drain async external service write & pull results.
        let mut ext_write_done = None;
        if let Some(rx) = &self.ext_write_rx {
            if let Ok(msg) = rx.try_recv() {
                ext_write_done = Some(msg);
            }
        }
        if let Some((msg, is_err, show_toast)) = ext_write_done {
            self.ext_write_rx = None;
            if show_toast || is_err {
                self.toast(msg, is_err);
            }
            if !is_err {
                self.dirty = false;
            }
            changed = true;
        }

        let mut ext_pull_done = None;
        if let Some(rx) = &self.ext_pull_rx {
            if let Ok(res) = rx.try_recv() {
                ext_pull_done = Some(res);
            }
        }
        if let Some(res) = ext_pull_done {
            self.ext_pull_rx = None;
            match res {
                Ok(patch) => {
                    if let (Some(dst), Some(obj)) = (
                        self.active_state_mut().and_then(Value::as_object_mut),
                        patch.as_object(),
                    ) {
                        for (k, v) in obj {
                            if k != "_pulled" {
                                dst.insert(k.clone(), v.clone());
                            }
                        }
                        let _ = self.storage.save_module_data(&self.active_data);
                    }
                    self.toast("Synced state from external service", false);
                }
                Err(e) => self.toast(format!("External service pull failed: {e}"), true),
            }
            changed = true;
        }

        // Drain all completed module events without blocking the UI thread.
        let mut events = Vec::new();
        if let Some(w) = &self.worker {
            while let Some(ev) = w.try_recv() {
                events.push(ev);
            }
        }
        for ev in events {
            changed = true;
            self.handle_worker_event(ev);
        }

        if self.live_push_pending
            && self
                .last_live_push
                .is_none_or(|t| t.elapsed() >= Duration::from_millis(35))
        {
            self.flush_live_lighting();
        }

        if self.instant_commit_pending
            && self
                .last_instant_commit
                .is_none_or(|t| t.elapsed() >= Duration::from_millis(160))
        {
            self.flush_instant_commit();
        }

        changed
    }

    fn handle_worker_event(&mut self, ev: WorkerEvent) {
        match ev {
            WorkerEvent::Opened(Ok((snap, bindings))) => {
                let cfg_path = self
                    .storage
                    .config_dir()
                    .join("modules")
                    .join(format!("{}.json", snap.manifest.id));
                let is_fresh = !cfg_path.exists();
                let mut saved = self.storage.load_module_data(
                    &snap.manifest.id,
                    snap.category,
                    &snap.default_state,
                );
                if is_fresh && snap.category == DeviceCategory::Mouse && saved.profiles.len() == 1 {
                    let steps: Vec<i64> = snap
                        .perf_sections
                        .iter()
                        .flat_map(|s| s.items.iter())
                        .find(|it| matches!(it.control_type, PerfControlType::DpiStages) && !it.discrete_steps.is_empty())
                        .map(|it| it.discrete_steps.iter().map(|v| v.round() as i64).collect())
                        .unwrap_or_default();
                    for pr in ProfilePreset::ALL.iter().skip(1) {
                        let mut st = snap.default_state.clone();
                        pr.apply_to_state(&mut st, &steps);
                        let id = pr.label.to_ascii_lowercase().replace(' ', "_");
                        saved.profiles.push(PerryProfile {
                            id,
                            name: pr.suggested_name.to_string(),
                            module_id: snap.manifest.id.clone(),
                            category: snap.category,
                            storage_kind: ProfileStorageKind::HostSide,
                            onboard_slot: -1,
                            module_state: st,
                        });
                    }
                    let _ = self.storage.save_module_data(&saved);
                }
                for p in &mut saved.profiles {
                    if p.module_state.as_object().is_none_or(|m| m.is_empty()) {
                        p.module_state = snap.default_state.clone();
                    }
                }
                let mut snap = snap;
                if let Some(ref u) = self.active_unified {
                    crate::unified_backend::apply_external_overlays(&mut snap, u);
                }
                self.active_conn = snap.conn_info.clone();
                self.active_data = saved;
                self.active_snapshot = Some(snap);
                self.cached_bindings = bindings;
                self.opening_workspace = false;
                self.module_crashed = false;
                self.module_error = None;
                self.module_crash_logs.clear();
                self.show_crash_popup = false;
                self.dirty = false;
                if let Some(w) = &self.worker {
                    w.send_refresh_bindings(self.active_state().clone());
                }
                trim_allocator_heap();
            }
            WorkerEvent::Opened(Err(msg)) => {
                self.opening_workspace = false;
                self.record_module_crash(msg);
            }
            WorkerEvent::BindingsUpdated(b) => {
                self.cached_bindings = b;
            }
            WorkerEvent::BindingWritten { result, label } => match result {
                Ok((next_st, bindings, cid)) => {
                    if let Some(slot) = self.active_state_mut() {
                        *slot = next_st;
                    }
                    self.cached_bindings = bindings;
                    self.mark_state_edited(false);
                    self.toast(format!("Mapped {cid} → {label}"), false);
                }
                Err(e) => self.toast(format!("Rebind failed: {e}"), true),
            },
            WorkerEvent::PerfUpdated(p) => {
                if let Some(snap) = &mut self.active_snapshot {
                    snap.perf_sections = p;
                }
            }
            WorkerEvent::HostRulesUpdated(raw_rules) => {
                let clean = sanitize_host_rules(&raw_rules, None);
                let set = HostRuleSet {
                    schema_version: 1,
                    rules: clean,
                    macros: self.macros.clone(),
                };
                let _ = save_host_rules(&set, Some(&default_host_rules_path()));
            }
            WorkerEvent::Telemetry(frame) => {
                if let Some(bp) = frame.battery_percent {
                    self.active_conn.battery_percent = Some(bp);
                    self.active_conn.charging = frame.charging;
                }
                if frame.state_patch.is_object() {
                    let recently_edited = self.instant_commit_pending
                        || self.live_push_pending
                        || self
                            .last_edit_at
                            .is_some_and(|t| t.elapsed() < Duration::from_millis(900));
                    if !recently_edited {
                        if let Some(st) = self.active_state_mut() {
                            merge_json_patch(st, &frame.state_patch);
                        }
                    }
                }
            }
            WorkerEvent::LiveLightingError(e) => {
                log_warn("module", &format!("Live lighting error: {e}"));
            }
            WorkerEvent::CommitDone {
                result,
                explicit_apply,
            } => match result {
                Ok(msg) => {
                    if explicit_apply {
                        self.dirty = false;
                        let _ = self.storage.save_module_data(&self.active_data);
                        self.toast(msg, false);
                    }
                    self.queue_host_rules_sync();
                }
                Err(e) => self.toast(
                    if explicit_apply {
                        format!("Apply failed: {e}")
                    } else {
                        format!("Live sync failed: {e}")
                    },
                    true,
                ),
            },
            WorkerEvent::PullDone(res) => match res {
                Ok((next_st, _notes)) => {
                    if let Some(slot) = self.active_state_mut() {
                        *slot = next_st.clone();
                    }
                    self.dirty = false;
                    let _ = self.storage.save_module_data(&self.active_data);
                    if let Some(w) = &self.worker {
                        w.send_refresh_bindings(next_st);
                    }
                    self.toast("Pulled live state from device", false);
                }
                Err(e) => self.toast(format!("Pull failed: {e}"), true),
            },
            WorkerEvent::DiagnosticsDone(rep) => {
                self.pending_diag_report = Some(rep);
            }
            WorkerEvent::MaintenanceDone(res) => match res {
                Ok((next_st, msg)) => {
                    if let Some(slot) = self.active_state_mut() {
                        *slot = next_st.clone();
                    }
                    self.dirty = false;
                    let _ = self.storage.save_module_data(&self.active_data);
                    if let Some(w) = &self.worker {
                        w.send_refresh_bindings(next_st);
                    }
                    self.toast(msg, false);
                }
                Err(e) => self.toast(format!("Maintenance failed: {e}"), true),
            },
            WorkerEvent::UploadMacrosDone(res) => {
                if let Err(e) = res {
                    self.toast(format!("Macro upload failed: {e}"), true);
                }
            }
            WorkerEvent::Crashed(msg) => {
                self.opening_workspace = false;
                self.record_module_crash(msg);
            }
        }
    }

    pub fn take_completed_diagnostics(&mut self) -> Option<DiagnosticReport> {
        self.pending_diag_report.take()
    }

    /// Ensures `egui` wakes up promptly for async worker results or debounced edits.
    pub fn pending_repaint_delay(&self) -> Option<Duration> {
        if self.opening_workspace
            || self.worker_busy()
            || self.external_probe_rx.is_some()
            || self.ext_write_rx.is_some()
            || self.ext_pull_rx.is_some()
        {
            return Some(Duration::from_millis(32));
        }
        let mut best: Option<Duration> = None;
        if self.live_push_pending {
            let rem = self
                .last_live_push
                .map(|t| Duration::from_millis(35).saturating_sub(t.elapsed()))
                .unwrap_or(Duration::ZERO);
            best = Some(best.map_or(rem, |b| b.min(rem)));
        }
        if self.instant_commit_pending {
            let rem = self
                .last_instant_commit
                .map(|t| Duration::from_millis(160).saturating_sub(t.elapsed()))
                .unwrap_or(Duration::ZERO);
            best = Some(best.map_or(rem, |b| b.min(rem)));
        }
        if self.worker.is_some() && self.active_capabilities().telemetry {
            let tele = Duration::from_millis(650);
            best = Some(best.map_or(tele, |b| b.min(tele)));
        }
        best
    }

    pub fn worker_busy(&self) -> bool {
        self.worker.as_ref().is_some_and(ModuleWorkerHandle::is_busy)
    }

    pub fn is_opening_workspace(&self) -> bool {
        self.opening_workspace
    }

    pub fn update_preferences(&mut self, prefs: AppPreferences) {
        self.prefs = prefs;
        if let Err(e) = self.storage.save_preferences(&self.prefs) {
            self.toast(format!("Failed saving preferences: {e}"), true);
        }
    }

    pub fn rescan_modules_and_devices(&mut self) {
        self.registry.rescan();
        self.attached_hid = if self.global_simulate {
            Vec::new()
        } else {
            discover_hid_devices(&[])
        };
    }

    /// Probes all enabled optional external services (HeadsetControl, OpenRGB, libratbag, OpenRazer)
    /// on a background thread so the UI never blocks.
    pub fn refresh_external_services(&mut self) {
        if self.global_simulate {
            return;
        }
        let cfg = self.prefs.services.clone();
        let (tx, rx) = mpsc::channel();
        self.external_probe_rx = Some(rx);
        thread::spawn(move || {
            let res = probe_external_services(&cfg);
            let _ = tx.send(res);
        });
    }

    pub fn external_probe_running(&self) -> bool {
        self.external_probe_rx.is_some()
    }

    /// Returns all discovered Luau module + external-service endpoints merged according to
    /// `self.prefs.services` (auto-merge by serial / unique VID:PID, manual links, splits, and
    /// per-domain owner overrides).
    pub fn unified_devices(&self) -> Vec<UnifiedDevice> {
        let mut all = Vec::new();
        for card in self.module_cards() {
            let m = &card.manifest;
            let first_match = m.matches.first();
            let mut domains = vec![CapabilityDomain::DeviceInfo];
            if m.capabilities.controls {
                domains.push(CapabilityDomain::Controls);
            }
            if m.capabilities.lighting {
                domains.push(CapabilityDomain::Lighting);
            }
            if m.capabilities.performance {
                domains.push(CapabilityDomain::Performance);
            }
            if m.capabilities.macros {
                domains.push(CapabilityDomain::Macros);
            }
            if matches!(
                m.category,
                DeviceCategory::Headset | DeviceCategory::Speaker | DeviceCategory::Mic
            ) {
                domains.push(CapabilityDomain::Audio);
            }
            let trusted_luau_tested = m.status == ModuleStatus::Tested;
            all.push(BackendEndpoint {
                endpoint_id: format!("luau:{}", m.id),
                backend: BackendKind::LuauModule,
                display_name: m.name.clone(),
                manufacturer: m.manufacturer.clone(),
                category: m.category,
                vid: first_match.map(|r| r.vid),
                pid: first_match.map(|r| r.pid),
                serial: None,
                domains,
                battery_percent: card.battery_percent,
                charging: false,
                status: card.status,
                detail: card.status_text,
                trusted_luau_tested,
            });
        }
        for ep in &self.external_endpoints {
            if self.prefs.services.is_endpoint_enabled(&ep.endpoint_id) {
                all.push(ep.clone());
            }
        }
        merge_endpoints(all, &self.prefs.services)
    }

    pub fn external_endpoints(&self) -> &[BackendEndpoint] {
        &self.external_endpoints
    }

    pub fn module_cards(&self) -> Vec<ModuleCardInfo> {
        let mut out = Vec::new();
        for rec in self.registry.modules() {
            let m = &rec.manifest;
            let resolved_svg = self.resolve_illustration_for(m);
            let matched = self
                .attached_hid
                .iter()
                .find(|d| d.matches_any(&m.matches));
            let (status, status_text, simulated) = if !rec.abi_error.is_empty() {
                (ConnectionStatus::Error, "ABI Error".into(), false)
            } else if !m.enabled {
                (ConnectionStatus::Disconnected, "Disabled".into(), false)
            } else if matched.is_some() {
                (ConnectionStatus::Wired, "Connected".into(), false)
            } else if self.global_simulate {
                (ConnectionStatus::Simulated, "Simulated".into(), true)
            } else {
                (ConnectionStatus::Disconnected, "Disconnected".into(), false)
            };
            out.push(ModuleCardInfo {
                manifest: m.clone(),
                abi_error: rec.abi_error.clone(),
                status,
                status_text,
                battery_percent: None,
                resolved_svg,
                simulated,
            });
        }
        out
    }

    pub fn resolve_illustration_for(&self, m: &ModuleManifest) -> String {
        if let Some(p) = m.resolved_illustration_path() {
            if p.exists() {
                return p.to_string_lossy().to_string();
            }
        }
        String::new()
    }

    pub fn open_module_workspace(&mut self, module_id: &str, simulate: bool) -> bool {
        let Some(rec) = self.registry.find_module(module_id).cloned() else {
            self.toast(format!("Module not found: {module_id}"), true);
            return false;
        };
        if !rec.abi_error.is_empty() {
            self.toast(rec.abi_error, true);
            return false;
        }
        if !rec.manifest.enabled {
            self.toast("Enable this module in Modules first", true);
            return false;
        }

        let use_sim = simulate || self.global_simulate;
        let dev = if !use_sim {
            self.attached_hid
                .iter()
                .find(|d| d.matches_any(&rec.manifest.matches))
                .cloned()
        } else {
            None
        };

        let target_dev = dev.unwrap_or_else(|| {
            let first = rec.manifest.matches.first();
            DiscoveredHidDevice {
                path: format!("simulated://{}", rec.manifest.slug),
                vid: first.map(|r| r.vid).unwrap_or(0),
                pid: first.map(|r| r.pid).unwrap_or(0),
                manufacturer: rec.manifest.manufacturer.clone(),
                product: rec.manifest.name.clone(),
                simulated: true,
                ..Default::default()
            }
        });

        let manifest = rec.manifest.clone();
        let manifest_bg = manifest.clone();
        let is_sim_dev = target_dev.simulated;
        let handle = ModuleWorkerHandle::spawn(manifest.clone(), move || {
            let transport = match open_hid_transport(target_dev.clone()) {
                Ok(t) => t,
                Err(_) => {
                    let mut sim_dev = target_dev;
                    sim_dev.simulated = true;
                    sim_dev.path = format!("simulated://{}", manifest_bg.slug);
                    open_hid_transport(sim_dev).map_err(|e| e.to_string())?
                }
            };
            BrokeredLuauDevice::open(manifest_bg, transport, None)
                .map(|d| Box::new(d) as Box<dyn perry_sdk::DeviceInstance>)
                .map_err(|e| e.to_string())
        });

        self.active_conn = DeviceConnectionInfo {
            status: if is_sim_dev {
                ConnectionStatus::Simulated
            } else {
                ConnectionStatus::Connecting
            },
            transport_name: if is_sim_dev {
                "Simulated HID".into()
            } else {
                "Connecting...".into()
            },
            ..Default::default()
        };
        self.active_module_id = Some(manifest.id.clone());
        self.active_manifest = Some(manifest);
        self.active_simulate = use_sim;
        self.active_snapshot = None;
        self.cached_bindings.clear();
        self.worker = Some(handle);
        self.opening_workspace = true;
        self.module_crashed = false;
        self.module_error = None;
        self.module_crash_logs.clear();
        self.show_crash_popup = false;
        self.pending_diag_report = None;
        self.dirty = false;
        self.live_push_pending = false;
        self.instant_commit_pending = false;
        self.last_edit_at = None;
        true
    }

    fn record_module_crash(&mut self, msg: String) {
        self.module_crashed = true;
        self.module_error = Some(msg.clone());
        self.show_crash_popup = true;
        self.worker = None;
        let mod_id = self.active_module_id.clone().unwrap_or_default().to_ascii_lowercase();
        let slug = self
            .active_manifest
            .as_ref()
            .map(|m| m.slug.to_ascii_lowercase())
            .unwrap_or_default();
        let mut lines = Vec::new();
        for e in perry_sdk::LogStore::global().entries().iter().rev() {
            let scope = e.scope.to_ascii_lowercase();
            let body = e.message.to_ascii_lowercase();
            let relevant = scope == "module"
                || scope == "hid"
                || scope == "modules"
                || (!mod_id.is_empty() && body.contains(&mod_id))
                || (!slug.is_empty() && body.contains(&slug))
                || body.contains("crash")
                || body.contains("panic")
                || body.contains("exited")
                || body.contains("timed out")
                || body.contains("sleep budget")
                || body.contains("broken pipe");
            if relevant {
                lines.push(format!("[{}] {}: {}", e.level.tag(), e.scope, e.message));
            }
            if lines.len() >= 24 {
                break;
            }
        }
        lines.reverse();
        if lines.is_empty() || !lines.iter().any(|l| l.contains(&msg)) {
            lines.push(format!("[ERR] module: {msg}"));
        }
        self.module_crash_logs = lines;
        log_warn("module", &format!("Module isolated after crash: {msg}"));
    }

    pub fn crash_log_text(&self) -> String {
        let header = format!(
            "Module: {}\nReason: {}\n",
            self.active_module_id.as_deref().unwrap_or("unknown"),
            self.module_error.as_deref().unwrap_or("unknown error")
        );
        format!("{header}\n{}", self.module_crash_logs.join("\n"))
    }

    pub fn active_unified(&self) -> Option<&UnifiedDevice> {
        self.active_unified.as_ref()
    }

    pub fn is_active_external_only(&self) -> bool {
        self.worker.is_none() && self.active_unified.is_some() && !self.opening_workspace
    }

    /// Re-merges `active_unified` from current endpoints/prefs and refreshes snapshot overlays.
    pub fn sync_active_unified_snapshot(&mut self) {
        let Some(uid) = self.active_unified_id.clone() else {
            return;
        };
        let all = self.unified_devices();
        let found = all
            .iter()
            .find(|u| u.id == uid)
            .or_else(|| {
                let prev = self.active_unified.as_ref()?;
                let prev_ids: Vec<&str> = prev.endpoints.iter().map(|e| e.endpoint_id.as_str()).collect();
                all.iter()
                    .find(|u| u.endpoints.iter().any(|e| prev_ids.contains(&e.endpoint_id.as_str())))
            })
            .cloned();
        if let Some(u) = found {
            self.active_unified_id = Some(u.id.clone());
            self.active_unified = Some(u.clone());
            if let Some(snap) = self.active_snapshot.as_mut() {
                if self.worker.is_none() {
                    let (manifest, ext_snap) = crate::unified_backend::build_external_snapshot(&u);
                    self.active_manifest = Some(manifest);
                    self.active_conn = ext_snap.conn_info.clone();
                    *snap = ext_snap;
                } else {
                    crate::unified_backend::apply_external_overlays(snap, &u);
                }
            }
        }
    }

    pub fn set_active_domain_owner(&mut self, domain: CapabilityDomain, endpoint_id: &str) {
        let Some(uid) = self.active_unified_id.clone() else {
            return;
        };
        let mut p = self.prefs.clone();
        p.services.set_domain_owner(&uid, domain, endpoint_id);
        self.update_preferences(p);
        self.sync_active_unified_snapshot();
        if self.worker.is_some() {
            // If user switched Lighting or Perf back to Luau module, reload snapshot cleanly.
            if endpoint_id.starts_with("luau:") {
                self.reload_active_workspace();
            }
        }
        self.toast(format!("{} routed to selected source", domain.label()), false);
    }

    pub fn split_active_device(&mut self) {
        let Some(u) = self.active_unified.clone() else {
            return;
        };
        if !u.is_merged {
            return;
        }
        let ids: Vec<String> = u.endpoints.iter().map(|e| e.endpoint_id.clone()).collect();
        let mut p = self.prefs.clone();
        p.services.split_endpoints(&ids);
        self.update_preferences(p);
        self.toast("Split into separate devices", false);
        self.close_workspace();
    }

    pub fn link_active_device_with(&mut self, other_unified_id: &str) {
        let Some(cur) = self.active_unified.clone() else {
            return;
        };
        let all = self.unified_devices();
        let Some(other) = all.iter().find(|u| u.id == other_unified_id) else {
            return;
        };
        let Some(ep_a) = cur.endpoints.first() else {
            return;
        };
        let Some(ep_b) = other.endpoints.first() else {
            return;
        };
        let mut p = self.prefs.clone();
        p.services.link_endpoints(&ep_a.endpoint_id, &ep_b.endpoint_id);
        self.update_preferences(p);
        self.sync_active_unified_snapshot();
        self.toast(format!("Linked with {}", other.display_name), false);
    }

    /// Opens either a Luau-backed unified device OR a pure external-service unified device.
    pub fn open_unified_workspace(&mut self, unified_id: &str, simulate: bool) -> bool {
        let Some(u) = self.unified_devices().into_iter().find(|d| d.id == unified_id) else {
            self.toast("Device not found", true);
            return false;
        };
        // If this unified device includes a Luau module, open the normal sandboxed worker
        // and attach the unified routing table on top.
        if let Some(luau_ep) = u.endpoints.iter().find(|e| e.backend == BackendKind::LuauModule) {
            let mod_id = luau_ep
                .endpoint_id
                .strip_prefix("luau:")
                .unwrap_or(&luau_ep.endpoint_id)
                .to_string();
            self.active_unified_id = Some(u.id.clone());
            self.active_unified = Some(u);
            if self.open_module_workspace(&mod_id, simulate) {
                return true;
            }
            self.active_unified_id = None;
            self.active_unified = None;
            return false;
        }

        // Pure external-service device: synthesize native DeviceSnapshot with no Luau worker.
        self.close_workspace();
        let (manifest, snap) = crate::unified_backend::build_external_snapshot(&u);
        let saved = self
            .storage
            .load_module_data(&manifest.id, snap.category, &snap.default_state);
        self.active_unified_id = Some(u.id.clone());
        self.active_unified = Some(u.clone());
        self.active_module_id = Some(manifest.id.clone());
        self.active_manifest = Some(manifest);
        self.active_conn = snap.conn_info.clone();
        self.active_data = saved;
        self.active_snapshot = Some(snap);
        self.cached_bindings.clear();
        self.active_simulate = false;
        self.opening_workspace = false;
        self.module_crashed = false;
        self.module_error = None;
        self.dirty = false;

        // Pull fresh live values asynchronously from attached external services.
        self.pull_state_from_device();
        true
    }

    pub fn reload_active_workspace(&mut self) {
        if let Some(uid) = self.active_unified_id.clone() {
            let sim = self.active_simulate;
            self.open_unified_workspace(&uid, sim);
        } else if let Some(id) = self.active_module_id.clone() {
            let sim = self.active_simulate;
            self.open_module_workspace(&id, sim);
        }
    }

    pub fn close_workspace(&mut self) {
        if let Some(mut w) = self.worker.take() {
            w.shutdown();
        }
        self.active_snapshot = None;
        self.cached_bindings.clear();
        self.active_unified_id = None;
        self.active_unified = None;
        self.active_module_id = None;
        self.active_manifest = None;
        self.opening_workspace = false;
        self.module_crashed = false;
        self.module_error = None;
        self.module_crash_logs.clear();
        self.show_crash_popup = false;
        self.pending_diag_report = None;
        self.dirty = false;
        self.live_push_pending = false;
        self.instant_commit_pending = false;
        trim_allocator_heap();
    }

    pub fn has_active_workspace(&self) -> bool {
        self.active_module_id.is_some()
    }

    pub fn active_manifest(&self) -> Option<&ModuleManifest> {
        self.active_manifest.as_ref()
    }

    pub fn active_category(&self) -> DeviceCategory {
        self.active_snapshot
            .as_ref()
            .map(|s| s.category)
            .or_else(|| self.active_manifest.as_ref().map(|m| m.category))
            .unwrap_or(DeviceCategory::Other)
    }

    pub fn active_controls_descriptor(&self) -> Option<&ControlsDescriptor> {
        self.active_snapshot
            .as_ref()
            .and_then(|s| s.controls_desc.as_ref())
    }

    pub fn active_bindings(&self) -> &[ControlBindingState] {
        &self.cached_bindings
    }

    pub fn active_lighting_descriptor(&self) -> Option<&LightingDescriptor> {
        self.active_snapshot
            .as_ref()
            .and_then(|s| s.lighting_desc.as_ref())
    }

    pub fn active_performance_sections(&self) -> &[PerfSectionSpec] {
        self.active_snapshot
            .as_ref()
            .map(|s| s.perf_sections.as_slice())
            .unwrap_or(&[])
    }

    pub fn active_maintenance_actions(&self) -> &[perry_sdk::MaintenanceActionSpec] {
        self.active_snapshot
            .as_ref()
            .map(|s| s.maintenance_actions.as_slice())
            .unwrap_or(&[])
    }

    pub fn active_connection(&self) -> &DeviceConnectionInfo {
        &self.active_conn
    }

    pub fn active_capabilities(&self) -> ModuleCapabilities {
        self.active_snapshot
            .as_ref()
            .map(|s| s.capabilities.clone())
            .unwrap_or_default()
    }

    pub fn active_svg_path(&self) -> String {
        self.active_manifest
            .as_ref()
            .map(|m| self.resolve_illustration_for(m))
            .unwrap_or_default()
    }

    pub fn active_anchor_overrides_map(&self) -> HashMap<String, (f64, f64)> {
        self.active_data
            .anchor_overrides
            .iter()
            .map(|(k, pt)| (k.clone(), (pt.x, pt.y)))
            .collect()
    }

    pub fn save_anchor_override(&mut self, control_id: &str, ax: f64, ay: f64) {
        self.active_data
            .anchor_overrides
            .insert(control_id.to_string(), AnchorPoint { x: ax, y: ay });
        let _ = self.storage.save_module_data(&self.active_data);
    }

    pub fn clear_anchor_overrides(&mut self) {
        self.active_data.anchor_overrides.clear();
        let _ = self.storage.save_module_data(&self.active_data);
    }

    pub fn active_profile(&self) -> Option<&PerryProfile> {
        self.active_data
            .profiles
            .iter()
            .find(|p| p.id == self.active_data.active_profile_id)
            .or_else(|| self.active_data.profiles.first())
    }

    pub fn active_state(&self) -> &Value {
        static EMPTY: std::sync::OnceLock<Value> = std::sync::OnceLock::new();
        self.active_profile()
            .map(|p| &p.module_state)
            .unwrap_or_else(|| EMPTY.get_or_init(|| json!({})))
    }

    pub fn active_state_mut(&mut self) -> Option<&mut Value> {
        let idx = self
            .active_data
            .profiles
            .iter()
            .position(|p| p.id == self.active_data.active_profile_id)
            .unwrap_or(0);
        self.active_data
            .profiles
            .get_mut(idx)
            .map(|p| &mut p.module_state)
    }

    pub fn write_binding_async(&mut self, control_id: String, binding: ControlBindingState) {
        let st = self.active_state().clone();
        if let Some(w) = &self.worker {
            w.send_write_binding(st, control_id, binding);
        } else {
            self.toast("Module is not running — reload to apply changes", true);
        }
    }

    pub fn mark_state_edited(&mut self, push_live_lighting: bool) {
        self.dirty = true;
        self.last_edit_at = Some(Instant::now());
        let _ = self.storage.save_module_data(&self.active_data);
        if push_live_lighting {
            self.live_push_pending = true;
        }
    }

    /// Saves and queues a live lighting edit instantly off the UI thread.
    pub fn mark_instant_lighting_edited(&mut self, debounce: bool) {
        self.last_edit_at = Some(Instant::now());
        let _ = self.storage.save_module_data(&self.active_data);
        if debounce {
            self.live_push_pending = true;
            self.instant_commit_pending = true;
        } else {
            self.flush_live_lighting();
            self.flush_instant_commit();
        }
    }

    /// Saves and queues a DPI/profile edit instantly off the UI thread without marking `dirty`.
    pub fn mark_instant_state_edited(&mut self, debounce: bool) {
        self.last_edit_at = Some(Instant::now());
        let _ = self.storage.save_module_data(&self.active_data);
        if debounce {
            self.instant_commit_pending = true;
        } else {
            self.flush_instant_commit();
        }
    }

    fn flush_live_lighting(&mut self) {
        self.live_push_pending = false;
        self.last_live_push = Some(Instant::now());
        let st = self.active_state().clone();
        if let Some(u) = self.active_unified.clone() {
            if let Some(owner) = u.owner_for(CapabilityDomain::Lighting) {
                if owner.backend.is_external_service() {
                    let prefs = self.prefs.services.clone();
                    let (tx, rx) = mpsc::channel();
                    self.ext_write_rx = Some(rx);
                    thread::spawn(move || {
                        if let Some(res) =
                            crate::unified_backend::dispatch_external_lighting(&u, &st, &prefs)
                        {
                            match res {
                                Ok(msg) => {
                                    let _ = tx.send((msg, false, false));
                                }
                                Err(e) => {
                                    let _ = tx.send((e, true, true));
                                }
                            }
                        }
                    });
                    return;
                }
            }
        }
        if let Some(w) = &self.worker {
            w.send_live_lighting(st);
        }
    }

    fn flush_instant_commit(&mut self) {
        self.instant_commit_pending = false;
        self.last_instant_commit = Some(Instant::now());
        let st = self.active_state().clone();
        if let Some(u) = self.active_unified.clone() {
            let ext_owns_perf_or_audio = u
                .owner_for(CapabilityDomain::Performance)
                .is_some_and(|e| e.backend.is_external_service())
                || u.owner_for(CapabilityDomain::Audio)
                    .is_some_and(|e| e.backend.is_external_service());
            if ext_owns_perf_or_audio {
                let u_bg = u.clone();
                let st_bg = st.clone();
                let (tx, rx) = mpsc::channel();
                self.ext_write_rx = Some(rx);
                thread::spawn(move || {
                    if let Some(res) =
                        crate::unified_backend::dispatch_external_perf_audio(&u_bg, &st_bg)
                    {
                        match res {
                            Ok(msg) => {
                                let _ = tx.send((msg, false, false));
                            }
                            Err(e) => {
                                let _ = tx.send((e, true, true));
                            }
                        }
                    }
                });
                if self.worker.is_none() {
                    return;
                }
            }
        }
        if let Some(w) = &self.worker {
            w.send_commit(st, ApplyMode::Commit, false);
        }
    }

    pub fn apply_active_profile(&mut self) {
        let st = self.active_state().clone();
        if let Some(u) = self.active_unified.clone() {
            let has_ext = u.endpoints.iter().any(|e| e.backend.is_external_service());
            if has_ext {
                let prefs = self.prefs.services.clone();
                let st_bg = st.clone();
                let (tx, rx) = mpsc::channel();
                self.ext_write_rx = Some(rx);
                thread::spawn(move || {
                    let mut msgs = Vec::new();
                    if let Some(res) =
                        crate::unified_backend::dispatch_external_lighting(&u, &st_bg, &prefs)
                    {
                        match res {
                            Ok(m) => msgs.push(m),
                            Err(e) => {
                                let _ = tx.send((e, true, true));
                                return;
                            }
                        }
                    }
                    if let Some(res) =
                        crate::unified_backend::dispatch_external_perf_audio(&u, &st_bg)
                    {
                        match res {
                            Ok(m) => msgs.push(m),
                            Err(e) => {
                                let _ = tx.send((e, true, true));
                                return;
                            }
                        }
                    }
                    if !msgs.is_empty() {
                        let _ = tx.send((msgs.join(" · "), false, true));
                    }
                });
                if self.worker.is_none() {
                    return;
                }
            }
        }
        if let Some(w) = &self.worker {
            w.send_commit(st, ApplyMode::Commit, true);
        } else if self.active_unified.is_none() {
            self.toast("Module is not running — reload to apply", true);
        }
    }

    pub fn pull_state_from_device(&mut self) {
        let cur = self.active_state().clone();
        if let Some(w) = &self.worker {
            w.send_pull_state(cur);
            self.toast("Pulling live state…", false);
        } else if let Some(u) = self.active_unified.clone() {
            let (tx, rx) = mpsc::channel();
            self.ext_pull_rx = Some(rx);
            thread::spawn(move || {
                let _ = tx.send(crate::unified_backend::pull_external_state(&u));
            });
        } else {
            self.toast("Module is not running — reload first", true);
        }
    }

    pub fn run_diagnostics_async(&mut self) {
        let cur = self.active_state().clone();
        if let Some(w) = &self.worker {
            w.send_run_diagnostics(cur);
        } else if let Some(u) = &self.active_unified {
            let sources: Vec<String> = u
                .endpoints
                .iter()
                .map(|ep| format!("{} ({})", ep.backend.label(), ep.detail))
                .collect();
            let routing: Vec<String> = u
                .domain_owners
                .iter()
                .filter_map(|(dom, oid)| {
                    u.endpoints
                        .iter()
                        .find(|e| &e.endpoint_id == oid)
                        .map(|ep| format!("{}: {}", dom.label(), ep.backend.label()))
                })
                .collect();
            self.pending_diag_report = Some(DiagnosticReport {
                ok: true,
                in_sync: true,
                summary: format!("{} active via {}", u.display_name, u.source_badges().iter().map(|b| b.label()).collect::<Vec<_>>().join(" + ")),
                divergence_items: routing,
                packet_log: sources.join("\n"),
            });
        } else {
            self.pending_diag_report = Some(DiagnosticReport {
                ok: false,
                in_sync: false,
                summary: self
                    .module_error
                    .clone()
                    .unwrap_or_else(|| "Module is not running".into()),
                ..Default::default()
            });
        }
    }

    pub fn run_maintenance_action(&mut self, action_id: &str) {
        let cur = self.active_state().clone();
        if let Some(w) = &self.worker {
            w.send_run_maintenance(action_id.to_string(), cur);
            self.toast("Running maintenance action…", false);
        } else {
            self.toast("Module is not running — reload first", true);
        }
    }

    pub fn select_profile(&mut self, profile_id: &str) {
        if self.active_data.profiles.iter().any(|p| p.id == profile_id) {
            self.active_data.active_profile_id = profile_id.to_string();
            let _ = self.storage.save_module_data(&self.active_data);
            self.dirty = false;
            let st = self.active_state().clone();
            if let Some(w) = &self.worker {
                w.send_refresh_bindings(st);
            }
            self.flush_instant_commit();
        }
    }

    pub fn create_profile_with_preset(
        &mut self,
        name: &str,
        kind: ProfileStorageKind,
        preset: Option<&ProfilePreset>,
    ) {
        let Some(mod_id) = self.active_module_id.clone() else {
            return;
        };
        let cat = self.active_category();
        let mut st = self.active_state().clone();
        if let Some(pr) = preset {
            let steps: Vec<i64> = self
                .active_performance_sections()
                .iter()
                .flat_map(|s| s.items.iter())
                .find(|it| {
                    matches!(it.control_type, PerfControlType::DpiStages)
                        && !it.discrete_steps.is_empty()
                })
                .map(|it| it.discrete_steps.iter().map(|v| v.round() as i64).collect())
                .unwrap_or_default();
            pr.apply_to_state(&mut st, &steps);
        }
        let pid = format!("prof-{}", self.active_data.profiles.len() + 1);
        self.active_data.profiles.push(PerryProfile {
            id: pid.clone(),
            name: name.to_string(),
            module_id: mod_id,
            category: cat,
            storage_kind: kind,
            onboard_slot: -1,
            module_state: st.clone(),
        });
        self.active_data.active_profile_id = pid;
        let _ = self.storage.save_module_data(&self.active_data);
        self.dirty = false;
        if let Some(w) = &self.worker {
            w.send_refresh_bindings(st);
        }
        self.flush_instant_commit();
        self.toast(format!("Created profile '{name}'"), false);
    }

    pub fn delete_profile(&mut self, profile_id: &str) {
        if self.active_data.profiles.len() <= 1 {
            self.toast("At least one profile must remain", true);
            return;
        }
        self.active_data.profiles.retain(|p| p.id != profile_id);
        if self.active_data.active_profile_id == profile_id {
            if let Some(first) = self.active_data.profiles.first() {
                self.active_data.active_profile_id = first.id.clone();
            }
        }
        let _ = self.storage.save_module_data(&self.active_data);
        self.dirty = false;
        let st = self.active_state().clone();
        if let Some(w) = &self.worker {
            w.send_refresh_bindings(st);
        }
        self.flush_instant_commit();
        self.toast("Deleted profile", false);
    }

    pub fn is_global_simulate(&self) -> bool {
        self.global_simulate
    }

    pub fn user_modules_dir(&self) -> PathBuf {
        ModuleRegistry::user_modules_dir()
    }

    pub fn set_catalog_url(&mut self, url: &str) {
        let mut p = self.prefs.clone();
        p.catalog_url = url.trim().to_string();
        self.update_preferences(p);
    }

    pub fn save_macros_and_sync(&mut self, macros: Vec<MacroDef>) {
        self.macros = macros;
        let _ = self.storage.save_macros(&self.macros);
        self.queue_host_rules_sync();
    }

    fn queue_host_rules_sync(&self) {
        if let Some(w) = &self.worker {
            w.send_sync_host_rules(self.active_state().clone());
        } else {
            let set = HostRuleSet {
                schema_version: 1,
                rules: Vec::new(),
                macros: self.macros.clone(),
            };
            let _ = save_host_rules(&set, Some(&default_host_rules_path()));
        }
    }

    pub fn install_module_from_dir(&mut self, dir: &Path) -> bool {
        match self.registry.install_from_local_dir(dir, true, None) {
            Ok(m) => {
                self.toast(format!("Installed {} v{}", m.name, m.version), false);
                true
            }
            Err(e) => {
                self.toast(format!("Install failed: {e}"), true);
                false
            }
        }
    }

    pub fn uninstall_module(&mut self, id: &str) {
        if self.active_module_id.as_deref() == Some(id) {
            self.close_workspace();
        }
        match self.registry.uninstall_module(id) {
            Ok(_) => self.toast("Removed module", false),
            Err(e) => self.toast(format!("Remove failed: {e}"), true),
        }
    }

    pub fn set_module_enabled(&mut self, id: &str, enabled: bool) {
        self.registry.set_module_enabled(id, enabled);
    }

    pub fn sync_udev_rules(&mut self) {
        let rules = self.registry.generate_udev_rules();
        let out_path = PerryStorage::default_config_dir().join("70-perry-modules.rules");
        if let Some(p) = out_path.parent() {
            let _ = std::fs::create_dir_all(p);
        }
        match std::fs::write(&out_path, rules) {
            Ok(()) => self.toast(
                format!(
                    "Wrote {} — run `perry-modctl sync-udev --apply` to reload",
                    out_path.display()
                ),
                false,
            ),
            Err(e) => self.toast(format!("udev write failed: {e}"), true),
        }
    }
}

fn merge_json_patch(target: &mut Value, patch: &Value) {
    match (target, patch) {
        (Value::Object(t), Value::Object(p)) => {
            for (k, v) in p {
                merge_json_patch(t.entry(k.clone()).or_insert(Value::Null), v);
            }
        }
        (slot, v) => *slot = v.clone(),
    }
}

/// Returns unused glibc heap pages back to the OS after heavy texture/image decoding or teardown.
#[cfg(target_os = "linux")]
pub fn trim_allocator_heap() {
    // SAFETY: `malloc_trim(0)` is a thread-safe glibc hint with no pointer arguments.
    unsafe {
        let _ = libc::malloc_trim(0);
    }
}

#[cfg(not(target_os = "linux"))]
pub fn trim_allocator_heap() {}

/// Built-in profile presets applied cleanly to any keys present in the module state.
#[derive(Debug, Clone, Copy)]
pub struct ProfilePreset {
    pub label: &'static str,
    pub suggested_name: &'static str,
    pub active_dpi_stage: usize,
    pub dpi_values: [i64; 6],
    pub polling_rate: i64,
    pub double_click_ms: i64,
}

impl ProfilePreset {
    pub const ALL: [Self; 8] = [
        Self {
            label: "Balanced",
            suggested_name: "Balanced Daily",
            active_dpi_stage: 1,
            dpi_values: [600, 1200, 1600, 2400, 3200, 6400],
            polling_rate: 500,
            double_click_ms: 200,
        },
        Self {
            label: "FPS",
            suggested_name: "FPS Low Sens",
            active_dpi_stage: 1,
            dpi_values: [600, 800, 1200, 1600, 2400, 3200],
            polling_rate: 1000,
            double_click_ms: 140,
        },
        Self {
            label: "MOBA",
            suggested_name: "MOBA / Rapid",
            active_dpi_stage: 2,
            dpi_values: [1200, 1600, 2400, 3200, 4000, 4800],
            polling_rate: 1000,
            double_click_ms: 120,
        },
        Self {
            label: "RTS",
            suggested_name: "RTS / Strategy",
            active_dpi_stage: 2,
            dpi_values: [1000, 1600, 2400, 3200, 4800, 5600],
            polling_rate: 1000,
            double_click_ms: 160,
        },
        Self {
            label: "Creative",
            suggested_name: "Creative Precision",
            active_dpi_stage: 0,
            dpi_values: [600, 800, 1000, 1200, 1600, 2400],
            polling_rate: 500,
            double_click_ms: 240,
        },
        Self {
            label: "Office",
            suggested_name: "Office / Work",
            active_dpi_stage: 1,
            dpi_values: [800, 1200, 1600, 2000, 2400, 3200],
            polling_rate: 500,
            double_click_ms: 210,
        },
        Self {
            label: "High-DPI",
            suggested_name: "High-DPI Speed",
            active_dpi_stage: 3,
            dpi_values: [1600, 3200, 4800, 6400, 9600, 12800],
            polling_rate: 1000,
            double_click_ms: 150,
        },
        Self {
            label: "Battery",
            suggested_name: "Power Saver",
            active_dpi_stage: 1,
            dpi_values: [800, 1200, 1600, 2400, 3200, 4800],
            polling_rate: 125,
            double_click_ms: 220,
        },
    ];

    pub fn apply_to_state(&self, st: &mut Value, discrete_steps: &[i64]) {
        if let Some(stages) = st.get_mut("dpi_stages").and_then(Value::as_array_mut) {
            for (i, s) in stages.iter_mut().take(6).enumerate() {
                if let Some(obj) = s.as_object_mut() {
                    let raw = self.dpi_values[i];
                    let val = if discrete_steps.is_empty() {
                        raw
                    } else {
                        *discrete_steps
                            .iter()
                            .min_by_key(|&&v| (v - raw).abs())
                            .unwrap_or(&raw)
                    };
                    obj.insert("value".into(), json!(val));
                    obj.insert("enabled".into(), json!(true));
                }
            }
            st["active_dpi_stage"] =
                json!(self.active_dpi_stage.min(stages.len().saturating_sub(1)));
        }
        if st.get("polling_rate").is_some() {
            st["polling_rate"] = json!(self.polling_rate);
        }
        if st.get("double_click_ms").is_some() {
            st["double_click_ms"] = json!(self.double_click_ms);
        }
    }
}
