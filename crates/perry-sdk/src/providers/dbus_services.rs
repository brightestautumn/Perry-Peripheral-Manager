use crate::backends::{
    BackendEndpoint, BackendKind, CapabilityDomain, ServiceProbeStatus, ServiceState,
};
use crate::types::{ConnectionStatus, DeviceCategory};
use serde_json::Value;
use std::process::{Command, Stdio};

fn busctl_get_property(
    user_bus: bool,
    service: &str,
    object_path: &str,
    interface: &str,
    property: &str,
) -> Result<Value, String> {
    let mut cmd = Command::new("busctl");
    if user_bus {
        cmd.arg("--user");
    }
    cmd.args([
        "--json=short",
        "get-property",
        service,
        object_path,
        interface,
        property,
    ])
    .stdin(Stdio::null())
    .stdout(Stdio::piped())
    .stderr(Stdio::piped());

    let out = cmd.output().map_err(|e| {
        if e.kind() == std::io::ErrorKind::NotFound {
            "busctl not found (systemd required for D-Bus probing)".to_string()
        } else {
            e.to_string()
        }
    })?;
    if !out.status.success() {
        return Err(String::from_utf8_lossy(&out.stderr).trim().to_string());
    }
    serde_json::from_slice(&out.stdout).map_err(|e| format!("Invalid busctl JSON: {e}"))
}

fn busctl_call(
    user_bus: bool,
    service: &str,
    object_path: &str,
    interface: &str,
    method: &str,
) -> Result<Value, String> {
    let mut cmd = Command::new("busctl");
    if user_bus {
        cmd.arg("--user");
    }
    cmd.args([
        "--json=short",
        "call",
        service,
        object_path,
        interface,
        method,
    ])
    .stdin(Stdio::null())
    .stdout(Stdio::piped())
    .stderr(Stdio::piped());

    let out = cmd.output().map_err(|e| {
        if e.kind() == std::io::ErrorKind::NotFound {
            "busctl not found (systemd required for D-Bus probing)".to_string()
        } else {
            e.to_string()
        }
    })?;
    if !out.status.success() {
        return Err(String::from_utf8_lossy(&out.stderr).trim().to_string());
    }
    serde_json::from_slice(&out.stdout).map_err(|e| format!("Invalid busctl JSON: {e}"))
}

fn parse_ratbag_device_paths(val: &Value) -> Vec<String> {
    val.get("data")
        .and_then(Value::as_array)
        .map(|arr| {
            arr.iter()
                .filter_map(Value::as_str)
                .filter(|s| s.starts_with('/'))
                .map(str::to_string)
                .collect()
        })
        .unwrap_or_default()
}

fn parse_vid_pid_from_ratbag_id(model: &str) -> (Option<u16>, Option<u16>) {
    // ratbag `Model` property is typically formatted as "usb:046d:c08b:0" or "bluetooth:046d:b023:0".
    let parts: Vec<&str> = model.split(':').collect();
    if parts.len() >= 3 {
        let vid = u16::from_str_radix(parts[1].trim(), 16).ok().filter(|&v| v != 0);
        let pid = u16::from_str_radix(parts[2].trim(), 16).ok().filter(|&p| p != 0);
        (vid, pid)
    } else {
        (None, None)
    }
}

fn is_libratbag_installed() -> bool {
    crate::backends::is_binary_installed("ratbagd")
        || std::path::Path::new("/usr/share/dbus-1/system-services/org.freedesktop.ratbag1.service")
            .is_file()
        || std::path::Path::new("/usr/lib/ratbagd").is_file()
}

fn is_openrazer_installed() -> bool {
    crate::backends::is_binary_installed("openrazer-daemon")
        || std::path::Path::new("/usr/share/dbus-1/services/org.razer.service").is_file()
        || std::path::Path::new("/usr/lib/openrazer/openrazer-daemon").is_file()
}

