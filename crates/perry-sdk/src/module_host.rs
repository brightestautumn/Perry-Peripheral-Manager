use crate::facets::{
    ActionOptionSpec, ApplyMode, ControlBindingState, ControlInputSpec, ControlsDescriptor,
    DeviceInstance, DiagnosticReport, HostInputRule, LightingDescriptor, LightingEffectSpec,
    LightingLivePreview, LightingZoneSpec, MaintenanceActionSpec, OnboardFeaturesInfo,
    PerfControlType, PerfItemSpec, PerfSectionSpec, TelemetryFrame,
};
use crate::log::{log_error, log_info, log_warn};
use crate::transport::HidTransport;
use crate::types::{
    ColorPreset, ColorRangeKind, ConnectionStatus, DeviceCategory, DeviceConnectionInfo, MacroDef,
    ModuleCapabilities, ModuleManifest, PerryError, Result,
};
use serde_json::{Value, json};
use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::sync::Mutex;
use std::sync::mpsc::{self, Receiver, RecvTimeoutError};
use std::thread;
use std::time::{Duration, Instant};

const DEFAULT_RPC_TIMEOUT: Duration = Duration::from_millis(4000);
const FAST_RPC_TIMEOUT: Duration = Duration::from_millis(700);
const LONG_RPC_TIMEOUT: Duration = Duration::from_millis(15000);
const MAX_HID_OPS_PER_RPC: usize = 1536;

pub fn find_module_host_executable() -> PathBuf {
    if let Ok(exe) = std::env::current_exe() {
        let mut dir = exe.parent();
        for _ in 0..5 {
            if let Some(d) = dir {
                let cand = d.join("perry-module-host");
                if cand.is_file() {
                    return cand;
                }
                dir = d.parent();
            }
        }
    }
    if let Ok(home) = std::env::var("HOME") {
        let local = PathBuf::from(home).join(".local/bin/perry-module-host");
        if local.is_file() {
            return local;
        }
    }
    let cwd = PathBuf::from("./perry-module-host");
    if cwd.is_file() {
        return cwd;
    }
    PathBuf::from("perry-module-host")
}

pub fn check_hid_packet_safety(
    manifest: &ModuleManifest,
    packet: &[u8],
    is_write: bool,
) -> std::result::Result<(), String> {
    if packet.is_empty() {
        return Err("HID packet cannot be empty".into());
    }
    if packet.len() > 1024 {
        return Err("HID packet exceeds 1024-byte ceiling".into());
    }
    if !manifest.has_permission("hid") {
        return Err("Module lacks 'hid' permission in manifest.json".into());
    }
    if !manifest.allowed_report_ids.is_empty() && !manifest.allowed_report_ids.contains(&packet[0]) {
        return Err(format!(
            "Report ID 0x{:02x} blocked by manifest allowed_report_ids",
            packet[0]
        ));
    }
    if is_write && packet.len() > 64 && !manifest.has_permission("firmware_update") {
        return Err(
            "Write payloads > 64 bytes require explicit 'firmware_update' permission".into(),
        );
    }
    Ok(())
}

pub fn validate_luau_module_package(
    manifest: &ModuleManifest,
    module_host_exe: Option<&Path>,
) -> Result<Value> {
    let script = manifest.resolved_entry_script_path().ok_or_else(|| {
        PerryError::Manifest(format!(
            "Invalid or escaping entry_script '{}' in module {}",
            manifest.entry_script, manifest.id
        ))
    })?;
    if !script.exists() {
        return Err(PerryError::Manifest(format!(
            "Missing Luau module entry script: {}",
            script.display()
        )));
    }
    let host = module_host_exe
        .map(PathBuf::from)
        .unwrap_or_else(find_module_host_executable);

    let output = Command::new(&host)
        .arg("--check")
        .arg(&script)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| {
            PerryError::General(format!(
                "Failed to spawn '{}' for Luau validation: {e}",
                host.display()
            ))
        })?;

    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
        return Err(PerryError::Manifest(format!(
            "Luau validation failed for {}: {stderr}",
            manifest.entry_script
        )));
    }

    let stdout = String::from_utf8_lossy(&output.stdout);
    let val: Value = serde_json::from_str(&stdout).map_err(|e| {
        PerryError::Manifest(format!("Invalid descriptor JSON from --check: {e}"))
    })?;
    if !val.is_object() {
        return Err(PerryError::Manifest(
            "Luau M.describe(ctx) must return an object/table".into(),
        ));
    }
    Ok(val)
}

fn json_to_packet(v: &Value) -> Vec<u8> {
    let Some(arr) = v.as_array() else {
        return Vec::new();
    };
    let mut out = Vec::with_capacity(arr.len());
    for el in arr {
        let Some(n) = el.as_i64() else {
            return Vec::new();
        };
        if !(0..=255).contains(&n) {
            return Vec::new();
        }
        out.push(n as u8);
    }
    out
}

fn packet_to_json(pkt: &[u8]) -> Value {
    Value::Array(pkt.iter().map(|&b| Value::from(b)).collect())
}

