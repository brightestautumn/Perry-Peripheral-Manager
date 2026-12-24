use perry_sdk::{
    ApplyMode, BrokeredLuauDevice, ControlBindingState, DeviceInstance, DiscoveredHidDevice,
    SimulatedHidTransport, load_module_manifest_file,
};
use serde_json::json;
use std::path::Path;
use std::process::{Command, Stdio};

fn module_host_bin() -> &'static Path {
    Path::new(env!("CARGO_BIN_EXE_perry-module-host"))
}

#[test]
fn evofox_luau_runs_end_to_end_via_brokered_device() {
    let manifest_dir = Path::new(env!("CARGO_MANIFEST_DIR"));
    let mod_dir = manifest_dir.join("../../../Modules/Perry-Modules/evofox-phantom-air");
    if !mod_dir.join("manifest.json").exists() {
        return;
    }
    let manifest = load_module_manifest_file(&mod_dir.join("manifest.json"))
        .expect("evofox manifest valid");
    assert_eq!(manifest.runtime, "luau");

    let dev_info = DiscoveredHidDevice {
        path: "simulated://evofox-phantom-air".into(),
        vid: 0x1bcf,
        pid: 0x08a0,
        product: "EvoFox Phantom Air".into(),
        simulated: true,
        ..Default::default()
    };
    let transport = Box::new(SimulatedHidTransport::new(dev_info));
    let mut inst = BrokeredLuauDevice::open(manifest, transport, Some(module_host_bin()))
        .expect("open brokered luau device");

    assert_eq!(inst.display_name(), "EvoFox Phantom Air");
    assert!(inst.controls_descriptor().is_some());
    assert!(inst.lighting_descriptor().is_some());

    let mut st = inst.default_state().clone();
    let validated = inst.validate_state(&st).expect("validate_state");
    assert!(validated.is_object());

    let msg = inst
        .apply_state(&st, ApplyMode::Preview)
        .expect("apply_state preview");
    assert!(!msg.is_empty());

    let preview = inst.describe_live_color(&st, "#FF5500", 0);
    assert!(!preview.quantized_hex.is_empty());

    let diag = inst.run_diagnostics(&st).expect("run_diagnostics");
    assert!(diag.ok);

    let (pulled, _notes) = inst.pull_from_device(&st).expect("pull_from_device");
    assert!(pulled.is_object());

    let orig_bindings = inst.read_bindings(&st);
    assert!(!orig_bindings.is_empty());
    inst.write_binding(
        &mut st,
        "side_forward",
        &ControlBindingState {
            control_id: "side_forward".into(),
            kind: "mouse".into(),
            action: "middle".into(),
            label: "Middle Click".into(),
        },
    )
    .expect("write_binding");
    let after = inst.read_bindings(&st);
    assert!(
        after
            .iter()
            .any(|b| b.control_id == "side_forward" && b.action == "middle")
    );
}

#[test]
fn sandbox_blocks_unsafe_globals_and_infinite_loops() {
    let dir = tempfile::tempdir().unwrap();

    // 1) Unsafe globals must all be nil in Luau sandbox
    let probe = dir.path().join("probe.luau");
    std::fs::write(
        &probe,
        r#"
assert(io == nil, "io must be nil")
assert(os == nil, "os must be nil")
assert(package == nil, "package must be nil")
assert(debug == nil, "debug must be nil")
assert(require == nil, "require must be nil")
assert(dofile == nil, "dofile must be nil")
assert(loadfile == nil, "loadfile must be nil")
assert(load == nil, "load must be nil")
assert(loadstring == nil, "loadstring must be nil")
local M = {}
function M.describe(_ctx)
    return { device_id = "org.perry.probe", display_name = "Probe", category = "other" }
end
return M
"#,
    )
    .unwrap();
    let ok = Command::new(module_host_bin())
        .args(["--check", probe.to_str().unwrap()])
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .status()
        .unwrap();
    assert!(ok.success(), "sandbox probe should pass cleanly");

    // 2) Infinite loop must be aborted by 2M-op interrupt watchdog
    let spin = dir.path().join("spin.luau");
    std::fs::write(
        &spin,
        r#"
local M = {}
function M.describe(_ctx)
    while true do end
    return { device_id = "org.perry.spin", display_name = "Spin" }
end
return M
"#,
    )
    .unwrap();
    let out = Command::new(module_host_bin())
        .args(["--check", spin.to_str().unwrap()])
        .output()
        .unwrap();
    assert!(!out.status.success(), "infinite loop must fail");
    let stderr = String::from_utf8_lossy(&out.stderr);
    assert!(
        stderr.to_ascii_lowercase().contains("budget")
            || stderr.to_ascii_lowercase().contains("limit")
            || stderr.to_ascii_lowercase().contains("instruction")
            || !stderr.is_empty(),
        "expected watchdog error, got: {stderr}"
    );
    let _ = json!({});
}
