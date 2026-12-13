# Perry Module Guide (Users & Module Developers)

**Perry** uses a strictly decoupled architecture:

- **Core repository (`Perry`)** — Owns the desktop shell (`Home`, `Extensions`, `Settings`), Material 3 Expressive design system, layered SVG canvas host (with a vacant center illustration slot by default when no device-specific illustration is provided), flexible Color Wheel lighting UI, profile/backup storage, macro studio, host input daemon, and the public C++20 SDK (`libperry_sdk`). **Zero peripheral modules ship installed by default.**
- **Modules repository (`Perry-Modules`)** — Lives completely separate from core with one self-contained folder per peripheral:

```text
Perry-Modules/
├── index.json                     # Optional catalog index used ONLY for online module search
├── evofox-phantom-air/            # <device-name>/all-the-stuff-needed
├── dualsense-controller/
├── wooting-60he/
└── steelseries-arctis-nova/
```

> **Offline-First Guarantee**
> - Using installed/downloaded modules, changing device settings, saving profiles/presets, recording macros, viewing startup logs, and backing up/restoring module configs all work **100% offline**.
> - **Internet is required only for** searching/browsing the remote `Perry-Modules` catalog, downloading new modules, and manually checking for updates.
> - Downloaded modules run offline unless a module explicitly declares `"requires_internet": true` in its `manifest.json` (for example, an optional cloud firmware lookup).

---

## Part 1: For Users — Adding, Installing & Managing Modules

### Where Installed Modules Live

Perry scans modules lazily by reading their `manifest.json` (shared libraries are **not** loaded into memory until a matching device is connected or launched in simulator mode):

1. **User modules (default install location):**
   `~/.local/share/perry/modules/<device-name>/`
2. **System-wide modules (distro packages, optional):**
   `/usr/lib/perry/modules/<device-name>/`

### Option A: Install Offline from a Local Folder or Package (No Internet Required)

If you cloned `Perry-Modules` locally or received a `<device-name>` module folder/archive:

1. Open **Perry** -> **Extensions** tab (or click **Add Modules** on **Home**).
2. Click **Install from Local Folder / Package**.
3. Select the module folder (`Perry-Modules/<device-name>/`) or `.perrymod` archive containing `manifest.json`.
4. Perry validates:
   - `manifest.json` schema and declared `sdk_abi` compatibility
   - Permissions (`hid`, `usb`, `ble`, `uinput`, `telemetry`, `requires_internet`)
   - Whether USB/HID permissions (`udev` rules) are present
5. The device immediately appears as a card on your **Home** page showing its **model illustration** (or default category fallback when configured), **device name**, and **live connection status**.

Manual CLI equivalent (offline):

```bash
cp -r /path/to/Perry-Modules/<device-name> ~/.local/share/perry/modules/
perry-modctl validate ~/.local/share/perry/modules/<device-name>
perry-modctl sync-udev   # installs/refreshes udev rules for installed modules
```

### Option B: Search & Download Online (Requires Internet)

1. Open **Extensions** -> **Browse / Search Catalog**.
2. Search by peripheral name, brand, or category (`mouse`, `keyboard`, `gamepad`, `headset`).
3. Click **Install**. Once downloaded into `~/.local/share/perry/modules/<device-name>/`, it works completely offline (unless marked **Requires Internet**).

### Managing USB/HID Permissions (`udev`), Updates & Backups

- **Permissions:** Never run Perry as root. Use `perry-modctl sync-udev` (or the prompt in **Extensions**) so Perry writes scoped `udev` rules derived from installed `manifest.json` USB VID/PID entries.
- **Updates:** Open **Settings -> Check for Updates** or inspect a module card in **Extensions**. Updates are only fetched when explicitly requested online.
- **Backup & Restore (Offline):** Open **Settings -> Backup & Restore** to export or restore all installed module configurations, device profiles, color presets, custom palettes, and macros in one portable archive.

---

## Part 2: For Contributors — Module Directory Structure (`Perry-Modules/<device-name>/`)

Every device module lives in its own directory under **`Perry-Modules/<device-name>/`** and is completely self-contained:

