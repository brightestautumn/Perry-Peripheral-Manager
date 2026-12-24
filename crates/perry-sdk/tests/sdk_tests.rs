use perry_sdk::*;
use serde_json::json;
use tempfile::tempdir;

#[test]
fn zero_default_modules_in_empty_dir() {
    let dir = tempdir().unwrap();
    let mut reg = ModuleRegistry::new();
    reg.set_search_paths(vec![dir.path().to_path_buf()]);
    reg.rescan();
    assert!(reg.modules().is_empty());
}

#[test]
fn rejects_non_luau_runtime_and_path_traversal() {
    let lua_m = json!({
        "id": "org.perry.old-lua",
        "slug": "old-lua",
        "name": "Old Lua",
        "category": "mouse",
        "runtime": "lua",
        "entry_script": "module.lua"
    });
    assert!(parse_module_manifest(&lua_m, "/tmp/old-lua").is_err());

    let esc = json!({
        "id": "org.perry.escape",
        "slug": "escape",
        "name": "Escape",
        "category": "mouse",
        "runtime": "luau",
        "entry_script": "../evil.luau"
    });
    assert!(parse_module_manifest(&esc, "/tmp/escape").is_err());

    let bad_id = json!({
        "id": "../bad",
        "slug": "bad",
        "name": "Bad",
        "category": "mouse",
        "runtime": "luau",
        "entry_script": "module.luau"
    });
    assert!(parse_module_manifest(&bad_id, "/tmp/bad").is_err());
}

#[test]
fn validates_manifest_card_size() {
    let ok = parse_module_manifest(
        &json!({
            "id": "org.perry.cs",
            "slug": "cs",
            "name": "Card Size Test",
            "category": "mouse",
            "entry_script": "module.luau",
            "card_size": "1x1"
        }),
        "/tmp/cs",
    )
    .unwrap();
    assert_eq!(ok.card_span(), Some((1, 1)));

    let wide = parse_module_manifest(
        &json!({
            "id": "org.perry.kb",
            "slug": "kb",
            "name": "KB",
            "category": "keyboard",
            "entry_script": "module.luau",
            "tile_size": "2x1"
        }),
        "/tmp/kb",
    )
    .unwrap();
    assert_eq!(wide.card_span(), Some((2, 1)));

    assert!(parse_module_manifest(
        &json!({
            "id": "org.perry.badcs",
            "slug": "badcs",
            "name": "Bad",
            "category": "mouse",
            "entry_script": "module.luau",
            "card_size": "3x9"
        }),
        "/tmp/badcs",
    )
    .is_err());
}

#[test]
fn offline_by_default_and_parses_hex_ids() {
    let j = json!({
        "id": "org.perry.test-mouse",
        "slug": "test-mouse",
        "name": "Test Mouse",
        "category": "mouse",
        "entry_script": "module.luau",
        "matches": [{"bus": "hid", "vid": "0x30fa", "pid": "0x1440", "usage_page": "0xff00"}],
        "permissions": ["hid"],
        "allowed_report_ids": ["0x07"]
    });
    let m = parse_module_manifest(&j, "/tmp/test-mouse").unwrap();
    assert!(!m.requires_internet);
    assert_eq!(m.runtime, "luau");
    assert_eq!(m.matches[0].vid, 0x30FA);
    assert_eq!(m.matches[0].pid, 0x1440);
    assert_eq!(m.matches[0].usage_page, Some(0xFF00));
    assert_eq!(m.allowed_report_ids, vec![0x07]);
}

#[test]
fn enforces_hid_packet_safety_broker_policy() {
    let m = parse_module_manifest(
        &json!({
            "id": "org.perry.safe",
            "slug": "safe",
            "name": "Safe",
            "category": "mouse",
            "entry_script": "module.luau",
            "permissions": ["hid"],
            "allowed_report_ids": ["0x07"]
        }),
        "/tmp/safe",
    )
    .unwrap();
    assert!(check_hid_packet_safety(&m, &[0x07, 0x13, 0x00], true).is_ok());
    assert!(check_hid_packet_safety(&m, &[0x08, 0x13, 0x00], true).is_err());
    assert!(check_hid_packet_safety(&m, &vec![0x07; 65], true).is_err());
    assert!(check_hid_packet_safety(&m, &[], true).is_err());
}