pub fn probe_libratbag() -> (ServiceProbeStatus, Vec<BackendEndpoint>) {
    const SVC: &str = "org.freedesktop.ratbag1";
    const MGR_PATH: &str = "/org/freedesktop/ratbag1";
    const MGR_IFACE: &str = "org.freedesktop.ratbag1.Manager";
    const DEV_IFACE: &str = "org.freedesktop.ratbag1.Device";

    if !is_libratbag_installed() {
        return (
            ServiceProbeStatus::new(
                BackendKind::Libratbag,
                true,
                ServiceState::NotInstalled,
                "ratbagd not installed",
            ),
            Vec::new(),
        );
    }

    let devs_val = match busctl_get_property(false, SVC, MGR_PATH, MGR_IFACE, "Devices") {
        Ok(v) => v,
        Err(e) => {
            let state = if e.contains("busctl not found") {
                ServiceState::Error
            } else {
                ServiceState::NotRunning
            };
            let detail = if state == ServiceState::NotRunning {
                "Installed, not running (start ratbagd)".into()
            } else {
                e
            };
            return (
                ServiceProbeStatus::new(BackendKind::Libratbag, true, state, detail),
                Vec::new(),
            );
        }
    };

    let paths = parse_ratbag_device_paths(&devs_val);
    let mut endpoints = Vec::new();
    for path in paths {
        let name = busctl_get_property(false, SVC, &path, DEV_IFACE, "Name")
            .ok()
            .and_then(|v| v.get("data").and_then(Value::as_str).map(str::to_string))
            .unwrap_or_else(|| "ratbag Mouse".into());
        let model = busctl_get_property(false, SVC, &path, DEV_IFACE, "Model")
            .ok()
            .and_then(|v| v.get("data").and_then(Value::as_str).map(str::to_string))
            .unwrap_or_default();
        let (vid, pid) = parse_vid_pid_from_ratbag_id(&model);

        endpoints.push(BackendEndpoint {
            endpoint_id: format!("ratbag:{path}"),
            backend: BackendKind::Libratbag,
            display_name: name,
            manufacturer: String::new(),
            category: DeviceCategory::Mouse,
            vid,
            pid,
            serial: None,
            domains: vec![
                CapabilityDomain::Controls,
                CapabilityDomain::Performance,
                CapabilityDomain::Lighting,
                CapabilityDomain::DeviceInfo,
            ],
            battery_percent: None,
            charging: false,
            status: ConnectionStatus::Wired,
            detail: format!("ratbagd ({model})"),
            trusted_luau_tested: false,
        });
    }

    let mut st = ServiceProbeStatus::new(
        BackendKind::Libratbag,
        true,
        ServiceState::Connected,
        format!("Connected ({} mouse/mice)", endpoints.len()),
    );
    st.device_count = endpoints.len();
    (st, endpoints)
}

fn parse_openrazer_serials(val: &Value) -> Vec<String> {
    val.get("data")
        .and_then(Value::as_array)
        .and_then(|outer| outer.first())
        .and_then(Value::as_array)
        .map(|arr| {
            arr.iter()
                .filter_map(Value::as_str)
                .map(str::to_string)
                .collect()
        })
        .unwrap_or_default()
}

fn map_razer_type(raw: &str) -> DeviceCategory {
    match raw.trim().to_ascii_lowercase().as_str() {
        "mouse" => DeviceCategory::Mouse,
        "keyboard" | "keypad" => DeviceCategory::Keyboard,
        "headset" => DeviceCategory::Headset,
        _ => DeviceCategory::Other,
    }
}