```text
Perry-Modules/<device-name>/
├── manifest.json              # Required: identity, USB/BT match rules, capabilities, permissions
├── CMakeLists.txt             # Builds lib<device>.so against Perry::SDK (not core app internals)
├── README.md                  # Hardware notes, supported PIDs, udev/quirk notes
├── assets/                    # Optional device-specific artwork (core leaves center vacant if omitted)
│   ├── device.svg             # Layered interactive SVG ("the physical device is the interface")
│   └── preview-thumb.svg      # Optional simplified card SVG (defaults to device.svg if omitted)
├── presets/
│   ├── factory-profiles.json  # Optional default device/hardware profile templates
│   └── color-presets.json     # Optional curated color/palette presets
├── src/
│   ├── module.cpp             # PERRY_DECLARE_MODULE entry point + factory
│   ├── backend.cpp            # IDeviceInstance + HID/USB/BLE protocol implementation
│   ├── spec.cpp               # Capabilities, controls, lighting zones/entries, performance schemas
│   └── custom_widgets.cpp     # Optional custom Tier-C Qt/M3 widgets (deadzone graph, actuation, etc.)
└── tests/
    ├── fixtures/              # USB/pcapng captures & expected byte sequences
    └── test_protocol.cpp      # Hardware-free CTest suite using SimulatedTransport / ReplayTransport
```

> **Rule of Thumb:** Nothing inside `Perry-Modules/<device-name>/` may include private Perry shell headers or depend on another peripheral module. Communicate exclusively through `perry-sdk`.

---

## Part 3: `manifest.json` Specification

Core reads `manifest.json` on startup without executing module code.

```json
{
  "schema_version": 1,
  "id": "org.perry.evofox-phantom-air",
  "slug": "evofox-phantom-air",
  "name": "EvoFox Phantom Air",
  "manufacturer": "Amkette / EvoFox",
  "category": "mouse",
  "version": "1.0.0",
  "sdk_abi": "1.0",
  "entry_library": "libmod_evofox_phantom_air.so",
  "illustration": "assets/device.svg",
  "requires_internet": false,

  "matches": [
    { "bus": "hid", "vid": "0x30fa", "pid": "0x1440", "usage_page": "0xff00" },
    { "bus": "hid", "vid": "0x30fa", "pid": "0x1e01", "usage_page": "0xff00" }
  ],

  "capabilities": {
    "controls": true,
    "lighting": true,
    "performance": true,
    "macros": true,
    "onboard_profiles": true,
    "battery": false,
    "firmware_update": false
  },

  "permissions": [
    "hid",
    "uinput"
  ]
}
```

### Key Fields Explained

| Field | Required | Meaning |
|---|---|---|
| `id` | Yes | Reverse-DNS unique identifier (used for module folders, config namespace, backups). |
| `category` | Yes | One of `mouse`, `keyboard`, `gamepad`, `headset`, `other`. Drives default categorization and fallback artwork lookup when `illustration` is omitted. |
| `sdk_abi` | Yes | Target `libperry_sdk` ABI (`"1.0"`). Core rejects mismatched binaries safely and logs the reason. |
| `entry_library` | Yes | Compiled plugin binary (`.so` / `.dll` / `.dylib`) or descriptor-only marker if pure metadata. |
| `illustration` | No | Optional layered SVG used on the **Home** card and as the centerpiece on **Controls** / **Lighting**. When omitted, Perry renders the category default illustration (or keeps the center slot cleanly vacant if none is configured). |
| `requires_internet` | No (`false`) | Must be `true` **only** if a feature inside the module genuinely requires network access (otherwise downloaded modules must work 100% offline). |
| `matches` | Yes | Bus/VID/PID/UsagePage/Interface filters. Core **only routes handles matching these rules** to this module. |
| `capabilities` | Yes | Coarse hints used before loading + runtime truth from `IDeviceInstance`; drives which of the 5 workspace tabs (**Controls, Lighting, Performance, Macros, Device**) appear. **Device** is always shown. |
| `permissions` | Yes | Declared privileges (`hid`, `usb`, `ble`, `uinput`, `telemetry`, `network`). Audited in Extensions UI. |

