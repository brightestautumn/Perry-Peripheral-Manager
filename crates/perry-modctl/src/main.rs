use clap::{Parser, Subcommand};
use perry_sdk::{
    ModuleRegistry, PerryStorage, SDK_ABI_STRING, parse_module_manifest,
    validate_luau_module_package,
};
use serde_json::json;
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Parser)]
#[command(name = "perry-modctl", about = "Offline module manager for Perry (Luau)")]
struct Cli {
    #[command(subcommand)]
    cmd: Cmd,
}

#[derive(Subcommand)]
enum Cmd {
    /// List installed modules (0 installed by default)
    List,
    /// Validate a module directory, manifest.json, and Luau module
    Validate { dir: PathBuf },
    /// Install a local module offline into user modules directory
    Install { dir: PathBuf },
    /// Uninstall an installed module by id or slug
    Remove { id_or_slug: String },
    /// Write (and optionally apply) scoped udev rules
    SyncUdev {
        #[arg(long)]
        apply: bool,
    },
    /// Export offline preferences, profiles, and macros backup
    Backup { out: PathBuf },
    /// Restore saved backup bundle
    Restore { input: PathBuf },
    /// Scaffold a new Perry-Modules/<device-name> Luau skeleton
    Init {
        dir: PathBuf,
        #[arg(long, default_value = "gamepad")]
        category: String,
        #[arg(long, default_value = "0x054c")]
        vid: String,
        #[arg(long, default_value = "0x0ce6")]
        pid: String,
    },
    /// Launch Perry GUI against a local module in simulator mode
    Simulate { dir: PathBuf },
    /// Launch developer Tap-to-Place Anchor Picker for a module
    PickAnchors { dir: PathBuf },
}

fn find_perry_exe() -> PathBuf {
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let sibling = dir.join("perry");
            if sibling.exists() {
                return sibling;
            }
        }
    }
    PathBuf::from("perry")
}

fn strip_slash(p: &Path) -> PathBuf {
    let s = p.to_string_lossy();
    PathBuf::from(s.trim_end_matches('/'))
}

fn main() {
    let cli = Cli::parse();
    let code = match cli.cmd {
        Cmd::List => cmd_list(),
        Cmd::Validate { dir } => cmd_validate(&strip_slash(&dir)),
        Cmd::Install { dir } => cmd_install(&strip_slash(&dir)),
        Cmd::Remove { id_or_slug } => cmd_remove(&id_or_slug),
        Cmd::SyncUdev { apply } => cmd_sync_udev(apply),
        Cmd::Backup { out } => cmd_backup(&out),
        Cmd::Restore { input } => cmd_restore(&input),
        Cmd::Init {
            dir,
            category,
            vid,
            pid,
        } => cmd_init(&strip_slash(&dir), &category, &vid, &pid),
        Cmd::Simulate { dir } => cmd_launch_gui(&strip_slash(&dir), false),
        Cmd::PickAnchors { dir } => cmd_launch_gui(&strip_slash(&dir), true),
    };
    if code != 0 {
        std::process::exit(code);
    }
}

fn cmd_list() -> i32 {
    let mut reg = ModuleRegistry::new();
    reg.rescan();
    if reg.modules().is_empty() {
        println!("No peripheral modules installed (zero built-in by default).");
        println!("Install offline via: perry-modctl install <Perry-Modules/device-dir>");
        return 0;
    }
    for rec in reg.modules() {
        let m = &rec.manifest;
        let state = if !rec.abi_error.is_empty() {
            format!("ABI ERROR: {}", rec.abi_error)
        } else if m.enabled {
            "enabled".into()
        } else {
            "disabled".into()
        };
        println!(
            "{}  v{}  [{}]  {}  ({})",
            m.id, m.version, m.category, m.name, state
        );
    }
    0
}

fn cmd_validate(dir: &Path) -> i32 {
    let mf = dir.join("manifest.json");
    let m = match perry_sdk::load_module_manifest_file(&mf) {
        Ok(m) => m,
        Err(e) => {
            eprintln!("Manifest invalid: {e}");
            return 1;
        }
    };
    if !m.is_abi_compatible() {
        eprintln!(
            "Incompatible sdk_abi '{}' (core expects {SDK_ABI_STRING})",
            m.sdk_abi
        );
        return 1;
    }
    if let Err(e) = validate_luau_module_package(&m, None) {
        eprintln!("Luau validation failed: {e}");
        return 1;
    }
    println!("OK: {} v{} ({}) validated cleanly.", m.name, m.version, m.id);
    0
}

