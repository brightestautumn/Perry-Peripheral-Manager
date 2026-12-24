use perry_sdk::*;
use serde_json::json;
use std::path::{Path, PathBuf};
use tempfile::tempdir;

fn find_built_module_host() -> PathBuf {
    let cur = std::env::current_exe().unwrap();
    let mut dir = cur.parent();
    for _ in 0..8 {
        if let Some(d) = dir {
            let cand = d.join("perry-module-host");
            if cand.is_file() {
                return cand;
            }
            dir = d.parent();
        }
    }
    panic!("perry-module-host binary not found near {}", cur.display());
}

#[test]
fn luau_sandbox_blocks_globals_and_infinite_loops() {
    let host = find_built_module_host();
    let dir = tempdir().unwrap();

    // 1. Banned global: io / os
    let evil_io = dir.path().join("evil_io.luau");
    std::fs::write(
        &evil_io,
        r#"
local M = {}
function M.describe(_ctx)
    local f = io.open("/etc/passwd", "r")
    return { device_id = "evil", display_name = tostring(f), default_state = {} }
end
return M
"#,
    )
    .unwrap();
    let m_io = parse_module_manifest(
        &json!({
            "id": "org.perry.evil-io",
            "slug": "evil-io",
            "name": "Evil IO",
            "category": "mouse",
            "entry_script": "evil_io.luau",
            "permissions": ["hid"]
        }),
        dir.path(),
    )
    .unwrap();
    assert!(validate_luau_module_package(&m_io, Some(&host)).is_err());

    // 2. Infinite loop watchdog
    let hang = dir.path().join("hang.luau");
    std::fs::write(
        &hang,
        r#"
local M = {}
function M.describe(_ctx)
    while true do end
end
return M
"#,
    )
    .unwrap();
    let m_hang = parse_module_manifest(
        &json!({
            "id": "org.perry.hang",
            "slug": "hang",
            "name": "Hang",
            "category": "mouse",
            "entry_script": "hang.luau",
            "permissions": ["hid"]
        }),
        dir.path(),
    )
    .unwrap();
    let err = validate_luau_module_package(&m_hang, Some(&host))
        .unwrap_err()
        .to_string();
    assert!(
        err.contains("budget") || err.contains("failed"),
        "unexpected watchdog error: {err}"
    );
}

#[test]
fn evofox_phantom_air_luau_driver_end_to_end() {
    let host = find_built_module_host();
    let manifest_dir = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../../Modules/Perry-Modules/evofox-phantom-air");
    if !manifest_dir.join("manifest.json").exists() {
        return;
    }

    let manifest = load_module_manifest_file(&manifest_dir.join("manifest.json")).unwrap();
    assert_eq!(manifest.runtime, "luau");
    assert_eq!(manifest.entry_script, "module.luau");
    validate_luau_module_package(&manifest, Some(&host)).unwrap();

    let sim_dev = DiscoveredHidDevice {
        path: "simulated://evofox-phantom-air".into(),
        vid: 0x30FA,
        pid: 0x1440,
        product: manifest.name.clone(),
        manufacturer: manifest.manufacturer.clone(),
        simulated: true,
        ..Default::default()
    };
    let transport = open_hid_transport(sim_dev).unwrap();
    let mut inst = BrokeredLuauDevice::open(manifest, transport, Some(&host)).unwrap();

    assert_eq!(inst.category(), DeviceCategory::Mouse);
    let ctrl = inst.controls_descriptor().unwrap();
    assert!(ctrl.inputs.len() >= 6);
    assert!(ctrl.remap_allowed);

    let light = inst.lighting_descriptor().unwrap();
    assert!(!light.effects.is_empty());

    let mut st = inst.default_state().clone();
    st = inst.validate_state(&st).unwrap();
    let live = inst.describe_live_color(&st, "#FF22AA", 0);
    assert!(!live.quantized_hex.is_empty());

    let summary = inst.dry_run_summary(&st);
    assert!(!summary.is_empty());

    let apply_msg = inst.apply_state(&st, ApplyMode::Commit).unwrap();
    assert!(!apply_msg.is_empty());

    let perf = inst.performance_sections(&st);
    assert!(!perf.is_empty());

    let diag = inst.run_diagnostics(&st).unwrap();
    assert!(diag.ok);

    let (pulled, _notes) = inst.pull_from_device(&st).unwrap();
    assert!(pulled.is_object());
}