#[test]
fn storage_backup_restore_and_anchor_overrides_roundtrip() {
    let dir = tempdir().unwrap();
    let cfg = dir.path().join("cfg");
    let store = PerryStorage::new(Some(cfg.clone()));

    let mut prefs = AppPreferences::default();
    prefs.theme = "forest_dark".into();
    prefs.color_palette = "gruvbox".into();
    store.save_preferences(&prefs).unwrap();

    let mut md = store.load_module_data("org.perry.evofox-phantom-air", DeviceCategory::Mouse, &json!({"polling_rate": 500}));
    md.anchor_overrides.insert("left_click".into(), AnchorPoint { x: 0.28, y: 0.21 });
    store.save_module_data(&md).unwrap();

    let loaded = store.load_module_data("org.perry.evofox-phantom-air", DeviceCategory::Mouse, &json!({}));
    assert_eq!(loaded.anchor_overrides.get("left_click").unwrap().x, 0.28);

    let backup = dir.path().join("backup.json");
    store.export_backup_file(&backup).unwrap();

    let restored_store = PerryStorage::new(Some(dir.path().join("cfg2")));
    restored_store.restore_backup_file(&backup).unwrap();
    let rprefs = restored_store.load_preferences();
    assert_eq!(rprefs.theme, "forest_dark");
    assert_eq!(rprefs.color_palette, "gruvbox");
    let rmd = restored_store.load_module_data("org.perry.evofox-phantom-air", DeviceCategory::Mouse, &json!({}));
    assert_eq!(rmd.anchor_overrides.get("left_click").unwrap().y, 0.21);
}

#[test]
fn rejects_keyboard_remap_for_keyd_boundary() {
    let unopted = HostInputRule {
        module_id: "org.perry.kb".into(),
        vid: 0x1234,
        pid: 0x5678,
        source_input_kind: "keyboard_key".into(),
        source_code: 30,
        target_kind: "keyboard".into(),
        target_action: "KEY_B".into(),
        allow_keyboard_remap: false,
    };
    let opted = HostInputRule {
        allow_keyboard_remap: true,
        ..unopted.clone()
    };
    let zero_vid = HostInputRule {
        vid: 0,
        allow_keyboard_remap: true,
        ..unopted.clone()
    };
    let clean = sanitize_host_rules(&[unopted, opted, zero_vid], None);
    assert_eq!(clean.len(), 1);
    assert!(clean[0].allow_keyboard_remap);
}

#[test]
fn resolves_evdev_codes_and_chords() {
    assert_eq!(resolve_input_code("KEY_A"), Some(30));
    assert_eq!(resolve_input_code("BTN_LEFT"), Some(272));
    assert_eq!(resolve_input_code("ctrl"), Some(29));
    let chord = parse_keyboard_action("chord:LEFTCTRL+C").unwrap();
    assert!(!chord.is_sequence);
    assert_eq!(chord.codes, vec![29, 46]);
    let seq = parse_keyboard_action("seq:A,B").unwrap();
    assert!(seq.is_sequence);
    assert_eq!(seq.codes, vec![30, 48]);
}

#[test]
fn parses_multi_collection_vendor_usage_page_and_ignores_idle() {
    // Generic Desktop (0x01) Mouse (0x02) + Vendor (0xFF00) Usage (0x01)
    let desc = [0x05, 0x01, 0x09, 0x02, 0x06, 0x00, 0xFF, 0x09, 0x01];
    let (up, _u, ups, _us) = parse_descriptor_usage(&desc);
    assert_eq!(up, 0xFF00);
    assert!(ups.contains(&0x01) && ups.contains(&0xFF00));

    let dev = DiscoveredHidDevice {
        vid: 0x30FA,
        pid: 0x1440,
        usage_page: up,
        usage_pages: ups,
        ..Default::default()
    };
    assert!(dev.matches(&UsbMatchRule {
        bus: "hid".into(),
        vid: 0x30FA,
        pid: 0x1440,
        usage_page: Some(0xFF00),
        ..Default::default()
    }));

    assert!(!has_nonzero_input_payload(&[0x02, 0x00, 0x00, 0x00]));
    assert!(has_nonzero_input_payload(&[0x02, 0x01, 0x00, 0x00]));
}

#[test]
fn log_store_records_and_filters() {
    LogStore::global().clear();
    log_debug("test", "debug noise");
    log_info("test", "info line");
    log_warn("test", "warn line");
    let out = LogStore::global().format_filtered(Some(LogLevel::Warning), "warn");
    assert!(out.contains("warn line"));
    assert!(!out.contains("info line"));
    assert!(!out.contains("debug noise"));
}