fn parse_controls_descriptor(
    cj: &Value,
    cat: DeviceCategory,
    opt_in_kb_remap: bool,
) -> ControlsDescriptor {
    let mut d = ControlsDescriptor {
        remap_allowed: cj
            .get("remap_allowed")
            .and_then(Value::as_bool)
            .unwrap_or(cat != DeviceCategory::Keyboard || opt_in_kb_remap)
            && (cat != DeviceCategory::Keyboard || opt_in_kb_remap),
        policy_notice: cj
            .get("policy_notice")
            .and_then(Value::as_str)
            .unwrap_or("")
            .to_string(),
        ..Default::default()
    };

    if let Some(finishes) = cj.get("shell_finishes").and_then(Value::as_array) {
        for f in finishes {
            if let Some(arr) = f.as_array() {
                if arr.len() >= 2 {
                    d.shell_finishes.push((
                        arr[0].as_str().unwrap_or("").to_string(),
                        arr[1].as_str().unwrap_or("").to_string(),
                    ));
                }
            } else if f.is_object() {
                d.shell_finishes.push((
                    f.get("id").and_then(Value::as_str).unwrap_or("").to_string(),
                    f.get("label")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .to_string(),
                ));
            }
        }
    }

    if let Some(inputs) = cj.get("inputs").and_then(Value::as_array) {
        for ij in inputs {
            let id = ij
                .get("id")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string();
            let label = ij
                .get("label")
                .and_then(Value::as_str)
                .unwrap_or(&id)
                .to_string();
            d.inputs.push(ControlInputSpec {
                id,
                label,
                svg_element_id: ij
                    .get("svg_element_id")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                anchor_x: ij.get("anchor_x").and_then(Value::as_f64).unwrap_or(0.5),
                anchor_y: ij.get("anchor_y").and_then(Value::as_f64).unwrap_or(0.5),
                kind: ij
                    .get("kind")
                    .and_then(Value::as_str)
                    .unwrap_or("button")
                    .to_string(),
                programmable: ij
                    .get("programmable")
                    .and_then(Value::as_bool)
                    .unwrap_or(true),
                supports_macros: ij
                    .get("supports_macros")
                    .and_then(Value::as_bool)
                    .unwrap_or(true),
                physical_summary: ij
                    .get("physical_summary")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
            });
        }
    }

    if let Some(actions) = cj.get("available_actions").and_then(Value::as_array) {
        for aj in actions {
            let id = aj
                .get("id")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string();
            let label = aj
                .get("label")
                .and_then(Value::as_str)
                .unwrap_or(&id)
                .to_string();
            d.available_actions.push(ActionOptionSpec {
                id,
                category: aj
                    .get("category")
                    .and_then(Value::as_str)
                    .unwrap_or("General")
                    .to_string(),
                label,
                kind: aj
                    .get("kind")
                    .and_then(Value::as_str)
                    .unwrap_or("mouse")
                    .to_string(),
                action: aj
                    .get("action")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                detail: aj
                    .get("detail")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                host_only: aj.get("host_only").and_then(Value::as_bool).unwrap_or(false),
            });
        }
    }

    d
}

fn parse_lighting_descriptor(lj: &Value) -> LightingDescriptor {
    let mut ld = LightingDescriptor::default();
    if let Some(cr) = lj.get("color_range").and_then(Value::as_object) {
        ld.color_range.kind = cr
            .get("kind")
            .and_then(Value::as_str)
            .map(ColorRangeKind::parse_lossy)
            .unwrap_or(ColorRangeKind::Rgb8Bit);
        ld.color_range.bit_depth = cr.get("bit_depth").and_then(Value::as_i64).unwrap_or(8) as i32;
        ld.color_range.max_distinct_colors = cr
            .get("max_distinct_colors")
            .and_then(Value::as_i64)
            .unwrap_or(16_777_216) as i32;
        ld.color_range.supports_wheel = cr
            .get("supports_wheel")
            .and_then(Value::as_bool)
            .unwrap_or(true);
        ld.color_range.range_label = cr
            .get("range_label")
            .and_then(Value::as_str)
            .unwrap_or("24-bit RGB (16.7M colors)")
            .to_string();
        if let Some(stops) = cr.get("indexed_stops").and_then(Value::as_array) {
            ld.color_range.indexed_stops = stops
                .iter()
                .filter_map(Value::as_str)
                .map(ToString::to_string)
                .collect();
        }
    }
    ld.min_brightness = lj.get("min_brightness").and_then(Value::as_i64).unwrap_or(0) as i32;
    ld.max_brightness = lj.get("max_brightness").and_then(Value::as_i64).unwrap_or(7) as i32;
    ld.min_speed = lj.get("min_speed").and_then(Value::as_i64).unwrap_or(0) as i32;
    ld.max_speed = lj.get("max_speed").and_then(Value::as_i64).unwrap_or(5) as i32;
    ld.supports_palette = lj
        .get("supports_palette")
        .and_then(Value::as_bool)
        .unwrap_or(false);
    ld.palette_variable_size = lj
        .get("palette_variable_size")
        .and_then(Value::as_bool)
        .unwrap_or(false);
    ld.default_palette_slots = lj
        .get("default_palette_slots")
        .and_then(Value::as_u64)
        .unwrap_or(0) as usize;
    ld.max_palette_slots = lj
        .get("max_palette_slots")
        .and_then(Value::as_u64)
        .unwrap_or(0) as usize;
    ld.supports_per_key = lj
        .get("supports_per_key")
        .and_then(Value::as_bool)
        .unwrap_or(false);

    if let Some(hl) = lj.get("miniature_svg_highlights").and_then(Value::as_array) {
        ld.miniature_svg_highlights = hl
            .iter()
            .filter_map(Value::as_str)
            .map(ToString::to_string)
            .collect();
    }
    if let Some(zs) = lj.get("zones").and_then(Value::as_array) {
        for z in zs {
            ld.zones.push(LightingZoneSpec {
                id: z.get("id").and_then(Value::as_str).unwrap_or("").to_string(),
                name: z
                    .get("name")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                svg_zone_id: z
                    .get("svg_zone_id")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
            });
        }
    }
    if let Some(efs) = lj.get("effects").and_then(Value::as_array) {
        for e in efs {
            let id = e.get("id").and_then(Value::as_str).unwrap_or("").to_string();
            let name = e
                .get("name")
                .and_then(Value::as_str)
                .unwrap_or(&id)
                .to_string();
            ld.effects.push(LightingEffectSpec {
                id,
                name,
                description: e
                    .get("description")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                preview_pattern: e
                    .get("preview_pattern")
                    .and_then(Value::as_str)
                    .unwrap_or("static")
                    .to_string(),
                uses_color: e.get("uses_color").and_then(Value::as_bool).unwrap_or(true),
                uses_palette: e
                    .get("uses_palette")
                    .and_then(Value::as_bool)
                    .unwrap_or(false),
                uses_speed: e.get("uses_speed").and_then(Value::as_bool).unwrap_or(true),
                uses_brightness: e
                    .get("uses_brightness")
                    .and_then(Value::as_bool)
                    .unwrap_or(true),
                uses_direction: e
                    .get("uses_direction")
                    .and_then(Value::as_bool)
                    .unwrap_or(false),
                uses_reactive_mask: e
                    .get("uses_reactive_mask")
                    .and_then(Value::as_bool)
                    .unwrap_or(false),
            });
        }
    }
    if let Some(ps) = lj.get("builtin_presets").and_then(Value::as_array) {
        for p in ps {
            if let Ok(cp) = serde_json::from_value::<ColorPreset>(p.clone()) {
                ld.builtin_presets.push(cp);
            }
        }
    }
    ld
}