pub fn probe_openrazer() -> (ServiceProbeStatus, Vec<BackendEndpoint>) {
    const SVC: &str = "org.razer";
    const MGR_PATH: &str = "/org/razer";
    const MGR_IFACE: &str = "razer.devices";
    const MISC_IFACE: &str = "razer.device.misc";

    if !is_openrazer_installed() {
        return (
            ServiceProbeStatus::new(
                BackendKind::OpenRazer,
                true,
                ServiceState::NotInstalled,
                "openrazer-daemon not installed",
            ),
            Vec::new(),
        );
    }

    let serials_val = match busctl_call(true, SVC, MGR_PATH, MGR_IFACE, "getDevices") {
        Ok(v) => v,
        Err(e) => {
            let state = if e.contains("busctl not found") {
                ServiceState::Error
            } else {
                ServiceState::NotRunning
            };
            let detail = if state == ServiceState::NotRunning {
                "Installed, not running (start openrazer-daemon)".into()
            } else {
                e
            };
            return (
                ServiceProbeStatus::new(BackendKind::OpenRazer, true, state, detail),
                Vec::new(),
            );
        }
    };

    let serials = parse_openrazer_serials(&serials_val);
    let mut endpoints = Vec::new();
    for serial in serials {
        let dev_path = format!("/org/razer/device/{serial}");
        let name = busctl_call(true, SVC, &dev_path, MISC_IFACE, "getDeviceName")
            .ok()
            .and_then(|v| {
                v.get("data")
                    .and_then(Value::as_array)
                    .and_then(|a| a.first())
                    .and_then(Value::as_str)
                    .map(str::to_string)
            })
            .unwrap_or_else(|| format!("Razer Device ({serial})"));
        let dev_type = busctl_call(true, SVC, &dev_path, MISC_IFACE, "getDeviceType")
            .ok()
            .and_then(|v| {
                v.get("data")
                    .and_then(Value::as_array)
                    .and_then(|a| a.first())
                    .and_then(Value::as_str)
                    .map(str::to_string)
            })
            .unwrap_or_default();
        let category = map_razer_type(&dev_type);
        let vid_pid = busctl_call(true, SVC, &dev_path, MISC_IFACE, "getVidPid")
            .ok()
            .and_then(|v| {
                let arr = v
                    .get("data")
                    .and_then(Value::as_array)
                    .and_then(|a| a.first())
                    .and_then(Value::as_array)?;
                let vid = arr.first().and_then(Value::as_u64).map(|x| x as u16)?;
                let pid = arr.get(1).and_then(Value::as_u64).map(|x| x as u16)?;
                Some((vid, pid))
            });

        let mut domains = vec![CapabilityDomain::Lighting, CapabilityDomain::DeviceInfo];
        match category {
            DeviceCategory::Mouse => {
                domains.push(CapabilityDomain::Controls);
                domains.push(CapabilityDomain::Performance);
            }
            DeviceCategory::Keyboard => {
                domains.push(CapabilityDomain::Controls);
                domains.push(CapabilityDomain::Macros);
            }
            DeviceCategory::Headset => {
                domains.push(CapabilityDomain::Audio);
            }
            _ => {}
        }

        endpoints.push(BackendEndpoint {
            endpoint_id: format!("openrazer:{serial}"),
            backend: BackendKind::OpenRazer,
            display_name: name,
            manufacturer: "Razer".into(),
            category,
            vid: vid_pid.map(|(v, _)| v),
            pid: vid_pid.map(|(_, p)| p),
            serial: Some(serial),
            domains,
            battery_percent: None,
            charging: false,
            status: ConnectionStatus::Wired,
            detail: "openrazer-daemon D-Bus".into(),
            trusted_luau_tested: false,
        });
    }

    let mut st = ServiceProbeStatus::new(
        BackendKind::OpenRazer,
        true,
        ServiceState::Connected,
        format!("Connected ({} device(s))", endpoints.len()),
    );
    st.device_count = endpoints.len();
    (st, endpoints)
}

#[derive(Debug, Clone, Default)]
pub struct RatbagDeviceState {
    pub active_profile_path: String,
    pub report_rate_hz: u32,
    pub resolutions: Vec<(String, u32, bool)>, // (object_path, dpi, is_active)
    pub leds: Vec<String>,
}

