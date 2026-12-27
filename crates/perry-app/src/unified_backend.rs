//! Bridges `UnifiedDevice` (single or merged across Luau + external services) into Perry's
//! native `DeviceSnapshot` UI and routes Lighting / Performance / Audio reads & writes to
//! whichever backend currently owns each capability domain.

use crate::module_worker::DeviceSnapshot;
use perry_sdk::{
    BackendKind, CapabilityDomain, ConnectionStatus, DeviceCategory, DeviceConnectionInfo,
    LightingDescriptor, LightingEffectSpec, LightingZoneSpec, ModuleCapabilities, ModuleManifest,
    ModuleStatus, PerfControlType, PerfItemSpec, PerfSectionSpec, ServicesPreferences,
    UnifiedDevice, providers,
};
use serde_json::{Value, json};
use std::path::PathBuf;

fn parse_rgb_hex(hex: &str) -> (u8, u8, u8) {
    let clean = hex.trim().trim_start_matches('#');
    if clean.len() == 6 {
        let r = u8::from_str_radix(&clean[0..2], 16).unwrap_or(0);
        let g = u8::from_str_radix(&clean[2..4], 16).unwrap_or(200);
        let b = u8::from_str_radix(&clean[4..6], 16).unwrap_or(180);
        (r, g, b)
    } else {
        (0, 200, 180)
    }
}

pub fn external_lighting_descriptor(backend: BackendKind) -> LightingDescriptor {
    let effects = match backend {
        BackendKind::HeadsetControl => vec![
            LightingEffectSpec {
                id: "single_static".into(),
                name: "On".into(),
                description: "Enable headset LED lights".into(),
                preview_pattern: "static".into(),
                uses_color: false,
                uses_palette: false,
                uses_speed: false,
                uses_brightness: false,
                uses_direction: false,
                uses_reactive_mask: false,
            },
            LightingEffectSpec {
                id: "off".into(),
                name: "Off".into(),
                description: "Turn headset lights off".into(),
                preview_pattern: "off".into(),
                uses_color: false,
                uses_palette: false,
                uses_speed: false,
                uses_brightness: false,
                uses_direction: false,
                uses_reactive_mask: false,
            },
        ],
        _ => vec![
            LightingEffectSpec {
                id: "single_static".into(),
                name: "Static".into(),
                description: format!("Solid color controlled via {}", backend.label()),
                preview_pattern: "static".into(),
                uses_color: true,
                uses_palette: false,
                uses_speed: false,
                uses_brightness: backend != BackendKind::OpenRgb,
                uses_direction: false,
                uses_reactive_mask: false,
            },
            LightingEffectSpec {
                id: "off".into(),
                name: "Off".into(),
                description: "Turn LEDs off".into(),
                preview_pattern: "off".into(),
                uses_color: false,
                uses_palette: false,
                uses_speed: false,
                uses_brightness: false,
                uses_direction: false,
                uses_reactive_mask: false,
            },
        ],
    };

    LightingDescriptor {
        min_brightness: 0,
        max_brightness: if backend == BackendKind::OpenRazer { 100 } else { 255 },
        min_speed: 0,
        max_speed: 0,
        supports_palette: false,
        palette_variable_size: false,
        default_palette_slots: 0,
        max_palette_slots: 0,
        supports_per_key: false,
        miniature_svg_highlights: Vec::new(),
        zones: vec![LightingZoneSpec {
            id: "all".into(),
            name: format!("All LEDs ({})", backend.label()),
            svg_zone_id: String::new(),
        }],
        effects,
        builtin_presets: Vec::new(),
        ..Default::default()
    }
}