fn cmd_install(dir: &Path) -> i32 {
    let mut reg = ModuleRegistry::new();
    reg.rescan();
    match reg.install_from_local_dir(dir, true, None) {
        Ok(m) => {
            println!("Installed {} v{} -> {}", m.name, m.version, m.install_dir.display());
            0
        }
        Err(e) => {
            eprintln!("Install failed: {e}");
            1
        }
    }
}

fn cmd_remove(id_or_slug: &str) -> i32 {
    let mut reg = ModuleRegistry::new();
    reg.rescan();
    match reg.uninstall_module(id_or_slug) {
        Ok(true) => {
            println!("Removed module '{id_or_slug}'.");
            0
        }
        Ok(false) => {
            eprintln!("Module not found: '{id_or_slug}'");
            1
        }
        Err(e) => {
            eprintln!("Remove failed: {e}");
            1
        }
    }
}

fn build_pkexec_install_args(rules_path: &std::path::Path) -> Vec<String> {
    vec![
        "sh".into(),
        "-c".into(),
        "install -Dm644 \"$1\" /etc/udev/rules.d/70-perry-modules.rules && udevadm control --reload-rules && udevadm trigger --subsystem-match=hidraw".into(),
        "_".into(),
        rules_path.to_string_lossy().into_owned(),
    ]
}

fn cmd_sync_udev(apply: bool) -> i32 {
    let mut reg = ModuleRegistry::new();
    reg.rescan();
    let rules = reg.generate_udev_rules();
    let out_path = PerryStorage::default_config_dir().join("70-perry-modules.rules");
    if let Some(parent) = out_path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    if let Err(e) = std::fs::write(&out_path, &rules) {
        eprintln!("Failed writing {}: {e}", out_path.display());
        return 1;
    }
    println!("Wrote scoped udev rules -> {}", out_path.display());
    if apply {
        let args = build_pkexec_install_args(&out_path);
        let status = Command::new("pkexec").args(&args).status();
        match status {
            Ok(s) if s.success() => {
                println!("Installed and reloaded /etc/udev/rules.d/70-perry-modules.rules");
                return 0;
            }
            _ => {
                eprintln!("Failed applying udev rules with pkexec.");
                return 1;
            }
        }
    }
    0
}

fn cmd_backup(out: &Path) -> i32 {
    let store = PerryStorage::default();
    match store.export_backup_file(out) {
        Ok(()) => {
            println!("Saved backup -> {}", out.display());
            0
        }
        Err(e) => {
            eprintln!("Backup failed: {e}");
            1
        }
    }
}

fn cmd_restore(input: &Path) -> i32 {
    let store = PerryStorage::default();
    match store.restore_backup_file(input) {
        Ok(b) => {
            println!(
                "Restored backup ({} module(s), {} macro(s)).",
                b.modules.len(),
                b.macros.len()
            );
            0
        }
        Err(e) => {
            eprintln!("Restore failed: {e}");
            1
        }
    }
}

