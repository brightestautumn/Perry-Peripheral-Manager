# Architecture & Security Model

Perry is a 6-crate Rust 2024 workspace separating platform logic, sandboxed module execution, virtual input injection, CLI tooling, and the `egui` UI. Zero vendor-specific device drivers live in core.

---

## 1. Repository Layout

```text
Perry-Peripheral-Manager/
├── Cargo.toml                   # Workspace root (edition 2024, opt-level="s", fat LTO, strip="symbols")
├── crates/
│   ├── perry-sdk/               # Pure Rust platform SDK (zero UI dependency)
│   │   ├── src/types.rs         # Manifests, DeviceCategory/DeviceTabId, ModuleStatus, prefs, macros
│   │   ├── src/facets.rs        # Capability descriptors & DeviceInstance trait
│   │   ├── src/transport.rs     # Direct libudev hotplug, hidraw, SimulatedHidTransport
│   │   ├── src/module_loader.rs # Lazy manifest discovery & sandboxed device open
│   │   ├── src/module_host.rs   # BrokeredLuauDevice JSON-RPC worker & HID safety checks
│   │   ├── src/storage.rs       # XDG config, profiles, anchor overrides, backup/restore
│   │   ├── src/input_rules.rs   # Host-side rule storage & keyd boundary enforcement
│   │   ├── src/input_codes.rs   # Linux evdev KEY_*/BTN_* lookup & chord parser
│   │   └── src/log.rs           # Thread-safe structured LogStore
│   ├── perry-module-host/       # Sandboxed Luau worker binary (mlua 0.12, vendored Luau)
│   ├── perry-inputd/            # evdev/uinput daemon for host-side macros & remaps
│   ├── perry-modctl/            # Offline CLI module manager
│   ├── perry-ui/                # Material 3 Expressive egui widgets, icons, kb_nav, artwork canvas
│   └── perry-app/               # Desktop shell (perry), async module_worker, tab views
├── data/                        # Desktop entry, AppStream metadata, icons, udev & systemd units
├── docs/                        # All documentation (only README.md sits at repo root)
└── scripts/                     # install.sh & run-source.sh helpers
```

External device modules live in the sibling repository:

```text
Perry-Modules/
├── catalogue.json               # Module index (rebuilt by CI only on merge to main)
├── init_module.py               # Local manifest validator & module.luau scaffolder
├── docs/CONTRIBUTING.md         # Module contributor & anti-bloat rules
├── .github/
│   ├── scripts/build_catalogue.py
│   └── workflows/catalogue.yml
└── <device-slug>/
    ├── manifest.json            # VID/PID rules, runtime="luau", status, permissions
    ├── module.luau              # Sandboxed Luau driver
    └── assets/device.png        # Optional device illustration (.svg, .png, .jpg, or .webp)
```

---

## 2. Runtime Data Flow

```mermaid
flowchart LR
  UI["perry-app / perry-ui (egui 0.38)"] --> Worker["Async module_worker thread"]
  Worker --> SDK["perry-sdk (BrokeredLuauDevice)"]
  SDK -- "JSON-RPC over stdin/stdout" --> Host["perry-module-host (Luau sandbox)"]
  Host -- "brokered HID RPC" --> SDK
  SDK --> HID["/dev/hidraw* or SimulatedHidTransport"]
  SDK --> Udev["libudev hotplug monitor"]
  SDK --> InputRules["Host input rules"]
  InputRules --> Inputd["perry-inputd (evdev / uinput)"]
```

- **Non-blocking UI:** Module RPC calls run off the UI thread (`crates/perry-app/src/module_worker.rs`), so lighting previews, DPI drags, and reconnects never stall frame rendering.
- **Zero built-in drivers:** Attached devices match solely against installed `manifest.json` rules discovered in `$XDG_DATA_HOME/perry/modules` and `/usr/lib/perry/modules`.
- **Offline-first networking:** No background telemetry or auto-updates. Network requests only run on explicit user actions: fetching `catalogue.json` in **Modules** or checking `https://api.github.com/repos/brightestautumn/Perry-Peripheral-Manager/releases/latest` in **Settings → Updates**. User-configured catalog URLs pass `validate_catalog_url()` (HTTPS only; rejects credentials, `localhost`, `.local`, loopback, private, link-local, unspecified, broadcast, and multicast IPs).