pub fn external_perf_sections(unified: &UnifiedDevice) -> Vec<PerfSectionSpec> {
    let mut sections = Vec::new();

    if let Some(perf_ep) = unified.owner_for(CapabilityDomain::Performance) {
        if matches!(perf_ep.backend, BackendKind::Libratbag | BackendKind::OpenRazer) {
            let mut items = vec![PerfItemSpec {
                key: "polling_rate_hz".into(),
                label: "USB Polling Rate".into(),
                description: format!("Report rate via {}", perf_ep.backend.label()),
                unit: "Hz".into(),
                control_type: PerfControlType::Segmented,
                min_val: 125.0,
                max_val: 1000.0,
                step: 1.0,
                discrete_steps: vec![125.0, 250.0, 500.0, 1000.0],
                choices: vec![
                    ("125".into(), "125 Hz".into()),
                    ("250".into(), "250 Hz".into()),
                    ("500".into(), "500 Hz".into()),
                    ("1000".into(), "1000 Hz".into()),
                ],
                sub_labels: Vec::new(),
            }];
            if perf_ep.backend == BackendKind::Libratbag {
                items.push(PerfItemSpec {
                    key: "dpi_stages".into(),
                    label: "DPI Stages".into(),
                    description: "Configure sensitivity stages via ratbagd".into(),
                    unit: "DPI".into(),
                    control_type: PerfControlType::DpiStages,
                    min_val: 50.0,
                    max_val: 25600.0,
                    step: 50.0,
                    discrete_steps: Vec::new(),
                    choices: Vec::new(),
                    sub_labels: Vec::new(),
                });
            } else {
                items.push(PerfItemSpec {
                    key: "dpi".into(),
                    label: "DPI".into(),
                    description: "Sensor DPI via OpenRazer".into(),
                    unit: "DPI".into(),
                    control_type: PerfControlType::Slider,
                    min_val: 100.0,
                    max_val: 20000.0,
                    step: 100.0,
                    discrete_steps: Vec::new(),
                    choices: Vec::new(),
                    sub_labels: Vec::new(),
                });
            }
            sections.push(PerfSectionSpec {
                id: "ext_perf".into(),
                title: "Sensor & Polling".into(),
                subtitle: format!("Managed by {}", perf_ep.backend.label()),
                items,
            });
        }
    }

    if let Some(audio_ep) = unified.owner_for(CapabilityDomain::Audio) {
        if audio_ep.backend == BackendKind::HeadsetControl {
            sections.push(PerfSectionSpec {
                id: "ext_audio".into(),
                title: "Headset Audio".into(),
                subtitle: "Managed by HeadsetControl".into(),
                items: vec![
                    PerfItemSpec {
                        key: "sidetone".into(),
                        label: "Sidetone (Mic Monitoring)".into(),
                        description: "How loudly your microphone plays back in the headset".into(),
                        unit: "".into(),
                        control_type: PerfControlType::Slider,
                        min_val: 0.0,
                        max_val: 128.0,
                        step: 1.0,
                        discrete_steps: Vec::new(),
                        choices: Vec::new(),
                        sub_labels: Vec::new(),
                    },
                    PerfItemSpec {
                        key: "lights_enabled".into(),
                        label: "Headset Lights".into(),
                        description: "Toggle earcup / mic LEDs".into(),
                        unit: "".into(),
                        control_type: PerfControlType::Toggle,
                        min_val: 0.0,
                        max_val: 1.0,
                        step: 1.0,
                        discrete_steps: Vec::new(),
                        choices: Vec::new(),
                        sub_labels: Vec::new(),
                    },
                ],
            });
        }
    }

    sections
}

pub fn default_external_state(unified: &UnifiedDevice) -> Value {
    json!({
        "lighting": {
            "mode": "single_static",
            "color": "#00B4A2",
            "brightness": 255,
            "speed": 0,
            "mode_palettes": {}
        },
        "polling_rate_hz": 1000,
        "dpi": 1600,
        "active_dpi_stage": 0,
        "dpi_stages": [
            { "dpi": 800, "enabled": true, "color": "#FF0000" },
            { "dpi": 1600, "enabled": true, "color": "#00FF00" },
            { "dpi": 3200, "enabled": true, "color": "#0000FF" }
        ],
        "sidetone": 0,
        "lights_enabled": true,
        "_category": unified.category.as_str()
    })
}

pub fn storage_key_for_unified(unified_id: &str) -> String {
    let mut out: String = unified_id
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || matches!(c, '-' | '_' | '.') {
                c
            } else {
                '_'
            }
        })
        .collect();
    if out.is_empty() {
        out = "external_device".into();
    }
    format!("ext.{out}")
}