fn cmd_init(dir: &Path, category: &str, vid: &str, pid: &str) -> i32 {
    if !matches!(
        category,
        "mouse" | "keyboard" | "gamepad" | "headset" | "other"
    ) {
        eprintln!("Unsupported --category '{category}' (use mouse|keyboard|gamepad|headset|other)");
        return 1;
    }
    let slug = dir
        .file_name()
        .and_then(|s| s.to_str())
        .filter(|s| !s.is_empty())
        .unwrap_or("custom-device");
    if let Err(e) = std::fs::create_dir_all(dir.join("assets")) {
        eprintln!("Failed creating {}: {e}", dir.display());
        return 1;
    }
    let is_kb = category == "keyboard";
    let manifest = json!({
        "schema_version": 1,
        "id": format!("org.perry.{slug}"),
        "slug": slug,
        "name": slug,
        "manufacturer": "Third-Party",
        "description": "Sandboxed Luau Perry peripheral module",
        "category": category,
        "version": "0.1.0",
        "sdk_abi": SDK_ABI_STRING,
        "runtime": "luau",
        "entry_script": "module.luau",
        "illustration": "",
        "requires_internet": false,
        "matches": [{ "bus": "hid", "vid": vid, "pid": pid }],
        "capabilities": {
            "controls": true,
            "lighting": true,
            "performance": true,
            "macros": !is_kb,
            "onboard_profiles": false,
            "battery": category == "gamepad" || category == "headset",
            "firmware_update": false,
            "telemetry": true,
            "keyboard_remap": false
        },
        "permissions": ["hid", "telemetry"]
    });
    if let Err(e) = parse_module_manifest(&manifest, dir) {
        eprintln!("Generated manifest invalid: {e}");
        return 1;
    }
    let manifest_json = match serde_json::to_string_pretty(&manifest) {
        Ok(s) => format!("{s}\n"),
        Err(e) => {
            eprintln!("Failed serializing manifest.json: {e}");
            return 1;
        }
    };
    if let Err(e) = std::fs::write(dir.join("manifest.json"), manifest_json) {
        eprintln!("Failed writing manifest.json: {e}");
        return 1;
    }
    let luau_src = format!(
        r##"--!strict
-- Sandboxed Perry Luau driver for {slug}
-- Executed inside perry-module-host (zero filesystem/network access).

local M = {{}}

local function default_state(): {{ [string]: any }}
    return {{
        polling_rate = 1000,
        lighting = {{
            mode = "static",
            color = "#0077FF",
            brightness = 6,
            speed = 3,
        }},
    }}
end

function M.init(_ctx: any)
end

function M.describe(_ctx: any): {{ [string]: any }}
    return {{
        device_id = "org.perry.{slug}",
        display_name = "{slug}",
        manufacturer = "Third-Party",
        model_number = "{slug}",
        category = "{category}",
        default_state = default_state(),
        controls = {{
            remap_allowed = {remap},
            inputs = {{}},
            available_actions = {{}},
        }},
        lighting = {{
            color_range = {{
                kind = "rgb8bit",
                bit_depth = 8,
                max_distinct_colors = 16777216,
                supports_wheel = true,
                range_label = "24-bit RGB (16.7M colors)",
            }},
            min_brightness = 0,
            max_brightness = 7,
            min_speed = 0,
            max_speed = 5,
            effects = {{
                {{ id = "static", name = "Static", preview_pattern = "static" }},
                {{ id = "off", name = "LED Off", preview_pattern = "off" }},
            }},
        }},
        performance_sections = {{}},
    }}
end

function M.validate_state(_ctx: any, state: any): any
    if type(state) ~= "table" then
        return default_state()
    end
    return state
end

function M.apply_state(_ctx: any, _state: any, mode: string): string
    return "Applied (" .. mode .. ")"
end

return M
"##,
        remap = if is_kb { "false" } else { "true" }
    );
    if let Err(e) = std::fs::write(dir.join("module.luau"), luau_src) {
        eprintln!("Failed writing module.luau: {e}");
        return 1;
    }
    println!("Scaffolded Luau module at {}", dir.display());
    0
}

fn cmd_launch_gui(dir: &Path, pick_anchors: bool) -> i32 {
    let m = match perry_sdk::load_module_manifest_file(&dir.join("manifest.json")) {
        Ok(m) => m,
        Err(e) => {
            eprintln!("Invalid module: {e}");
            return 1;
        }
    };
    let parent = dir.parent().unwrap_or_else(|| Path::new("."));
    let mut cmd = Command::new(find_perry_exe());
    cmd.args([
        "--simulate",
        "--modules-dir",
        &parent.to_string_lossy(),
        "--open",
        &m.id,
    ]);
    if pick_anchors {
        cmd.arg("--pick-anchors");
    }
    match cmd.status() {
        Ok(s) => s.code().unwrap_or(1),
        Err(e) => {
            eprintln!("Failed launching perry: {e}");
            1
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pkexec_install_args_never_interpolate_rules_path() {
        let evil = Path::new("/tmp/foo'; rm -rf /; echo 'bar/70-perry-modules.rules");
        let args = build_pkexec_install_args(evil);
        assert_eq!(args[0], "sh");
        assert_eq!(args[1], "-c");
        assert!(!args[2].contains("rm -rf"), "shell script must not interpolate path");
        assert!(args[2].contains("\"$1\""), "shell script must read path from positional $1");
        assert_eq!(args[4], evil.to_string_lossy());
    }
}
