# Perry (Perryferal) — Complete Architecture & Implementation Task File

## 1. Core Architectural Decisions

- **Product Identity & Philosophy**: **Perry** (`Perryferal`) is a lightweight, offline-first, capability-driven Linux peripheral manager built around **"The physical device is the interface."**
- **Two Completely Decoupled Repositories**:
  - **Core App (`Peripheral Manager` -> `Perry`)**: Owns the Material 3 Expressive Qt UI shell (`perry_ui`), C++20 SDK (`perry_sdk`), module loader/validator (`perry-modctl`), host macro/non-keyboard daemon (`perry-inputd`), global profiles, macros, appearance themes, startup logs, and offline backup/restore. **Ships with ZERO built-in device modules by default.**
  - **Modules Repo (`Modules/Perry-Modules/<device-name>/`)**: Completely separate repository structure where each peripheral lives in `Perry-Modules/<device-name>/` (`manifest.json`, `CMakeLists.txt`, optional `assets/device.svg`, `src/`, `tests/`). Modules never require editing core `Perry`.
- **100% Offline-First Guarantee**:
  - Downloading/using installed modules works completely offline unless a module explicitly declares `"requires_internet": true`.
  - **Internet is only used when explicitly triggered by the user** for:
    1. Searching the remote `Perry-Modules` catalog (`Extensions -> Search Online`).
    2. Checking for updates (`Settings -> Check for Updates`).
- **Multi-Peripheral First-Class Support (Zero Mouse Lock-In)**:
  - Core accepts **`mouse`**, **`keyboard`**, **`gamepad`**, **`headset`**, and **`other`**.
  - `DeviceCategory` + typed SDK facets (`IControlMapperFacet`, `ILightingFacet`, `IPerformanceFacet`, `IMacroFirmwareFacet`, `ITelemetryFacet`, `IFirmwareFacet`) dynamically drive all workspace tabs and panels. Unsupported tabs and controls are hidden automatically (`Device` is always present).
- **Explicit Keyboard `keyd` Boundary**:
  - **No keyboard key remapping inside Perry.** System-level keyboard remapping belongs exclusively to `keyd`.
  - Enforced across SDK (`sanitize_host_rules`), UI (`ControlsTab` read-only physical inspection + banner), and `perry-inputd` (`open_non_keyboard_evdevs`).

---

## 2. Visual Design & Navigation Rules

- **Default Shell Navigation Bar (Strictly 3 Tabs)**:
  1. **Home**: Active/downloaded module cards (showing device name, category, connection status, and device model illustration SVG or vacant slot), `"Add Modules"`, `"App Settings"`, `"Rescan"`, and clean empty onboarding when 0 modules are installed.
  2. **Extensions**: Offline local folder import (`Perry-Modules/<device-name>`), installed module enable/disable/simulate/remove lifecycle, scoped `udev` rules generator (`Sync udev Rules`), and optional online catalog search.
  3. **Settings**: Appearance settings (6 Material 3 palettes, layout density, animations toggle, catalog URL), live Runtime Logs since startup (level filter, search, Copy, Export `.log`), Offline Backup & Restore of module settings/profiles/presets/macros/prefs, GitHub links (`Perry` & `Perry-Modules`), and manual Check for Updates.
- **Active Device Workspace Navigation (Capability-Driven, Up to 5 Tabs)**:
  1. **Controls** (`IControlMapperFacet`) — Large layered SVG centerpiece with true SVG-shape tapped & hover highlights, multi-zone LED chamber glow, collision-free elbow leader lines & M3 callout pills, optional device finish switcher & quick presets, and contextual inspector.
  2. **Lighting** (`ILightingFacet`) — Preserves current Color Wheel + side-by-side vertical Level & Speed sliders + `R Y G C B P M` swatches + M3 `CustomPaletteWidget` + Square `EffectPreviewCard`s (with DPI highlight) + per-device Saved Color Presets + live SVG lighting preview. *(No redundant horizontal brightness slider.)*
  3. **Performance** (`IPerformanceFacet`) — Preserves current DPI Stages + Polling & Timing tuners for mice, Actuation/Rapid Trigger/SOCD visuals for keyboards, Stick Deadzone & Response Curves for gamepads, Graphic EQ for headsets.
  4. **Macros** (`caps.macros`, `IMacroFirmwareFacet` + `perry-inputd`) — Peripheral-agnostic macro recorder/editor, delay/reorder controls, JSON import/export, Host vs Onboard backend selection.
  5. **Device** *(Always shown)* — Hardware Info, Connectivity & Diagnostics, Onboard Features, Pull from Device, Dry-Run Packet Plan, and Recovery/Reset actions.