#[derive(Debug, Clone, Default)]
pub struct RazerDeviceState {
    pub dpi_x: u32,
    pub dpi_y: u32,
    pub max_dpi: u32,
    pub poll_rate_hz: u32,
    pub brightness: u8,
    pub battery_percent: Option<i32>,
    pub charging: bool,
}

fn busctl_set_property(
    user_bus: bool,
    service: &str,
    object_path: &str,
    interface: &str,
    property: &str,
    signature: &str,
    values: &[&str],
) -> Result<(), String> {
    let mut cmd = Command::new("busctl");
    if user_bus {
        cmd.arg("--user");
    }
    cmd.args([
        "set-property",
        service,
        object_path,
        interface,
        property,
        signature,
    ])
    .args(values)
    .stdin(Stdio::null())
    .stdout(Stdio::null())
    .stderr(Stdio::piped());
    let out = cmd.output().map_err(|e| e.to_string())?;
    if out.status.success() {
        Ok(())
    } else {
        Err(String::from_utf8_lossy(&out.stderr).trim().to_string())
    }
}

fn busctl_call_args(
    user_bus: bool,
    service: &str,
    object_path: &str,
    interface: &str,
    method: &str,
    signature: &str,
    values: &[&str],
) -> Result<(), String> {
    let mut cmd = Command::new("busctl");
    if user_bus {
        cmd.arg("--user");
    }
    cmd.args(["call", service, object_path, interface, method]);
    if !signature.is_empty() {
        cmd.arg(signature).args(values);
    }
    cmd.stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::piped());
    let out = cmd.output().map_err(|e| e.to_string())?;
    if out.status.success() {
        Ok(())
    } else {
        Err(String::from_utf8_lossy(&out.stderr).trim().to_string())
    }
}

pub fn ratbag_read_state(dev_path: &str) -> Result<RatbagDeviceState, String> {
    const SVC: &str = "org.freedesktop.ratbag1";
    const DEV_IFACE: &str = "org.freedesktop.ratbag1.Device";
    const PROF_IFACE: &str = "org.freedesktop.ratbag1.Profile";
    const RES_IFACE: &str = "org.freedesktop.ratbag1.Resolution";

    let profiles = parse_ratbag_device_paths(&busctl_get_property(
        false, SVC, dev_path, DEV_IFACE, "Profiles",
    )?);
    let mut st = RatbagDeviceState::default();
    let mut active_prof = profiles.first().cloned().unwrap_or_default();
    for p in &profiles {
        if busctl_get_property(false, SVC, p, PROF_IFACE, "IsActive")
            .ok()
            .and_then(|v| v.get("data").and_then(Value::as_bool))
            == Some(true)
        {
            active_prof = p.clone();
            break;
        }
    }
    if active_prof.is_empty() {
        return Ok(st);
    }
    st.report_rate_hz = busctl_get_property(false, SVC, &active_prof, PROF_IFACE, "ReportRate")
        .ok()
        .and_then(|v| v.get("data").and_then(Value::as_u64))
        .unwrap_or(1000) as u32;
    if let Ok(res_val) = busctl_get_property(false, SVC, &active_prof, PROF_IFACE, "Resolutions") {
        for rpath in parse_ratbag_device_paths(&res_val) {
            let dpi = busctl_get_property(false, SVC, &rpath, RES_IFACE, "Resolution")
                .ok()
                .and_then(|v| {
                    v.get("data").and_then(|d| {
                        d.as_u64()
                            .or_else(|| d.as_array().and_then(|a| a.first()).and_then(Value::as_u64))
                    })
                })
                .unwrap_or(800) as u32;
            let active = busctl_get_property(false, SVC, &rpath, RES_IFACE, "IsActive")
                .ok()
                .and_then(|v| v.get("data").and_then(Value::as_bool))
                .unwrap_or(false);
            st.resolutions.push((rpath, dpi, active));
        }
    }
    if let Ok(led_val) = busctl_get_property(false, SVC, &active_prof, PROF_IFACE, "Leds") {
        st.leds = parse_ratbag_device_paths(&led_val);
    }
    st.active_profile_path = active_prof;
    Ok(st)
}