---

## 3. Storage Layout

| Path | Contents |
|---|---|
| `$XDG_CONFIG_HOME/perry/preferences.json` | Theme mode, palette, density, animations, catalog URL, last opened module |
| `$XDG_CONFIG_HOME/perry/modules/<id>.json` | Per-module saved profiles, active profile ID, color presets, custom palettes, `anchor_overrides` |
| `$XDG_DATA_HOME/perry/modules/<slug>/` | User-installed module packages |
| `/usr/lib/perry/modules/<slug>/` | System-wide module packages |
| `$XDG_DATA_HOME/applications/io.github.perry.Manager.desktop` | Desktop launcher installed by `install.sh` or `--install-desktop` |
| `$XDG_DATA_HOME/icons/hicolor/{16..512}x{16..512}/apps/io.github.perry.Manager.png` | Hicolor app icons |
| `$XDG_DATA_HOME/metainfo/io.github.perry.Manager.metainfo.xml` | AppStream metadata |

Legacy configs referencing the old `Perry-Linux/Perry-Modules/.../index.json` URL automatically migrate to `brightestautumn/Perry-Modules/main/catalogue.json`.

---

## 4. Module Sandbox & Hardware Safety

Every device module executes inside a dedicated `perry-module-host` subprocess (Luau only; native or standard Lua runtimes are rejected during manifest validation).

### Linux Process Isolation

- Closes inherited file descriptors `>= 3` at startup.
- Applies `prctl`: `PR_SET_PDEATHSIG(SIGTERM)`, `PR_SET_NO_NEW_PRIVS(1)`, `PR_SET_DUMPABLE(0)`.
- Applies `setrlimit`: `RLIMIT_FSIZE=0`, `RLIMIT_CORE=0`, `RLIMIT_NOFILE=32`.

### Luau VM Limits

- `MAX_MEMORY_BYTES`: `16 MiB` heap limit per VM.
- `MAX_SCRIPT_BYTES`: `512 KiB` max `module.luau` source size.
- `INTERRUPT_BUDGET`: `2_000_000` watchdog ticks per RPC call (aborts infinite loops).
- `MAX_SLEEP_MS_PER_CALL`: `5000 ms` cumulative sleep per RPC call (each `perry.sleep_ms` clamped to `0..=250 ms`, independent of instruction budget).
- `MAX_JSON_DEPTH`: `32` nesting levels; max `4096` entries per array or table.
- Enforces `ChunkMode::Text` (no precompiled bytecode).
- Strips `io`, `os`, `package`, `debug`, `require`, `dofile`, `loadfile`, `load`, `loadstring`, and `arg`; redirects `print()` to structured JSON-RPC log lines; enables `lua.sandbox(true)`.

### HID Broker Policy

Core exclusively holds `/dev/hidraw*`. Every module HID call goes through `handle_broker_rpc` and `check_hid_packet_safety`:

- Requires `"hid"` permission for feature/output reports (`"hid"` or `"telemetry"` for `read_input` / `poll_activity`).
- Rejects empty packets and packets `> 1024` bytes.
- Enforces `manifest.allowed_report_ids` allowlist when non-empty.
- Rejects write payloads `> 64` bytes unless `"firmware_update"` permission is declared.
- Caps broker calls at `1536` HID operations per RPC call.

### Crash Isolation

If a worker exits, times out, or returns an unhandled error, `perry-app` stays alive and opens a **Module Crashed** modal containing the crash reason, an expandable crash-only mini-log, **Restart Module**, and **Copy Logs**. Device workspaces also include an icon-only **Restart** button in the top-right header.

---

## 5. `keyd` Boundary & Memory Profile

- **`keyd` boundary:** `perry-inputd` skips `BUS_I8042` and `BUS_VIRTUAL` devices so internal laptop keyboards remain controlled by `keyd`. External keyboard remapping requires explicit opt-in via `keyboard_remap: true` in both `manifest.json` and `describe().capabilities`.
- **Lean release footprint:** Workspace release builds use `opt-level = "s"`, `lto = "fat"`, `codegen-units = 1`, and `strip = "symbols"`. Icons are rasterized lazily via `resvg`, and device artwork is capped to `640px` on load to keep GPU and heap usage low.