---

## Part 4: Layered SVG Contract ("The Physical Device is the Interface")

Never ship multiple static PNGs/SVGs for hovered, pressed, or selected button states. When providing a custom illustration, ship **one responsive, layered SVG** (`assets/device.svg`) where interactive components and lighting zones use clean, predictable SVG group/element IDs (if omitted, Perry uses its category default illustration or leaves the center model area cleanly vacant):

```xml
<svg viewBox="0 0 800 500" xmlns="http://www.w3.org/2000/svg">
  <!-- Non-interactive silhouette / shell layers -->
  <g id="layer-chassis">...</g>

  <!-- Independently selectable physical inputs (IDs match ControlInputSpec.id) -->
  <g id="control-left_click" data-label-anchor="180,140">...</g>
  <g id="control-right_click" data-label-anchor="340,140">...</g>
  <g id="control-dpi_cycle" data-label-anchor="260,210">...</g>
  <g id="control-side_back" data-label-anchor="120,270">...</g>

  <!-- Optional lighting zones (IDs match LightingZoneSpec.id) -->
  <g id="led-zone-primary">...</g>
  <g id="led-zone-wheel">...</g>
</svg>
```

### Core SVG Rules
1. Use a clean `viewBox` with responsive sizing — never hardcode pixel coordinates tied to a single window size.
2. Put each selectable physical input in its own `<g id="control-<input_id>">` (or path ID matching `ControlInputSpec.svg_element_id`) so Perry's `DeviceCanvasWidget` renders an exact shape silhouette glow, translucent highlight fill, and animated transition on hover/tap without separate bitmaps.
3. Optional `data-label-anchor="x,y"` guides or `ControlInputSpec::anchor_x`/`anchor_y` coordinates place elbow leader dots cleanly; core handles spacing/collision avoidance on compact viewports automatically.
4. For RGB zone/chamber lighting preview, name illuminated SVG groups `#led-zone-left` / `#led-zone-right` / `#led-zone-accent` / `#led-zone-primary` (or `#hex-left-*`, `#hex-right-*`, `#wheel-rim-*`, `#logo-*`), and for **per-key RGB keyboards**, assign `<g id="led-key-<key_code>">` layers so the Lighting canvas illuminates individual keys from a single SVG.
5. Optional shell finish toggles (`ControlsDescriptor::shell_finishes`) automatically tint `#chassis`, `#trim-left`, and `#trim-right` layers cleanly.

---

## Part 5: Capabilities, SDK Facets & Peripheral Rules

Perry builds UI dynamically from capabilities rather than hardcoding mouse tabs or screens. Modules implement `IDeviceInstance` plus only the **optional facets** their hardware actually supports:

| Facet | Controls Which Tab / Feature | Examples |
|---|---|---|
| `IConfigurableDevice` *(Required)* | Opaque JSON state (`default_state`, `validate_state`, `apply_state(Preview \| Commit)`), hardware identity | Every peripheral |
| `IControlMapperFacet` | **Controls** tab contextual binding panel (current action, native firmware remap vs `HostRule`) | Mice buttons, gamepad buttons/sticks/triggers/paddles, headset switches |
| `ILightingFacet` | **Lighting** tab driven by a **Color Wheel** + custom capability-defined color entries (from `<10` or `10` indexed stops up to `1M+` / `24-bit` RGB), variable palette slot counts, zone topology (`1`, multi-zone, or per-key), effects, vertical Level + Speed, and per-device presets | RGB mice, keyboards, gamepads, headsets |
| `IPerformanceFacet` | **Performance** tab via schema descriptors or custom M3 widgets | Mouse DPI/LOD/polling/calibration; Keyboard actuation/rapid-trigger/SOCD; Gamepad deadzones/curves/gyro; Headset EQ/sidetone |
| `IMacroFirmwareFacet` | Enables onboard macro upload in **Macros** tab (otherwise compatible inputs use host daemon `perry-inputd`) | Mice/gamepads with macro flash |
| `ITelemetryFacet` | Streams live frames (button press, stick X/Y, trigger %, gyro, battery %) on worker thread | Real-time stick calibrator, battery HUD |
| `IFirmwareFacet` | Maintenance & recovery actions inside **Device** tab | Factory/baseline reset, firmware flash, packet diagnostics |