pub fn ratbag_apply_settings(
    dev_path: &str,
    dpi_stages: &[u32],
    active_stage: usize,
    report_rate_hz: Option<u32>,
) -> Result<(), String> {
    const SVC: &str = "org.freedesktop.ratbag1";
    const DEV_IFACE: &str = "org.freedesktop.ratbag1.Device";
    const PROF_IFACE: &str = "org.freedesktop.ratbag1.Profile";
    const RES_IFACE: &str = "org.freedesktop.ratbag1.Resolution";

    let cur = ratbag_read_state(dev_path)?;
    if cur.active_profile_path.is_empty() {
        return Err("No active ratbag profile found".into());
    }
    if let Some(hz) = report_rate_hz {
        let hz_s = hz.to_string();
        let _ = busctl_set_property(
            false,
            SVC,
            &cur.active_profile_path,
            PROF_IFACE,
            "ReportRate",
            "u",
            &[&hz_s],
        );
    }
    for (idx, (rpath, _old_dpi, _)) in cur.resolutions.iter().enumerate() {
        if let Some(&dpi) = dpi_stages.get(idx) {
            let dpi_s = dpi.clamp(50, 40_000).to_string();
            let _ = busctl_set_property(false, SVC, rpath, RES_IFACE, "Resolution", "u", &[&dpi_s]);
        }
        if idx == active_stage {
            let _ = busctl_call_args(false, SVC, rpath, RES_IFACE, "SetActive", "", &[]);
        }
    }
    busctl_call_args(false, SVC, dev_path, DEV_IFACE, "Commit", "", &[])
}

pub fn ratbag_set_solid_color(dev_path: &str, r: u8, g: u8, b: u8, brightness: u8) -> Result<(), String> {
    const SVC: &str = "org.freedesktop.ratbag1";
    const DEV_IFACE: &str = "org.freedesktop.ratbag1.Device";
    const LED_IFACE: &str = "org.freedesktop.ratbag1.Led";

    let cur = ratbag_read_state(dev_path)?;
    let rs = r.to_string();
    let gs = g.to_string();
    let bs = b.to_string();
    let brs = brightness.to_string();
    for lpath in &cur.leds {
        let _ = busctl_set_property(false, SVC, lpath, LED_IFACE, "Mode", "u", &["1"]);
        let _ = busctl_set_property(
            false,
            SVC,
            lpath,
            LED_IFACE,
            "Color",
            "(uuu)",
            &[&rs, &gs, &bs],
        );
        let _ = busctl_set_property(false, SVC, lpath, LED_IFACE, "Brightness", "u", &[&brs]);
    }
    busctl_call_args(false, SVC, dev_path, DEV_IFACE, "Commit", "", &[])
}