fn parse_perf_sections(v: &Value) -> Vec<PerfSectionSpec> {
    let mut out = Vec::new();
    let Some(arr) = v.as_array() else {
        return out;
    };
    for sj in arr {
        let mut items = Vec::new();
        if let Some(iarr) = sj.get("items").and_then(Value::as_array) {
            for ij in iarr {
                let key = ij
                    .get("key")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string();
                let label = ij
                    .get("label")
                    .and_then(Value::as_str)
                    .unwrap_or(&key)
                    .to_string();
                let choices = ij
                    .get("choices")
                    .and_then(Value::as_array)
                    .map(|cs| {
                        cs.iter()
                            .filter_map(|c| {
                                if let Some(pair) = c.as_array() {
                                    if pair.len() >= 2 {
                                        let id = pair[0]
                                            .as_str()
                                            .map(ToString::to_string)
                                            .unwrap_or_else(|| pair[0].to_string());
                                        let lbl = pair[1].as_str().unwrap_or("").to_string();
                                        return Some((id, lbl));
                                    }
                                } else if c.is_object() {
                                    return Some((
                                        c.get("id").and_then(Value::as_str).unwrap_or("").into(),
                                        c.get("label")
                                            .and_then(Value::as_str)
                                            .unwrap_or("")
                                            .into(),
                                    ));
                                }
                                None
                            })
                            .collect()
                    })
                    .unwrap_or_default();
                items.push(PerfItemSpec {
                    key,
                    label,
                    description: ij
                        .get("description")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .to_string(),
                    unit: ij
                        .get("unit")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .to_string(),
                    control_type: ij
                        .get("type")
                        .and_then(Value::as_str)
                        .map(PerfControlType::parse_lossy)
                        .unwrap_or(PerfControlType::Slider),
                    min_val: ij.get("min_val").and_then(Value::as_f64).unwrap_or(0.0),
                    max_val: ij.get("max_val").and_then(Value::as_f64).unwrap_or(100.0),
                    step: ij.get("step").and_then(Value::as_f64).unwrap_or(1.0),
                    discrete_steps: ij
                        .get("discrete_steps")
                        .and_then(Value::as_array)
                        .map(|ds| ds.iter().filter_map(Value::as_f64).collect())
                        .unwrap_or_default(),
                    choices,
                    sub_labels: ij
                        .get("sub_labels")
                        .and_then(Value::as_array)
                        .map(|sl| {
                            sl.iter()
                                .filter_map(Value::as_str)
                                .map(ToString::to_string)
                                .collect()
                        })
                        .unwrap_or_default(),
                });
            }
        }
        out.push(PerfSectionSpec {
            id: sj
                .get("id")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string(),
            title: sj
                .get("title")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string(),
            subtitle: sj
                .get("subtitle")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string(),
            items,
        });
    }
    out
}

struct WorkerProcess {
    child: Option<Child>,
    stdin: Option<ChildStdin>,
    rx: Option<Receiver<std::io::Result<String>>>,
    next_id: i64,
}