### Crucial Peripheral-Specific Rules

1. **Keyboards — NO Key Remapping in Perry**
   - System-level keyboard remapping is handled externally by **`keyd`**.
   - **Keyboard modules MUST NOT implement key remapping, register key remap rules with `perry-inputd`, or modify OS-wide keymaps.**
   - A keyboard's **Controls** tab (if exposed) should only render the interactive layout, physical key inspection, or genuine hardware-only switches (e.g., Fn-lock/Win-lock firmware flags). A basic keyboard with no lighting or hardware tuning simply shows the **Device** tab (and **Lighting** if RGB exists).
2. **Flexible Lighting Entries & Color Wheel**
   - Do not assume a fixed number of colors, swatches, or palette slots in hardware protocols. Declare your exact color depth/range (from a few discrete hardware stops or `10` slots up to `1M+` / `16.7M` full RGB) and let Perry render the **Color Wheel** and custom palette/preset entries dynamically.
3. **Respect Material 3 Visual Restraint**
   - When building custom Tier-C widgets (e.g., gamepad circular stick deadzone visualizer, actuation curve editor), pull all colors strictly from `IUiHost::palette()` and wrap panels in core containers (`M3Sheet`, `M3SubSheet`).
   - Do **not** override global `.qss`, add custom navigation rails/bars, add nested card stacks, or display fake disabled sliders for unsupported hardware features.
4. **Host-Side vs Onboard Profiles**
   - Core persists host-side profiles cleanly inside its profile store (`storage`). If hardware lacks onboard profile memory, advertise `"onboard_profiles": false` — Perry automatically labels profiles as host-side and omits firmware slot transfer controls.
5. **No OS-Specific Hardware Code in Modules**
   - Always use SDK transports (`IHidTransport`, `IUsbTransport`, `IBleTransport`) injected by core rather than raw `/dev/hidraw*`, `<linux/uinput.h>`, or `udev` calls inside module source.

---

## Part 6: Building, Testing & Simulating a Module

Scaffold, validate, and test a new module **without plugging in hardware** using `perry-modctl` and `SimulatedTransport`:

```bash
# 1. Scaffold a new module inside your Perry-Modules clone
cd /path/to/Perry-Modules
perry-modctl init my-new-gamepad --category gamepad --vid 0x054c --pid 0x0ce6

# 2. Build out-of-tree against installed Perry SDK
cmake -S my-new-gamepad -B my-new-gamepad/build -G Ninja
cmake --build my-new-gamepad/build
ctest --test-dir my-new-gamepad/build --output-on-failure

# 3. Validate manifest, SVG zone IDs, and SDK ABI compatibility
perry-modctl validate my-new-gamepad

# 4. Launch Perry shell locally with SimulatedTransport (live UI preview)
perry-modctl simulate my-new-gamepad
```

### Contribution Checklist for `Perry-Modules` PRs

- [ ] Placed cleanly under `Perry-Modules/<device-name>/` with zero edits required in core `Perry`.
- [ ] `manifest.json` accurately sets `category`, `matches`, `capabilities`, `permissions`, and `requires_internet` (`false` unless genuinely network-dependent).
- [ ] If custom `assets/device.svg` is provided, interactive layers use `<g id="control-...">` / `<g id="led-zone-...">` with clear hover/selected contrast in light/dark M3 palettes.
- [ ] Lighting exposes flexible color wheel/range metadata rather than hardcoding fixed global swatch counts.
- [ ] Keyboard modules contain **no key-remapping system** (`keyd` boundary respected).
- [ ] Zero unsupported tabs or dummy disabled controls exposed.
- [ ] Protocol packet tests pass offline against `SimulatedTransport` / captured report fixtures (`ctest`).
- [ ] Settings persist cleanly via core JSON state and round-trip through **Backup & Restore**.