/// Synthesizes a native `DeviceSnapshot` for a pure external-service `UnifiedDevice`
/// so all standard Perry tabs render identically without a Luau worker.
pub fn build_external_snapshot(unified: &UnifiedDevice) -> (ModuleManifest, DeviceSnapshot) {
    let sources: Vec<&str> = unified.source_badges().iter().map(|b| b.label()).collect();
    let lighting_owner = unified.owner_for(CapabilityDomain::Lighting).map(|e| e.backend);
    let has_perf = unified.has_domain(CapabilityDomain::Performance)
        || unified.has_domain(CapabilityDomain::Audio);
    let has_lighting = lighting_owner.is_some();

    let manifest = ModuleManifest {
        id: storage_key_for_unified(&unified.id),
        slug: storage_key_for_unified(&unified.id),
        name: unified.display_name.clone(),
        manufacturer: if unified.manufacturer.is_empty() {
            sources.join(" · ")
        } else {
            unified.manufacturer.clone()
        },
        description: format!("Managed via {}", sources.join(" + ")),
        category: unified.category,
        version: "service".into(),
        status: ModuleStatus::Tested,
        capabilities: ModuleCapabilities {
            controls: false,
            lighting: has_lighting,
            performance: has_perf,
            macros: false,
            onboard_profiles: false,
            battery: unified.battery_percent.is_some(),
            firmware_update: false,
            telemetry: false,
            keyboard_remap: false,
        },
        enabled: true,
        install_dir: PathBuf::new(),
        ..Default::default()
    };

    let conn_info = DeviceConnectionInfo {
        status: if matches!(unified.status, ConnectionStatus::Wired | ConnectionStatus::Wireless) {
            unified.status
        } else {
            ConnectionStatus::Wired
        },
        transport_name: sources.join(" · "),
        device_path: unified
            .endpoints
            .iter()
            .map(|e| e.detail.as_str())
            .filter(|d| !d.is_empty())
            .collect::<Vec<_>>()
            .join(" · "),
        vid: unified.vid.unwrap_or(0),
        pid: unified.pid.unwrap_or(0),
        serial: unified.serial.clone().unwrap_or_default(),
        firmware_version: "External Service".into(),
        battery_percent: unified.battery_percent,
        charging: unified.charging,
        detail: sources.join(" · "),
    };

    let snap = DeviceSnapshot {
        manifest: manifest.clone(),
        category: unified.category,
        capabilities: manifest.capabilities.clone(),
        conn_info,
        default_state: default_external_state(unified),
        controls_desc: None,
        lighting_desc: lighting_owner.map(external_lighting_descriptor),
        perf_sections: external_perf_sections(unified),
        maintenance_actions: Vec::new(),
    };
    (manifest, snap)
}

/// Applies external-domain overlays onto a Luau `DeviceSnapshot` when the user has
/// merged an external service onto that Luau device (e.g., Lighting from OpenRGB).
pub fn apply_external_overlays(snap: &mut DeviceSnapshot, unified: &UnifiedDevice) {
    if let Some(light_ep) = unified.owner_for(CapabilityDomain::Lighting) {
        if light_ep.backend.is_external_service() {
            snap.lighting_desc = Some(external_lighting_descriptor(light_ep.backend));
            snap.capabilities.lighting = true;
        }
    }
    if let Some(audio_ep) = unified.owner_for(CapabilityDomain::Audio) {
        if audio_ep.backend == BackendKind::HeadsetControl {
            snap.perf_sections.retain(|s| s.id != "ext_audio");
            snap.perf_sections
                .extend(external_perf_sections(unified).into_iter().filter(|s| s.id == "ext_audio"));
            snap.capabilities.performance = true;
        }
    }
    if let Some(perf_ep) = unified.owner_for(CapabilityDomain::Performance) {
        if matches!(perf_ep.backend, BackendKind::Libratbag | BackendKind::OpenRazer) {
            snap.perf_sections.retain(|s| s.id != "ext_perf");
            snap.perf_sections
                .extend(external_perf_sections(unified).into_iter().filter(|s| s.id == "ext_perf"));
            snap.capabilities.performance = true;
        }
    }
}

/// Dispatches Lighting edits if the Lighting domain is owned by an external service.
/// Returns `None` when Lighting is owned by the Luau module.
pub fn dispatch_external_lighting(
    unified: &UnifiedDevice,
    state: &Value,
    prefs: &ServicesPreferences,
) -> Option<Result<String, String>> {
    let ep = unified.owner_for(CapabilityDomain::Lighting)?;
    if !ep.backend.is_external_service() {
        return None;
    }

    let mode = state
        .pointer("/lighting/mode")
        .and_then(Value::as_str)
        .unwrap_or("single_static");
    let off = mode == "off";
    let hex = state
        .pointer("/lighting/color")
        .and_then(Value::as_str)
        .unwrap_or("#00B4A2");
    let (r, g, b) = parse_rgb_hex(hex);
    let brightness = state
        .pointer("/lighting/brightness")
        .and_then(Value::as_i64)
        .unwrap_or(255)
        .clamp(0, 255) as u8;

    let res = match ep.backend {
        BackendKind::OpenRgb => {
            let idx: u32 = ep
                .endpoint_id
                .strip_prefix("openrgb:")
                .and_then(|s| s.parse().ok())
                .unwrap_or(0);
            let r_res = if off {
                providers::openrgb::set_off(&prefs.openrgb_host, prefs.openrgb_port, idx)
            } else {
                providers::openrgb::set_solid_color(
                    &prefs.openrgb_host,
                    prefs.openrgb_port,
                    idx,
                    r,
                    g,
                    b,
                )
            };
            r_res.map(|()| "Applied lighting via OpenRGB".to_string())
        }
        BackendKind::Libratbag => {
            let path = ep.endpoint_id.strip_prefix("ratbag:").unwrap_or(&ep.endpoint_id);
            let (rr, gg, bb) = if off { (0, 0, 0) } else { (r, g, b) };
            providers::dbus_services::ratbag_set_solid_color(path, rr, gg, bb, brightness)
                .map(|()| "Applied lighting via libratbag".to_string())
        }
        BackendKind::OpenRazer => {
            let serial = ep.endpoint_id.strip_prefix("openrazer:").unwrap_or(&ep.endpoint_id);
            providers::dbus_services::razer_set_lighting(serial, r, g, b, brightness.min(100), off)
                .map(|()| "Applied lighting via OpenRazer".to_string())
        }
        BackendKind::HeadsetControl => {
            providers::headsetcontrol::set_lights(!off)
                .map(|()| "Updated headset lights via HeadsetControl".to_string())
        }
        BackendKind::LuauModule => return None,
    };
    Some(res)
}