impl WorkerProcess {
    fn start(host_exe: &Path, script_path: &Path) -> Result<Self> {
        let mut child = Command::new(host_exe)
            .arg(script_path)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::inherit())
            .spawn()
            .map_err(|e| {
                PerryError::General(format!(
                    "Failed starting perry-module-host '{}' for '{}': {e}",
                    host_exe.display(),
                    script_path.display()
                ))
            })?;
        let stdin = child.stdin.take();
        let stdout: ChildStdout = child
            .stdout
            .take()
            .ok_or_else(|| PerryError::General("Missing module stdout pipe".into()))?;
        let (tx, rx) = mpsc::channel();
        thread::spawn(move || {
            let mut reader = BufReader::new(stdout);
            loop {
                let mut line = String::new();
                match reader.read_line(&mut line) {
                    Ok(0) => break,
                    Ok(_) => {
                        let trimmed = line.trim_end_matches(&['\r', '\n'][..]).to_string();
                        if tx.send(Ok(trimmed)).is_err() {
                            break;
                        }
                    }
                    Err(e) => {
                        let _ = tx.send(Err(e));
                        break;
                    }
                }
            }
        });
        Ok(Self {
            child: Some(child),
            stdin,
            rx: Some(rx),
            next_id: 0,
        })
    }

    fn write_json_line(&mut self, v: &Value) -> Result<()> {
        let stdin = self
            .stdin
            .as_mut()
            .ok_or_else(|| PerryError::Transport("Module worker stdin closed".into()))?;
        let mut s = serde_json::to_string(v)?;
        s.push('\n');
        stdin.write_all(s.as_bytes())?;
        stdin.flush()?;
        Ok(())
    }

    fn call(
        &mut self,
        manifest: &ModuleManifest,
        hid: Option<&dyn HidTransport>,
        method: &str,
        params: Value,
        timeout: Duration,
    ) -> Result<(bool, Value)> {
        self.next_id += 1;
        let req_id = self.next_id;
        let req = json!({
            "id": req_id,
            "method": method,
            "params": params,
        });
        self.write_json_line(&req)?;

        let deadline = Instant::now() + timeout;
        let mut hid_ops = 0usize;

        loop {
            let rem = deadline.saturating_duration_since(Instant::now());
            if rem.is_zero() {
                self.stop();
                return Err(PerryError::Transport(format!(
                    "Module RPC '{method}' timed out"
                )));
            }
            let line = {
                let rx = self
                    .rx
                    .as_ref()
                    .ok_or_else(|| PerryError::Transport("Module worker disconnected".into()))?;
                match rx.recv_timeout(rem) {
                    Ok(Ok(l)) => l,
                    Ok(Err(e)) => {
                        self.stop();
                        return Err(PerryError::Transport(format!("Module IPC read error: {e}")));
                    }
                    Err(RecvTimeoutError::Timeout) => {
                        self.stop();
                        return Err(PerryError::Transport(format!(
                            "Module RPC '{method}' timed out"
                        )));
                    }
                    Err(RecvTimeoutError::Disconnected) => {
                        let status_note = self
                            .child
                            .as_mut()
                            .and_then(|c| c.try_wait().ok().flatten())
                            .map(|st| format!(" (status: {st})"))
                            .unwrap_or_default();
                        self.stop();
                        return Err(PerryError::Transport(format!(
                            "Module worker crashed or exited during '{method}'{status_note}"
                        )));
                    }
                }
            };
            if line.is_empty() {
                continue;
            }
            let msg: Value = serde_json::from_str(&line).map_err(|e| {
                PerryError::Transport(format!("Malformed JSON from module worker: {e}"))
            })?;

            if let Some(log) = msg.get("log") {
                let lvl = log.get("level").and_then(Value::as_str).unwrap_or("info");
                let txt = log.get("msg").and_then(Value::as_str).unwrap_or("");
                let scope = format!("module:{}", manifest.slug);
                match lvl {
                    "error" => log_error(&scope, txt),
                    "warn" => log_warn(&scope, txt),
                    _ => log_info(&scope, txt),
                }
                continue;
            }

            if msg.get("rpc").and_then(Value::as_str).is_some() {
                let reply = handle_broker_rpc(manifest, hid, &msg, &mut hid_ops);
                self.write_json_line(&reply)?;
                continue;
            }

            if let Some(mid) = msg.get("id").and_then(Value::as_i64) {
                if mid == req_id || mid == 0 {
                    if !msg.get("ok").and_then(Value::as_bool).unwrap_or(false) {
                        let err_msg = msg
                            .get("error")
                            .and_then(Value::as_str)
                            .unwrap_or("Module call failed")
                            .to_string();
                        return Err(PerryError::General(err_msg));
                    }
                    let has_fn = msg
                        .get("has_method")
                        .and_then(Value::as_bool)
                        .unwrap_or(false);
                    let res = msg.get("result").cloned().unwrap_or(Value::Null);
                    return Ok((has_fn, res));
                }
            }
        }
    }

    fn stop(&mut self) {
        if let Some(mut stdin) = self.stdin.take() {
            let _ = stdin.write_all(b"{\"id\":0,\"method\":\"shutdown\",\"params\":{}}\n");
            let _ = stdin.flush();
        }
        self.rx.take();
        if let Some(mut child) = self.child.take() {
            let deadline = Instant::now() + Duration::from_millis(250);
            loop {
                match child.try_wait() {
                    Ok(Some(_)) => break,
                    Ok(None) if Instant::now() < deadline => {
                        thread::sleep(Duration::from_millis(10));
                    }
                    _ => {
                        let _ = child.kill();
                        let _ = child.wait();
                        break;
                    }
                }
            }
        }
    }
}

impl Drop for WorkerProcess {
    fn drop(&mut self) {
        self.stop();
    }
}