pub fn razer_read_state(serial: &str) -> Result<RazerDeviceState, String> {
    const SVC: &str = "org.razer";
    let path = format!("/org/razer/device/{serial}");
    let mut st = RazerDeviceState::default();
    if let Ok(v) = busctl_call(true, SVC, &path, "razer.device.dpi", "getDPI") {
        if let Some(arr) = v
            .get("data")
            .and_then(Value::as_array)
            .and_then(|a| a.first())
            .and_then(Value::as_array)
        {
            st.dpi_x = arr.first().and_then(Value::as_u64).unwrap_or(800) as u32;
            st.dpi_y = arr.get(1).and_then(Value::as_u64).unwrap_or(st.dpi_x as u64) as u32;
        }
    }
    if let Ok(v) = busctl_call(true, SVC, &path, "razer.device.dpi", "maxDPI") {
        st.max_dpi = v
            .get("data")
            .and_then(Value::as_array)
            .and_then(|a| a.first())
            .and_then(Value::as_u64)
            .unwrap_or(20_000) as u32;
    }
    if let Ok(v) = busctl_call(true, SVC, &path, "razer.device.misc", "getPollRate") {
        st.poll_rate_hz = v
            .get("data")
            .and_then(Value::as_array)
            .and_then(|a| a.first())
            .and_then(Value::as_u64)
            .unwrap_or(1000) as u32;
    }
    if let Ok(v) = busctl_call(true, SVC, &path, "razer.device.lighting.brightness", "getBrightness") {
        st.brightness = v
            .get("data")
            .and_then(Value::as_array)
            .and_then(|a| a.first())
            .and_then(Value::as_f64)
            .unwrap_or(100.0)
            .clamp(0.0, 100.0) as u8;
    }
    if let Ok(v) = busctl_call(true, SVC, &path, "razer.device.power", "getBattery") {
        st.battery_percent = v
            .get("data")
            .and_then(Value::as_array)
            .and_then(|a| a.first())
            .and_then(Value::as_f64)
            .map(|p| p.round() as i32)
            .filter(|&p| (0..=100).contains(&p));
    }
    if let Ok(v) = busctl_call(true, SVC, &path, "razer.device.power", "isCharging") {
        st.charging = v
            .get("data")
            .and_then(Value::as_array)
            .and_then(|a| a.first())
            .and_then(Value::as_bool)
            .unwrap_or(false);
    }
    Ok(st)
}

pub fn razer_set_dpi(serial: &str, dpi: u32) -> Result<(), String> {
    let path = format!("/org/razer/device/{serial}");
    let d = dpi.clamp(100, 35_000).to_string();
    busctl_call_args(true, "org.razer", &path, "razer.device.dpi", "setDPI", "qq", &[&d, &d])
}

pub fn razer_set_poll_rate(serial: &str, hz: u32) -> Result<(), String> {
    let path = format!("/org/razer/device/{serial}");
    let h = hz.to_string();
    busctl_call_args(true, "org.razer", &path, "razer.device.misc", "setPollRate", "q", &[&h])
}

pub fn razer_set_lighting(serial: &str, r: u8, g: u8, b: u8, brightness: u8, off: bool) -> Result<(), String> {
    let path = format!("/org/razer/device/{serial}");
    let br = brightness.min(100).to_string();
    let _ = busctl_call_args(
        true,
        "org.razer",
        &path,
        "razer.device.lighting.brightness",
        "setBrightness",
        "d",
        &[&br],
    );
    if off {
        busctl_call_args(true, "org.razer", &path, "razer.device.lighting.chroma", "setNone", "", &[])
    } else {
        let rs = r.to_string();
        let gs = g.to_string();
        let bs = b.to_string();
        busctl_call_args(
            true,
            "org.razer",
            &path,
            "razer.device.lighting.chroma",
            "setStatic",
            "yyy",
            &[&rs, &gs, &bs],
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_ratbag_model_vid_pid() {
        assert_eq!(
            parse_vid_pid_from_ratbag_id("usb:046d:c08b:0"),
            (Some(0x046d), Some(0xc08b))
        );
        assert_eq!(
            parse_vid_pid_from_ratbag_id("bluetooth:046d:b023:0"),
            (Some(0x046d), Some(0xb023))
        );
        assert_eq!(parse_vid_pid_from_ratbag_id("unknown"), (None, None));
    }

    #[test]
    fn parses_ratbag_and_openrazer_busctl_json() {
        let ratbag = serde_json::json!({
            "type": "ao",
            "data": ["/org/freedesktop/ratbag1/device/hidraw3"]
        });
        assert_eq!(
            parse_ratbag_device_paths(&ratbag),
            vec!["/org/freedesktop/ratbag1/device/hidraw3"]
        );

        let razer = serde_json::json!({
            "type": "as",
            "data": [["XX23456789"]]
        });
        assert_eq!(parse_openrazer_serials(&razer), vec!["XX23456789"]);
    }
}