- **Persistent Workspace Top Bar & Floating Apply**:
  - Top bar holds `[← Home] [Tab Title]` + `[Device Selector] [Connection Pill] [Profile Selector] [Profiles Menu]` on a single crisp row (wrapping cleanly only on narrow windows).
  - Floating bottom-right Material 3 **`✓ Apply`** pill (lit in accent when pending edits exist) commits changes cleanly.

---

## 3. Phased Task Checklist

### Phase 1: Foundation & Shell (Implemented & Audited)
- [x] Floating pill M3 navigation rail switching cleanly between default 3-tab shell (`Home`, `Extensions`, `Settings`) and 5-tab capability-driven workspace (`Controls`, `Lighting`, `Performance`, `Macros`, `Device`).
- [x] Persistent workspace top bar with device switcher, connection status + battery badge, global profile selector, profile CRUD/import/export menu, and floating `Apply` pill.
- [x] Zero default modules in `Perry` core; strictly separated `Modules/Perry-Modules/<device-name>/`.
- [x] Offline settings storage (`~/.config/perry/` & `~/.local/share/perry/`), startup log store, and atomic Backup/Restore JSON bundle.

### Phase 2: Interactive Device Canvas & Material 3 Expressive UI
- [x] Single layered SVG contract (`assets/device.svg`) with independent `<g id="control-...">` / element highlights, zero duplicated bitmaps, and vacant fallback slot.
- [x] **Fix**: True SVG element silhouette & glow stroke highlights on hover/tap (instead of coarse axis-aligned boxes) + smooth animated transitions.
- [x] **Fix**: Diffused LED zone / honeycomb / wheel / logo illumination inside `DeviceCanvasWidget` for Controls & Lighting, plus optional module finish variants (e.g., White/Red/Black) and quick `Profile Presets`.
- [x] **Fix**: Collision-free elbow leader lines & M3 rounded callout cards with left/right alignment and zero crossed lines on EvoFox Phantom Air + compact-width anti-collision layout.

### Phase 3: Hardware Discovery, Lighting & Performance
- [x] **Fix Critical HID Bug**: Scan ALL HID Top-Level Collections in `/sys/class/hidraw/hidraw*/device/report_descriptor` (`usage_pages`) instead of stopping at the first collection so multi-collection mice like `30FA:1440` (`0x1, 0x7, 0xc, 0xff00`) connect reliably to real `/dev/hidraw*` hardware.
- [x] Preserve EvoFox active-low `(R, G, B)` 4-bit hardware lighting encoding, Color Wheel, vertical `Level` + `Speed`, `R Y G C B P M` swatches, M3 `CustomPaletteWidget`, square `EffectPreviewCard`s (`dpi-cap`), per-device presets, and DPI/Polling tuners.
- [x] Replace unstyled native color picker dialog on DPI stage swatches with M3 Color Wheel picker modal.

### Phase 4: Macros, Input Daemon & Extension Lifecycle
- [x] `perry-inputd` non-keyboard evdev grabber + `uinput` virtual emitter enforcing the `keyd` exclusion boundary.
- [x] **Fix**: `ModuleRegistry::install_from_local_dir` installs compiled `.so` + assets cleanly into `~/.local/share/perry/modules/<slug>/` without bloat or stale path breakage, and `main.cpp` avoids duplicate startup module scans.
- [x] **Fix**: `Settings -> Check for Updates` compares local app/module versions against fetched catalog JSON; `restore_backup` refreshes Home/Extensions module list; `animations` toggle respects user preference.

### Phase 5: Documentation & End-to-End Verification
- [x] Write this task specification (`Peripheral Manager/TASK.md`) and user/developer guide (`docs/MODULES.md`, `Modules/Perry-Modules/README.md`).
- [ ] Pass all CTest suites (`phantom_tests`, `perry_tests`, `evofox_module_tests`).
- [ ] Verify live `30FA:1440` hardware detection (non-Simulated), offline simulator mode, narrow responsive layout, and visual snapshots across all 8 UI views.