fn handle_broker_rpc(
    manifest: &ModuleManifest,
    hid: Option<&dyn HidTransport>,
    req: &Value,
    hid_ops: &mut usize,
) -> Value {
    let rpc = req.get("rpc").and_then(Value::as_str).unwrap_or("");
    *hid_ops += 1;
    if *hid_ops > MAX_HID_OPS_PER_RPC {
        return json!({
            "ok": false,
            "error": format!("HID broker rate ceiling exceeded (>{MAX_HID_OPS_PER_RPC} ops per call)")
        });
    }
    let Some(hid) = hid else {
        return json!({"ok": false, "error": "No hardware transport attached"});
    };

    let res: Result<Value> = (|| match rpc {
        "hid.send_feature" | "hid.write_output" => {
            let pkt = json_to_packet(req.get("bytes").unwrap_or(&Value::Null));
            if let Err(reason) = check_hid_packet_safety(manifest, &pkt, true) {
                log_warn("hid-broker", &format!("{}: blocked write — {reason}", manifest.id));
                return Ok(json!({"ok": false, "error": reason}));
            }
            if rpc == "hid.send_feature" {
                hid.send_feature_report(&pkt)?;
            } else {
                hid.write_output_report(&pkt)?;
            }
            Ok(json!({"ok": true}))
        }
        "hid.get_feature" => {
            let rid = req.get("report_id").and_then(Value::as_i64).unwrap_or(-1);
            let len = req.get("length").and_then(Value::as_i64).unwrap_or(0);
            if !(0..=255).contains(&rid) || !(1..=1024).contains(&len) {
                return Ok(json!({"ok": false, "error": "Invalid get_feature parameters"}));
            }
            let probe = [rid as u8];
            if let Err(reason) = check_hid_packet_safety(manifest, &probe, false) {
                log_warn("hid-broker", &format!("{}: blocked read — {reason}", manifest.id));
                return Ok(json!({"ok": false, "error": reason}));
            }
            let rep = hid.get_feature_report(rid as u8, len as usize)?;
            Ok(json!({"ok": true, "bytes": packet_to_json(&rep)}))
        }
        "hid.read_input" => {
            if !manifest.has_permission("hid") && !manifest.has_permission("telemetry") {
                return Ok(json!({"ok": false, "error": "Missing 'hid' or 'telemetry' permission"}));
            }
            let timeout = req
                .get("timeout_ms")
                .and_then(Value::as_i64)
                .unwrap_or(20)
                .clamp(0, 250) as i32;
            let rep = hid.read_input_report(timeout)?;
            Ok(json!({"ok": true, "bytes": packet_to_json(&rep)}))
        }
        "hid.poll_activity" => {
            if !manifest.has_permission("hid") && !manifest.has_permission("telemetry") {
                return Ok(json!({"ok": false, "error": "Missing 'hid' or 'telemetry' permission"}));
            }
            let active = hid.poll_input_activity()?;
            Ok(json!({"ok": true, "active": active}))
        }
        _ => Ok(json!({"ok": false, "error": format!("Unknown broker RPC: {rpc}")})),
    })();

    match res {
        Ok(v) => v,
        Err(e) => json!({"ok": false, "error": e.to_string()}),
    }
}

pub struct BrokeredLuauDevice {
    manifest: ModuleManifest,
    hid: Box<dyn HidTransport>,
    worker: Mutex<WorkerProcess>,
    device_id: String,
    display_name: String,
    manufacturer: String,
    model_number: String,
    category: DeviceCategory,
    capabilities: ModuleCapabilities,
    conn_info: DeviceConnectionInfo,
    default_state: Value,
    builtin_presets: Vec<(String, Value)>,
    controls_desc: Option<ControlsDescriptor>,
    lighting_desc: Option<LightingDescriptor>,
    perf_sections: Vec<PerfSectionSpec>,
    onboard_info: Option<OnboardFeaturesInfo>,
    maintenance_actions: Vec<MaintenanceActionSpec>,
    supports_onboard_macros: bool,
}

