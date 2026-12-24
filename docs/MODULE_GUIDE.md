# Module Developer Guide

Perry modules are self-contained **Luau** packages executed inside `perry-module-host` with brokered HID access. No native compilation or shared libraries are required, and **modules cannot make network requests or access the filesystem**.

See also:
- [API_REFERENCE.md](API_REFERENCE.md) for every `manifest.json` field, `perry.*` function, `M.*` hook, state schema, and wire message.
- [`perry.d.luau`](https://github.com/brightestautumn/Perry-Modules/blob/main/perry.d.luau) for Luau LSP autocomplete and types.
- [UI_GUIDE.md](UI_GUIDE.md) for how Perry renders UI and how modules declare controls, lighting, and performance panels.
- [SUPPORTED_DEVICES.md](SUPPORTED_DEVICES.md) for which categories and features are currently stable vs experimental.

---

## 1. Module Directory Structure

Every module lives in its own kebab-case directory in [Perry-Modules](https://github.com/brightestautumn/Perry-Modules):

```text
<device-slug>/
├── manifest.json       # Metadata, VID/PID match rules, capabilities, permissions, mandatory status
├── module.luau         # Sandboxed Luau driver (must return table M)
└── assets/
    └── device.png      # Optional illustration (.svg, .png, .jpg, or .webp; keep lightweight)
```

Do **not** include `CMakeLists.txt`, build scripts, compiled binaries, `.so` files, raw USB captures, or extra `.md` files inside a module folder.

---

## 2. Identify Your Hardware

Collect the USB/HID identifiers for the device's vendor configuration interface:

```bash
lsusb
grep -H . /sys/class/hidraw/*/device/uevent
```

For vendor-defined lighting/DPI interfaces, specify `usage_page` (e.g. `"0xff00"`), `usage`, or `interface` so Perry binds to the configuration node instead of the standard mouse/keyboard endpoint.

---

## 3. Create `manifest.json`

Create `<device-slug>/manifest.json`:

```json
{
  "schema_version": 1,
  "id": "org.perry.my-mouse",
  "slug": "my-mouse",
  "name": "My Gaming Mouse",
  "manufacturer": "Vendor",
  "description": "DPI stages, RGB lighting, and button mapping (Sandboxed Luau).",
  "category": "mouse",
  "version": "0.1.0",
  "sdk_abi": "1.0",
  "runtime": "luau",
  "entry_script": "module.luau",
  "illustration": "assets/device.png",
  "card_size": "1x1",
  "status": "untested",
  "requires_internet": false,
  "homepage": "https://github.com/brightestautumn/Perry-Modules/tree/main/my-mouse",
  "matches": [
    {
      "bus": "hid",
      "vid": "0x1234",
      "pid": "0x5678",
      "usage_page": "0xff00"
    }
  ],
  "capabilities": {
    "controls": true,
    "lighting": true,
    "performance": true,
    "macros": true,
    "onboard_profiles": false,
    "battery": false,
    "firmware_update": false,
    "telemetry": true,
    "keyboard_remap": false
  },
  "permissions": ["hid", "uinput", "telemetry"],
  "allowed_report_ids": ["0x07"]
}
```

Required rules:
- **`runtime`:** Strictly `"luau"`. Native or standard Lua modules are rejected.
- **`status`:** **Mandatory** verification tier shown on **Modules** and **Browse** cards:
  - `"tested"` — green **Tested** badge (verified on physical hardware).
  - `"untested"` — yellow **Untested** badge (drafted from captures/specs; awaiting hardware verification).
  - `"unverified"` — red **Placeholder** badge (stub or uncertain protocol).
- **`requires_internet`:** Must be `false` — modules run inside a networkless sandbox.
- **`allowed_report_ids`:** Always restrict report IDs to the minimum set your device actually uses.
- **`card_size`:** Optional Home grid span (`"1x1"`, `"1x2"`, `"2x1"`, or `"2x2"`).

---

## 4. Scaffold `module.luau`

From the `Perry-Modules` repository root:

```bash
./init_module.py my-mouse --check
```

`init_module.py` validates `manifest.json`, creates `assets/`, generates a category-matched `module.luau` scaffold (never overwriting without `--force`), and runs `perry-module-host --check` if available. It **never** modifies `catalogue.json` locally.

For a standalone directory outside `Perry-Modules`:

```bash
perry-modctl init ./my-mouse --category mouse --vid 0x1234 --pid 0x5678
```

---

## 5. Minimal `module.luau` Structure

```lua
--!nonstrict
local M = {}
local VERIFIED_HW = false -- flip to true only after verifying packets on real hardware

local function default_state()
  return {
    polling_rate = 1000,
    double_click_ms = 200,
    active_dpi_stage = 0,
    dpi_stages = {
      { value = 800,  enabled = true, color = "#FF0000" },
      { value = 1600, enabled = true, color = "#FFFF00" },
      { value = 3200, enabled = true, color = "#00FF00" },
    },
    lighting = {
      mode = "single_static",
      color = "#00BFA5",
      brightness = 80,
      speed = 3,
      user_colors = { "#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF" },
      mode_palettes = {},
      mode_colors = {},
    },
  }
end

function M.init(_ctx) end

function M.describe(_ctx)
  return {
    device_id = "org.perry.my-mouse",
    display_name = "My Gaming Mouse",
    manufacturer = "Vendor",
    model_number = "Model X",
    transport_name = "USB HID",
    category = "mouse",
    default_state = default_state(),
    controls = {
      remap_allowed = true,
      inputs = {
        { id = "left", label = "Left Click", anchor_x = 0.36, anchor_y = 0.24, kind = "button", programmable = true, supports_macros = true },
        { id = "right", label = "Right Click", anchor_x = 0.64, anchor_y = 0.24, kind = "button", programmable = true, supports_macros = true },
      },
      available_actions = {
        { id = "mouse_left", category = "Mouse", label = "Left Click", kind = "mouse", action = "left" },
        { id = "mouse_right", category = "Mouse", label = "Right Click", kind = "mouse", action = "right" },
      },
    },
    lighting = {
      color_range = { kind = "rgb8bit", bit_depth = 8, max_distinct_colors = 16777216, supports_wheel = true, range_label = "24-bit RGB" },
      min_brightness = 0, max_brightness = 100, min_speed = 0, max_speed = 5,
      supports_palette = true, default_palette_slots = 6, max_palette_slots = 6,
      zones = { { id = "primary", name = "Primary" } },
      effects = {
        { id = "single_static", name = "Static", preview_pattern = "static", uses_color = true, uses_palette = false, uses_speed = false, uses_brightness = true },
        { id = "off", name = "Off", preview_pattern = "off", uses_color = false, uses_palette = false, uses_speed = false, uses_brightness = false },
      },
    },
    performance_sections = {
      {
        id = "sensor",
        title = "Sensor",
        items = {
          { key = "dpi_stages", label = "DPI Stages", unit = "DPI", type = "dpi_stages", min_val = 200, max_val = 16000, step = 100 },
          { key = "polling_rate", label = "USB Polling Rate", unit = "Hz", type = "segmented", choices = { { "125", "125 Hz" }, { "500", "500 Hz" }, { "1000", "1000 Hz" } } },
        },
      },
    },
  }
end

function M.validate_state(_ctx, state)
  if type(state) ~= "table" then return default_state() end
  return state
end

function M.apply_live_lighting(ctx, state)
  if ctx and ctx.device and ctx.device.simulated then return end
  if not VERIFIED_HW then error("Hardware writes gated until verified") end
  local rgb = perry.parse_hex(state.lighting.color or "#00BFA5")
  perry.send_feature({ 0x07, 0x01, rgb.r, rgb.g, rgb.b })
end

function M.apply_state(ctx, state, mode)
  if ctx and ctx.device and ctx.device.simulated then
    return "Simulated " .. tostring(mode) .. " complete"
  end
  if not VERIFIED_HW then error("Hardware writes gated until verified") end
  return "Applied"
end

return M
```

Safety rules:
- Always guard writes with `if ctx and ctx.device and ctx.device.simulated then return ... end` so simulator mode works offline.
- Keep `VERIFIED_HW = false` for `"untested"` / `"unverified"` modules.
- Wrap empty lists with `perry.array(tbl)` so they serialize as JSON `[]` instead of `{}`.

---

## 6. USB/HID Reverse-Engineering & Debugging Primer

If your device lacks public Linux protocol docs:

1. **Capture baseline packets on Linux:**
   ```bash
   sudo modprobe usbmon
   sudo wireshark   # capture on usbmon<bus>, filter: usb.device_address == <addr>
   ```
   (Run the vendor app in a VM with USB passthrough, change **one setting at a time** — e.g. brightness 0 → max, static red → green → blue, DPI 800 → 1600 — and save the diff.)
2. **Decode fields carefully:**
   - First byte is usually the **report ID** (`0x07`, `0x08`, etc.) — put it in `allowed_report_ids`.
   - Check byte order for multi-byte values (little-endian is common) and verify whether RGB channels are `RGB` vs `GRB` or inverted/active-low (`255 - v` or `15 - nibble`).
   - Look for trailing checksums (sum mod 256, `0xFF - sum`, or CRC) or fixed packet lengths (often 8, 16, 32, or 64 bytes).
3. **Avoid bricking onboard flash:**
   - Test volatile/preview commands before EEPROM commit commands.
   - Start with `local VERIFIED_HW = false` and write packets using `perry.hex_packet(pkt)` + `perry.log("info", ...)` while inspecting `get_feature` readback.
   - Never send firmware-update / bootloader opcodes unless explicitly implementing and reviewing `"firmware_update"`.

---

## 7. Calibrate Control Anchors

```bash
perry-modctl pick-anchors ./my-mouse
```

Click each physical input on the illustration. Perry stores overrides persistently in `$XDG_CONFIG_HOME/perry/modules/<id>.json` (`anchor_overrides`). Copy the normalized `0.0..1.0` `(anchor_x, anchor_y)` coordinates back into `controls.inputs` in `module.luau`.

---

## 8. Experimental Device Support

Currently only `mouse` has a hardware-verified module (**EvoFox Phantom Air**). These categories and features are **experimental** right now:
- `keyboard`, `gamepad`, `headset`, `speaker`, `mic`, `monitor`, `other` categories (tab layouts exist, awaiting verified hardware modules).
- `PerfControlType` widgets beyond `dpi_stages`, `toggle`, `segmented`, and `slider` (`int_spin`, `gamepad_deadzone`, `response_curve`, `actuation_range`, `graphic_eq` currently render as slider fallbacks).
- `capabilities.keyboard_remap` (opt-in only; `keyd` retains ownership of internal keyboards).
- `capabilities.firmware_update`, `onboard_macros`, `lighting.supports_per_key`, and `capabilities.battery` display.

See [SUPPORTED_DEVICES.md](SUPPORTED_DEVICES.md) for the live matrix.

---

## 9. Validate, Simulate & Install

```bash
perry-module-host --check ./my-mouse/module.luau
perry-modctl validate ./my-mouse
perry-modctl simulate ./my-mouse
perry-modctl install ./my-mouse
perry-modctl sync-udev --apply
```

---

## 10. Submit to `Perry-Modules`

1. Fork `brightestautumn/Perry-Modules` and follow [Perry-Modules/docs/CONTRIBUTING.md](https://github.com/brightestautumn/Perry-Modules/blob/main/docs/CONTRIBUTING.md).
2. Add your `<device-slug>/` folder — do **not** edit `catalogue.json` locally.
3. Open a pull request against `main`. CI runs `build_catalogue.py --validate-only` on PRs and regenerates `catalogue.json` automatically only after merge to `main`.