/// Dispatches Performance / Audio edits if those domains are owned by external services.
/// Returns `None` if neither domain is owned by an external service.
pub fn dispatch_external_perf_audio(
    unified: &UnifiedDevice,
    state: &Value,
) -> Option<Result<String, String>> {
    let mut ran_any = false;
    let mut msgs = Vec::new();

    if let Some(ep) = unified.owner_for(CapabilityDomain::Performance) {
        match ep.backend {
            BackendKind::Libratbag => {
                ran_any = true;
                let path = ep.endpoint_id.strip_prefix("ratbag:").unwrap_or(&ep.endpoint_id);
                let hz = state
                    .get("polling_rate_hz")
                    .and_then(Value::as_u64)
                    .map(|v| v as u32);
                let active_stage = state
                    .get("active_dpi_stage")
                    .and_then(Value::as_u64)
                    .unwrap_or(0) as usize;
                let stages: Vec<u32> = state
                    .get("dpi_stages")
                    .and_then(Value::as_array)
                    .map(|arr| {
                        arr.iter()
                            .filter_map(|s| s.get("dpi").and_then(Value::as_u64).map(|d| d as u32))
                            .collect()
                    })
                    .unwrap_or_default();
                if let Err(e) =
                    providers::dbus_services::ratbag_apply_settings(path, &stages, active_stage, hz)
                {
                    return Some(Err(e));
                }
                msgs.push("libratbag");
            }
            BackendKind::OpenRazer => {
                ran_any = true;
                let serial = ep.endpoint_id.strip_prefix("openrazer:").unwrap_or(&ep.endpoint_id);
                if let Some(dpi) = state.get("dpi").and_then(Value::as_u64) {
                    if let Err(e) = providers::dbus_services::razer_set_dpi(serial, dpi as u32) {
                        return Some(Err(e));
                    }
                }
                if let Some(hz) = state.get("polling_rate_hz").and_then(Value::as_u64) {
                    if let Err(e) = providers::dbus_services::razer_set_poll_rate(serial, hz as u32) {
                        return Some(Err(e));
                    }
                }
                msgs.push("OpenRazer");
            }
            _ => {}
        }
    }

    if let Some(ep) = unified.owner_for(CapabilityDomain::Audio) {
        if ep.backend == BackendKind::HeadsetControl {
            ran_any = true;
            if let Some(sidetone) = state.get("sidetone").and_then(Value::as_u64) {
                if let Err(e) = providers::headsetcontrol::set_sidetone(sidetone.min(128) as u8) {
                    return Some(Err(e));
                }
            }
            if let Some(lights_on) = state.get("lights_enabled").and_then(Value::as_bool) {
                if let Err(e) = providers::headsetcontrol::set_lights(lights_on) {
                    return Some(Err(e));
                }
            }
            msgs.push("HeadsetControl");
        }
    }

    if ran_any {
        Some(Ok(format!("Applied via {}", msgs.join(" + "))))
    } else {
        None
    }
}