impl BrokeredLuauDevice {
    pub fn open(
        manifest: ModuleManifest,
        hid: Box<dyn HidTransport>,
        host_exe: Option<&Path>,
    ) -> Result<Self> {
        let script = manifest.resolved_entry_script_path().ok_or_else(|| {
            PerryError::Manifest(format!("Invalid entry_script in {}", manifest.id))
        })?;
        if !script.exists() {
            return Err(PerryError::Manifest(format!(
                "Missing entry_script for module {}: {}",
                manifest.id,
                script.display()
            )));
        }
        let host = host_exe
            .map(PathBuf::from)
            .unwrap_or_else(find_module_host_executable);
        let mut worker = WorkerProcess::start(&host, &script)?;

        let info = hid.info().clone();
        let dev_ctx = json!({
            "device": {
                "vid": info.vid,
                "pid": info.pid,
                "product": info.product,
                "manufacturer": info.manufacturer,
                "serial": info.serial,
                "simulated": hid.is_simulated(),
            }
        });
        let _ = worker.call(&manifest, Some(hid.as_ref()), "init", dev_ctx, DEFAULT_RPC_TIMEOUT)?;
        let (has_desc, desc) = worker.call(
            &manifest,
            Some(hid.as_ref()),
            "describe",
            json!({}),
            DEFAULT_RPC_TIMEOUT,
        )?;
        if !has_desc || !desc.is_object() {
            return Err(PerryError::Manifest(
                "Luau module did not return descriptor table from M.describe(ctx)".into(),
            ));
        }

        let device_id = desc
            .get("device_id")
            .and_then(Value::as_str)
            .unwrap_or(&manifest.id)
            .to_string();
        let display_name = desc
            .get("display_name")
            .and_then(Value::as_str)
            .unwrap_or(&manifest.name)
            .to_string();
        let manufacturer = desc
            .get("manufacturer")
            .and_then(Value::as_str)
            .unwrap_or(&manifest.manufacturer)
            .to_string();
        let model_number = desc
            .get("model_number")
            .and_then(Value::as_str)
            .unwrap_or(&info.product)
            .to_string();
        let category = desc
            .get("category")
            .and_then(Value::as_str)
            .map(DeviceCategory::parse_lossy)
            .unwrap_or(manifest.category);

        let mut capabilities = manifest.capabilities.clone();
        if let Some(c) = desc.get("capabilities").and_then(Value::as_object) {
            if let Some(v) = c.get("controls").and_then(Value::as_bool) {
                capabilities.controls = v;
            }
            if let Some(v) = c.get("lighting").and_then(Value::as_bool) {
                capabilities.lighting = v;
            }
            if let Some(v) = c.get("performance").and_then(Value::as_bool) {
                capabilities.performance = v;
            }
            if let Some(v) = c.get("macros").and_then(Value::as_bool) {
                capabilities.macros = v;
            }
            if let Some(v) = c.get("onboard_profiles").and_then(Value::as_bool) {
                capabilities.onboard_profiles = v;
            }
            if let Some(v) = c.get("battery").and_then(Value::as_bool) {
                capabilities.battery = v;
            }
            if let Some(v) = c.get("telemetry").and_then(Value::as_bool) {
                capabilities.telemetry = v;
            }
            if let Some(v) = c.get("keyboard_remap").and_then(Value::as_bool) {
                capabilities.keyboard_remap = v && manifest.capabilities.keyboard_remap;
            }
        }

        let transport_name = desc
            .get("transport_name")
            .and_then(Value::as_str)
            .unwrap_or(if hid.is_simulated() {
                "Simulated HID"
            } else {
                "USB HID"
            })
            .to_string();
        let firmware_version = desc
            .get("firmware_version")
            .and_then(Value::as_str)
            .unwrap_or("")
            .to_string();
        let is_wireless = transport_name.to_ascii_lowercase().contains("wireless")
            || transport_name.to_ascii_lowercase().contains("2.4g")
            || transport_name.to_ascii_lowercase().contains("bluetooth");
        let conn_info = DeviceConnectionInfo {
            status: if hid.is_simulated() {
                ConnectionStatus::Simulated
            } else if is_wireless {
                ConnectionStatus::Wireless
            } else {
                ConnectionStatus::Wired
            },
            transport_name,
            device_path: info.path.clone(),
            vid: info.vid,
            pid: info.pid,
            serial: info.serial.clone(),
            firmware_version,
            battery_percent: None,
            charging: false,
            detail: if hid.is_simulated() {
                "Offline simulated transport".into()
            } else {
                format!("Bound to {}", info.path)
            },
        };

        let default_state = desc
            .get("default_state")
            .cloned()
            .unwrap_or_else(|| json!({}));

        let mut builtin_presets = Vec::new();
        if let Some(arr) = desc.get("builtin_presets").and_then(Value::as_array) {
            for p in arr {
                let id = p.get("id").and_then(Value::as_str).unwrap_or("").to_string();
                if !id.is_empty() {
                    builtin_presets.push((id, p.clone()));
                }
            }
        }

        let controls_desc = desc
            .get("controls")
            .filter(|v| v.is_object())
            .map(|c| parse_controls_descriptor(c, category, capabilities.keyboard_remap));
        let lighting_desc = desc
            .get("lighting")
            .filter(|v| v.is_object())
            .map(parse_lighting_descriptor);
        let perf_sections = desc
            .get("performance_sections")
            .map(parse_perf_sections)
            .unwrap_or_default();

        let onboard_info = desc.get("onboard").filter(|v| v.is_object()).map(|o| {
            OnboardFeaturesInfo {
                has_onboard_memory: o
                    .get("has_onboard_memory")
                    .and_then(Value::as_bool)
                    .unwrap_or(false),
                onboard_profile_slots: o
                    .get("onboard_profile_slots")
                    .and_then(Value::as_i64)
                    .unwrap_or(0) as i32,
                memory_summary: o
                    .get("memory_summary")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                firmware_capabilities: o
                    .get("firmware_capabilities")
                    .and_then(Value::as_array)
                    .map(|a| {
                        a.iter()
                            .filter_map(Value::as_str)
                            .map(ToString::to_string)
                            .collect()
                    })
                    .unwrap_or_default(),
            }
        });

        let maintenance_actions = desc
            .get("maintenance_actions")
            .and_then(Value::as_array)
            .map(|arr| {
                arr.iter()
                    .map(|a| MaintenanceActionSpec {
                        id: a.get("id").and_then(Value::as_str).unwrap_or("").into(),
                        label: a.get("label").and_then(Value::as_str).unwrap_or("").into(),
                        description: a
                            .get("description")
                            .and_then(Value::as_str)
                            .unwrap_or("")
                            .into(),
                        destructive: a
                            .get("destructive")
                            .and_then(Value::as_bool)
                            .unwrap_or(false),
                        requires_online: a
                            .get("requires_online")
                            .and_then(Value::as_bool)
                            .unwrap_or(false),
                    })
                    .collect()
            })
            .unwrap_or_default();

        let supports_onboard_macros = desc
            .get("onboard_macros")
            .and_then(Value::as_object)
            .is_some();

        Ok(Self {
            manifest,
            hid,
            worker: Mutex::new(worker),
            device_id,
            display_name,
            manufacturer,
            model_number,
            category,
            capabilities,
            conn_info,
            default_state,
            builtin_presets,
            controls_desc,
            lighting_desc,
            perf_sections,
            onboard_info,
            maintenance_actions,
            supports_onboard_macros,
        })
    }

