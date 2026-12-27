use crate::backends::{
    BackendEndpoint, BackendKind, CapabilityDomain, ServiceProbeStatus, ServiceState,
};
use crate::types::{ConnectionStatus, DeviceCategory};
use serde_json::Value;
use std::process::{Command, Stdio};

fn parse_hex_u16(raw: Option<&Value>) -> Option<u16> {
    let s = raw?.as_str()?.trim();
    let hex = s
        .strip_prefix("0x")
        .or_else(|| s.strip_prefix("0X"))
        .unwrap_or(s);
    u16::from_str_radix(hex, 16).ok().filter(|&v| v != 0)
}

pub fn parse_json_output(raw: &str) -> Result<Vec<BackendEndpoint>, String> {
    let root: Value = serde_json::from_str(raw).map_err(|e| format!("Invalid JSON: {e}"))?;
    let Some(devices) = root.get("devices").and_then(Value::as_array) else {
        return Ok(Vec::new());
    };

    let mut out = Vec::new();
    for (idx, dev) in devices.iter().enumerate() {
        let name = dev
            .get("device")
            .or_else(|| dev.get("product"))
            .and_then(Value::as_str)
            .unwrap_or("Headset")
            .trim()
            .to_string();
        let vendor = dev
            .get("vendor")
            .and_then(Value::as_str)
            .unwrap_or("")
            .trim()
            .to_string();
        let vid = parse_hex_u16(dev.get("id_vendor"));
        let pid = parse_hex_u16(dev.get("id_product"));

        let mut domains = vec![CapabilityDomain::Audio, CapabilityDomain::DeviceInfo];
        if let Some(caps) = dev.get("capabilities").and_then(Value::as_array) {
            if caps
                .iter()
                .filter_map(Value::as_str)
                .any(|c| c.eq_ignore_ascii_case("CAP_LIGHTS"))
            {
                domains.push(CapabilityDomain::Lighting);
            }
        }

        let (battery_percent, charging) = match dev.get("battery") {
            Some(b) => {
                let status = b
                    .get("status")
                    .and_then(Value::as_str)
                    .unwrap_or("")
                    .to_ascii_uppercase();
                let level = b
                    .get("level")
                    .and_then(Value::as_i64)
                    .map(|l| l as i32)
                    .filter(|&l| (0..=100).contains(&l));
                let is_charging = status.contains("CHARGING");
                let pct = if status == "BATTERY_AVAILABLE" || is_charging {
                    level
                } else {
                    None
                };
                (pct, is_charging)
            }
            None => (None, false),
        };

        let endpoint_id = match (vid, pid) {
            (Some(v), Some(p)) => format!("headsetcontrol:{v:04x}:{p:04x}:{idx}"),
            _ => format!("headsetcontrol:idx:{idx}"),
        };

        out.push(BackendEndpoint {
            endpoint_id,
            backend: BackendKind::HeadsetControl,
            display_name: name,
            manufacturer: vendor,
            category: DeviceCategory::Headset,
            vid,
            pid,
            serial: None,
            domains,
            battery_percent,
            charging,
            status: ConnectionStatus::Wired,
            detail: "HeadsetControl JSON CLI".into(),
            trusted_luau_tested: false,
        });
    }
    Ok(out)
}

pub fn probe() -> (ServiceProbeStatus, Vec<BackendEndpoint>) {
    let output = Command::new("headsetcontrol")
        .arg("-o")
        .arg("json")
        .stdin(Stdio::null())
        .stderr(Stdio::piped())
        .stdout(Stdio::piped())
        .output();

    let output = match output {
        Ok(o) => o,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            return (
                ServiceProbeStatus::new(
                    BackendKind::HeadsetControl,
                    true,
                    ServiceState::NotInstalled,
                    "headsetcontrol binary not found in PATH",
                ),
                Vec::new(),
            );
        }
        Err(e) => {
            return (
                ServiceProbeStatus::new(
                    BackendKind::HeadsetControl,
                    true,
                    ServiceState::Error,
                    format!("Failed to run headsetcontrol: {e}"),
                ),
                Vec::new(),
            );
        }
    };

    let stdout = String::from_utf8_lossy(&output.stdout);
    if stdout.trim().is_empty() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        let lower = stderr.to_ascii_lowercase();
        let no_dev = output.status.success()
            || lower.contains("no supported")
            || lower.contains("no device")
            || lower.contains("not found");
        let msg = if stderr.trim().is_empty() {
            "No supported headset connected".to_string()
        } else {
            stderr.trim().lines().next().unwrap_or("").to_string()
        };
        let state = if no_dev {
            ServiceState::Connected
        } else {
            ServiceState::Error
        };
        return (
            ServiceProbeStatus::new(BackendKind::HeadsetControl, true, state, msg),
            Vec::new(),
        );
    }

    match parse_json_output(&stdout) {
        Ok(endpoints) => {
            let mut st = ServiceProbeStatus::new(
                BackendKind::HeadsetControl,
                true,
                ServiceState::Connected,
                if endpoints.is_empty() {
                    "Ready (no supported headset connected)".into()
                } else {
                    format!("{} headset(s) detected", endpoints.len())
                },
            );
            st.device_count = endpoints.len();
            (st, endpoints)
        }
        Err(e) => (
            ServiceProbeStatus::new(
                BackendKind::HeadsetControl,
                true,
                ServiceState::Error,
                e,
            ),
            Vec::new(),
        ),
    }
}

/// Toggle LED lights on supported headsets via HeadsetControl (`-l 0|1`).
pub fn set_lights(enabled: bool) -> Result<(), String> {
    let val = if enabled { "1" } else { "0" };
    let status = Command::new("headsetcontrol")
        .arg("-l")
        .arg(val)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Failed to invoke headsetcontrol: {e}"))?;
    if status.status.success() {
        Ok(())
    } else {
        Err(String::from_utf8_lossy(&status.stderr).trim().to_string())
    }
}

/// Set sidetone level (0..=128) via HeadsetControl (`-s`).
pub fn set_sidetone(level: u8) -> Result<(), String> {
    let clamped = level.min(128).to_string();
    let status = Command::new("headsetcontrol")
        .arg("-s")
        .arg(clamped)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Failed to invoke headsetcontrol: {e}"))?;
    if status.status.success() {
        Ok(())
    } else {
        Err(String::from_utf8_lossy(&status.stderr).trim().to_string())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_headsetcontrol_json() {
        let sample = r#"{
            "name": "HeadsetControl",
            "device_count": 1,
            "devices": [{
                "device": "Arctis Nova 7",
                "vendor": "SteelSeries",
                "id_vendor": "0x1038",
                "id_product": "0x2202",
                "capabilities": ["CAP_SIDETONE", "CAP_BATTERY_STATUS", "CAP_LIGHTS"],
                "battery": { "status": "BATTERY_AVAILABLE", "level": 76 }
            }]
        }"#;
        let eps = parse_json_output(sample).unwrap();
        assert_eq!(eps.len(), 1);
        assert_eq!(eps[0].display_name, "Arctis Nova 7");
        assert_eq!(eps[0].vid, Some(0x1038));
        assert_eq!(eps[0].pid, Some(0x2202));
        assert_eq!(eps[0].battery_percent, Some(76));
        assert!(eps[0].has_domain(CapabilityDomain::Audio));
        assert!(eps[0].has_domain(CapabilityDomain::Lighting));
    }
}