/// Pulls live state from attached external backends into a JSON patch object.
pub fn pull_external_state(unified: &UnifiedDevice) -> Result<Value, String> {
    let mut patch = serde_json::Map::new();
    let mut notes = Vec::new();

    if let Some(ep) = unified.owner_for(CapabilityDomain::Performance) {
        match ep.backend {
            BackendKind::Libratbag => {
                let path = ep.endpoint_id.strip_prefix("ratbag:").unwrap_or(&ep.endpoint_id);
                let st = providers::dbus_services::ratbag_read_state(path)?;
                if st.report_rate_hz > 0 {
                    patch.insert("polling_rate_hz".into(), json!(st.report_rate_hz));
                }
                if !st.resolutions.is_empty() {
                    let mut active_idx = 0usize;
                    let stages: Vec<Value> = st
                        .resolutions
                        .iter()
                        .enumerate()
                        .map(|(i, (_p, dpi, active))| {
                            if *active {
                                active_idx = i;
                            }
                            json!({ "dpi": dpi, "enabled": true })
                        })
                        .collect();
                    patch.insert("dpi_stages".into(), Value::Array(stages));
                    patch.insert("active_dpi_stage".into(), json!(active_idx));
                }
                notes.push("libratbag");
            }
            BackendKind::OpenRazer => {
                let serial = ep.endpoint_id.strip_prefix("openrazer:").unwrap_or(&ep.endpoint_id);
                let st = providers::dbus_services::razer_read_state(serial)?;
                if st.dpi_x > 0 {
                    patch.insert("dpi".into(), json!(st.dpi_x));
                }
                if st.poll_rate_hz > 0 {
                    patch.insert("polling_rate_hz".into(), json!(st.poll_rate_hz));
                }
                patch.insert("lighting_brightness".into(), json!(st.brightness));
                notes.push("OpenRazer");
            }
            _ => {}
        }
    }

    if patch.is_empty() {
        Ok(json!({ "_pulled": false }))
    } else {
        Ok(Value::Object(patch))
    }
}

/// First standard tab that makes sense for a `UnifiedDevice`.
pub fn initial_tab_for_unified(unified: &UnifiedDevice) -> perry_sdk::DeviceTabId {
    let tabs = unified.category.standard_tabs();
    if unified.has_domain(CapabilityDomain::Controls) && tabs.contains(&perry_sdk::DeviceTabId::Controls) {
        return perry_sdk::DeviceTabId::Controls;
    }
    if unified.has_domain(CapabilityDomain::Audio) && tabs.contains(&perry_sdk::DeviceTabId::Audio) {
        return perry_sdk::DeviceTabId::Audio;
    }
    if unified.has_domain(CapabilityDomain::Performance) && tabs.contains(&perry_sdk::DeviceTabId::Performance) {
        return perry_sdk::DeviceTabId::Performance;
    }
    if unified.has_domain(CapabilityDomain::Lighting) && tabs.contains(&perry_sdk::DeviceTabId::Lighting) {
        return perry_sdk::DeviceTabId::Lighting;
    }
    tabs[0]
}

#[cfg(test)]
mod tests {
    use super::*;
    use perry_sdk::{BackendEndpoint, merge_endpoints};

    #[test]
    fn builds_snapshot_for_merged_ratbag_and_openrgb_device() {
        let ratbag = BackendEndpoint {
            endpoint_id: "ratbag:/org/freedesktop/ratbag1/device/hidraw3".into(),
            backend: BackendKind::Libratbag,
            display_name: "G502 HERO".into(),
            manufacturer: "Logitech".into(),
            category: DeviceCategory::Mouse,
            vid: Some(0x046d),
            pid: Some(0xc08b),
            serial: None,
            domains: vec![
                CapabilityDomain::Controls,
                CapabilityDomain::Performance,
                CapabilityDomain::Lighting,
            ],
            battery_percent: None,
            charging: false,
            status: ConnectionStatus::Wired,
            detail: "ratbagd".into(),
            trusted_luau_tested: false,
        };
        let openrgb = BackendEndpoint {
            endpoint_id: "openrgb:0".into(),
            backend: BackendKind::OpenRgb,
            display_name: "G502 HERO".into(),
            manufacturer: "Logitech".into(),
            category: DeviceCategory::Mouse,
            vid: Some(0x046d),
            pid: Some(0xc08b),
            serial: None,
            domains: vec![CapabilityDomain::Lighting],
            battery_percent: None,
            charging: false,
            status: ConnectionStatus::Wired,
            detail: "OpenRGB".into(),
            trusted_luau_tested: false,
        };
        let unified = merge_endpoints(vec![ratbag, openrgb], &ServicesPreferences::default());
        assert_eq!(unified.len(), 1);
        let (_m, snap) = build_external_snapshot(&unified[0]);
        assert!(snap.lighting_desc.is_some());
        assert!(!snap.perf_sections.is_empty());
        assert!(snap.lighting_desc.unwrap().zones[0].name.contains("OpenRGB"));
    }
}