    fn call_worker(&self, method: &str, params: Value, timeout: Duration) -> Result<(bool, Value)> {
        let mut w = self.worker.lock().unwrap_or_else(|e| e.into_inner());
        w.call(&self.manifest, Some(self.hid.as_ref()), method, params, timeout)
    }
}

impl DeviceInstance for BrokeredLuauDevice {
    fn device_id(&self) -> &str {
        &self.device_id
    }
    fn display_name(&self) -> &str {
        &self.display_name
    }
    fn manufacturer(&self) -> &str {
        &self.manufacturer
    }
    fn model_number(&self) -> &str {
        &self.model_number
    }
    fn category(&self) -> DeviceCategory {
        self.category
    }
    fn capabilities(&self) -> &ModuleCapabilities {
        &self.capabilities
    }
    fn connection_info(&self) -> &DeviceConnectionInfo {
        &self.conn_info
    }
    fn default_state(&self) -> &Value {
        &self.default_state
    }
    fn builtin_presets(&self) -> &[(String, Value)] {
        &self.builtin_presets
    }

    fn validate_state(&self, state: &Value) -> Result<Value> {
        let (has_fn, res) = self.call_worker(
            "validate_state",
            json!({"state": state}),
            DEFAULT_RPC_TIMEOUT,
        )?;
        if has_fn && !res.is_null() {
            Ok(res)
        } else {
            Ok(state.clone())
        }
    }

    fn apply_state(&mut self, state: &Value, mode: ApplyMode) -> Result<String> {
        let (_, res) = self.call_worker(
            "apply_state",
            json!({"state": state, "mode": mode.as_str()}),
            LONG_RPC_TIMEOUT,
        )?;
        Ok(res.as_str().unwrap_or("Applied").to_string())
    }

    fn dry_run_summary(&self, state: &Value) -> String {
        match self.call_worker(
            "dry_run_summary",
            json!({"state": state}),
            FAST_RPC_TIMEOUT,
        ) {
            Ok((true, Value::String(s))) => s,
            Ok((true, other)) => serde_json::to_string_pretty(&other).unwrap_or_default(),
            Ok((false, _)) => "Module does not provide a dry-run summary.".into(),
            Err(e) => format!("Dry-run failed: {e}"),
        }
    }

    fn controls_descriptor(&self) -> Option<&ControlsDescriptor> {
        self.controls_desc.as_ref()
    }

    fn read_bindings(&self, state: &Value) -> Vec<ControlBindingState> {
        let Ok((true, Value::Array(arr))) =
            self.call_worker("read_bindings", json!({"state": state}), FAST_RPC_TIMEOUT)
        else {
            return Vec::new();
        };
        arr.into_iter()
            .filter_map(|item| {
                let cid = item.get("control_id").and_then(Value::as_str)?.to_string();
                let kind = item
                    .get("kind")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string();
                let action = item
                    .get("action")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string();
                let label = item
                    .get("label")
                    .and_then(Value::as_str)
                    .unwrap_or(&action)
                    .to_string();
                Some(ControlBindingState {
                    control_id: cid,
                    kind,
                    action,
                    label,
                })
            })
            .collect()
    }

    fn write_binding(
        &self,
        state: &mut Value,
        control_id: &str,
        binding: &ControlBindingState,
    ) -> Result<()> {
        let (has_fn, res) = self.call_worker(
            "write_binding",
            json!({
                "state": state,
                "control_id": control_id,
                "binding": binding,
            }),
            DEFAULT_RPC_TIMEOUT,
        )?;
        if has_fn && res.is_object() {
            *state = res;
        }
        Ok(())
    }

    fn build_host_rules(&self, state: &Value) -> Vec<HostInputRule> {
        let Ok((true, Value::Array(arr))) =
            self.call_worker("build_host_rules", json!({"state": state}), FAST_RPC_TIMEOUT)
        else {
            return Vec::new();
        };
        arr.into_iter()
            .filter_map(|rj| {
                let mut r: HostInputRule = serde_json::from_value(rj).ok()?;
                if r.module_id.is_empty() {
                    r.module_id = self.manifest.id.clone();
                }
                if r.vid == 0 {
                    r.vid = self.conn_info.vid;
                }
                if r.pid == 0 {
                    r.pid = self.conn_info.pid;
                }
                if !self.capabilities.keyboard_remap {
                    r.allow_keyboard_remap = false;
                }
                Some(r)
            })
            .collect()
    }

    fn lighting_descriptor(&self) -> Option<&LightingDescriptor> {
        self.lighting_desc.as_ref()
    }

    fn describe_live_color(
        &self,
        state: &Value,
        hex_color: &str,
        slot_index: i32,
    ) -> LightingLivePreview {
        match self.call_worker(
            "describe_live_color",
            json!({"state": state, "hex": hex_color, "slot": slot_index}),
            FAST_RPC_TIMEOUT,
        ) {
            Ok((true, res)) if res.is_object() => LightingLivePreview {
                quantized_hex: res
                    .get("quantized_hex")
                    .and_then(Value::as_str)
                    .unwrap_or(hex_color)
                    .to_string(),
                hardware_readout: res
                    .get("hardware_readout")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
                packet_hex: res
                    .get("packet_hex")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_string(),
            },
            _ => LightingLivePreview {
                quantized_hex: hex_color.to_string(),
                hardware_readout: String::new(),
                packet_hex: String::new(),
            },
        }
    }