#[test]
fn supports_all_seven_device_categories_and_standard_tabs() {
    assert_eq!(DeviceCategory::parse_lossy("speakers"), DeviceCategory::Speaker);
    assert_eq!(DeviceCategory::parse_lossy("microphone"), DeviceCategory::Mic);
    assert_eq!(DeviceCategory::parse_lossy("display"), DeviceCategory::Monitor);
    assert_eq!(DeviceCategory::parse_lossy("controller"), DeviceCategory::Gamepad);
    assert_eq!(DeviceCategory::parse_lossy("headphones"), DeviceCategory::Headset);

    // Identical canonical tabs across devices in the same category
    assert_eq!(
        DeviceCategory::Mouse.standard_tabs(),
        DeviceCategory::Keyboard.standard_tabs()
    );
    assert_eq!(
        DeviceCategory::Mouse.standard_tabs(),
        DeviceCategory::Gamepad.standard_tabs()
    );
    assert_eq!(
        DeviceCategory::Headset.standard_tabs(),
        &[DeviceTabId::Audio, DeviceTabId::Lighting, DeviceTabId::Device]
    );
    assert_eq!(
        DeviceCategory::Speaker.standard_tabs(),
        DeviceCategory::Headset.standard_tabs()
    );
    assert_eq!(
        DeviceCategory::Mic.standard_tabs(),
        DeviceCategory::Headset.standard_tabs()
    );
    assert_eq!(
        DeviceCategory::Monitor.standard_tabs(),
        &[DeviceTabId::Display, DeviceTabId::Lighting, DeviceTabId::Device]
    );
}

#[test]
fn hid_ioctl_size_rejects_oversized_and_zero_reports() {
    assert!(hidiocsfeature_checked(0).is_err());
    assert!(hidiocgfeature_checked(0).is_err());
    assert!(hidiocsfeature_checked(MAX_HID_IOCTL_SIZE).is_ok());
    assert!(hidiocgfeature_checked(MAX_HID_IOCTL_SIZE).is_ok());
    assert!(hidiocsfeature_checked(MAX_HID_IOCTL_SIZE + 1).is_err());
    assert!(hidiocgfeature_checked(MAX_HID_IOCTL_SIZE + 1).is_err());
}

#[test]
fn validate_catalog_url_blocks_non_https_and_private_hosts() {
    assert!(validate_catalog_url("https://raw.githubusercontent.com/brightestautumn/Perry-Modules/main/catalogue.json").is_ok());
    assert!(validate_catalog_url("http://example.com/catalogue.json").is_err());
    assert!(validate_catalog_url("file:///etc/passwd").is_err());
    assert!(validate_catalog_url("https://user:pass@example.com/catalogue.json").is_err());
    assert!(validate_catalog_url("https://localhost/catalogue.json").is_err());
    assert!(validate_catalog_url("https://127.0.0.1/catalogue.json").is_err());
    assert!(validate_catalog_url("https://169.254.169.254/latest/meta-data").is_err());
    assert!(validate_catalog_url("https://192.168.1.1/catalogue.json").is_err());
    assert!(validate_catalog_url("https://[::1]/catalogue.json").is_err());
}

#[test]
fn uninstall_module_fails_closed_for_path_outside_user_root() {
    let user_tmp = tempfile::tempdir().unwrap();
    let other_tmp = tempfile::tempdir().unwrap();
    let outside_mod = other_tmp.path().join("outside-mod");
    std::fs::create_dir_all(&outside_mod).unwrap();
    std::fs::write(
        outside_mod.join("manifest.json"),
        serde_json::json!({
            "schema_version": 1,
            "id": "org.test.outside",
            "slug": "outside-mod",
            "name": "Outside",
            "category": "mouse",
            "runtime": "luau",
            "entry_script": "module.luau",
            "sdk_abi": "1.0",
            "permissions": ["hid"]
        })
        .to_string(),
    )
    .unwrap();
    std::fs::write(outside_mod.join("module.luau"), "return {}").unwrap();

    let mut reg = ModuleRegistry::new();
    reg.set_search_paths(vec![user_tmp.path().to_path_buf(), other_tmp.path().to_path_buf()]);
    reg.rescan();
    let err = reg.uninstall_module("org.test.outside");
    assert!(err.is_err(), "uninstall must refuse system/outside modules");
    assert!(outside_mod.exists(), "outside module directory must remain untouched");
}