    fn apply_live_lighting(&mut self, state: &Value) -> Result<()> {
        let _ = self.call_worker(
            "apply_live_lighting",
            json!({"state": state}),
            FAST_RPC_TIMEOUT,
        )?;
        Ok(())
    }

    fn performance_sections(&self, state: &Value) -> Vec<PerfSectionSpec> {
        if let Ok((true, res)) = self.call_worker(
            "performance_sections",
            json!({"state": state}),
            FAST_RPC_TIMEOUT,
        ) {
            let parsed = parse_perf_sections(&res);
            if !parsed.is_empty() {
                return parsed;
            }
        }
        self.perf_sections.clone()
    }

    fn supports_onboard_macros(&self) -> bool {
        self.supports_onboard_macros
    }

    fn upload_macros(&mut self, macros: &[MacroDef]) -> Result<()> {
        let _ = self.call_worker(
            "upload_macros",
            json!({"macros": macros}),
            LONG_RPC_TIMEOUT,
        )?;
        Ok(())
    }

    fn poll_telemetry(&mut self) -> Result<TelemetryFrame> {
        let (has_fn, res) = self.call_worker("poll_telemetry", json!({}), FAST_RPC_TIMEOUT)?;
        if !has_fn || !res.is_object() {
            return Ok(TelemetryFrame::default());
        }
        let mut frame = TelemetryFrame {
            active_dpi_stage: res
                .get("active_dpi_stage")
                .and_then(Value::as_i64)
                .map(|i| i as i32),
            reactive_input_triggered: res
                .get("reactive_input_triggered")
                .and_then(Value::as_bool)
                .unwrap_or(false),
            battery_percent: res
                .get("battery_percent")
                .and_then(Value::as_i64)
                .map(|i| i as i32),
            charging: res.get("charging").and_then(Value::as_bool).unwrap_or(false),
            status_text: res
                .get("status_text")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string(),
            state_patch: res.get("state_patch").cloned().unwrap_or(Value::Null),
            resync_from_device: res
                .get("resync_from_device")
                .and_then(Value::as_bool)
                .unwrap_or(false),
            axes: Vec::new(),
        };
        if let Some(axes) = res.get("axes").and_then(Value::as_object) {
            for (k, v) in axes {
                if let Some(f) = v.as_f64() {
                    frame.axes.push((k.clone(), f));
                }
            }
        }
        if let Some(bp) = frame.battery_percent {
            self.conn_info.battery_percent = Some(bp);
            self.conn_info.charging = frame.charging;
        }
        Ok(frame)
    }

    fn onboard_info(&self) -> Option<&OnboardFeaturesInfo> {
        self.onboard_info.as_ref()
    }

    fn run_diagnostics(&mut self, local_state: &Value) -> Result<DiagnosticReport> {
        let (has_fn, res) = self.call_worker(
            "run_diagnostics",
            json!({"state": local_state}),
            LONG_RPC_TIMEOUT,
        )?;
        if !has_fn || !res.is_object() {
            return Ok(DiagnosticReport {
                ok: true,
                in_sync: true,
                summary: "Module does not implement run_diagnostics".into(),
                ..Default::default()
            });
        }
        Ok(DiagnosticReport {
            ok: res.get("ok").and_then(Value::as_bool).unwrap_or(true),
            in_sync: res.get("in_sync").and_then(Value::as_bool).unwrap_or(true),
            summary: res
                .get("summary")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string(),
            divergence_items: res
                .get("divergence_items")
                .and_then(Value::as_array)
                .map(|a| {
                    a.iter()
                        .filter_map(Value::as_str)
                        .map(ToString::to_string)
                        .collect()
                })
                .unwrap_or_default(),
            packet_log: res
                .get("packet_log")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string(),
        })
    }

    fn pull_from_device(&mut self, current_state: &Value) -> Result<(Value, Vec<String>)> {
        let (has_fn, res) = self.call_worker(
            "pull_from_device",
            json!({"state": current_state}),
            LONG_RPC_TIMEOUT,
        )?;
        if !has_fn || !res.is_object() {
            return Ok((current_state.clone(), Vec::new()));
        }
        let next = res
            .get("state")
            .cloned()
            .unwrap_or_else(|| current_state.clone());
        let notes = res
            .get("notes")
            .and_then(Value::as_array)
            .map(|a| {
                a.iter()
                    .filter_map(Value::as_str)
                    .map(ToString::to_string)
                    .collect()
            })
            .unwrap_or_default();
        Ok((next, notes))
    }

    fn maintenance_actions(&self) -> &[MaintenanceActionSpec] {
        &self.maintenance_actions
    }

    fn run_maintenance_action(
        &mut self,
        action_id: &str,
        current_state: &Value,
    ) -> Result<(Value, String)> {
        let (_, res) = self.call_worker(
            "run_maintenance_action",
            json!({"action_id": action_id, "state": current_state}),
            LONG_RPC_TIMEOUT,
        )?;
        let st = res
            .get("state")
            .cloned()
            .unwrap_or_else(|| current_state.clone());
        let msg = res
            .get("message")
            .and_then(Value::as_str)
            .unwrap_or("Completed")
            .to_string();
        Ok((st, msg))
    }
}
