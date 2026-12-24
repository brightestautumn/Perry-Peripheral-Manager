# Perry Module API Reference (SDK ABI `1.0`)

Every constant, field, function, timeout, and safety rule below matches `crates/perry-sdk/` and `crates/perry-module-host/` verbatim.

---

## 1. Runtime & Sandbox Limits

Binary: `perry-module-host [--check] <module.luau>`  
Engine: Vendored **Luau** via `mlua 0.12` (`ChunkMode::Text`, `lua.sandbox(true)`).

| Constant / Mechanism | Value | Notes |
|---|---|---|
| `MAX_MEMORY_BYTES` | `16 * 1024 * 1024` (16 MiB) | Heap cap per Luau VM |
| `MAX_SCRIPT_BYTES` | `512 * 1024` (512 KiB) | Max `module.luau` source size |
| `INTERRUPT_BUDGET` | `2_000_000` | Watchdog interrupt ticks per RPC call (reset each call) |
| `MAX_SLEEP_MS_PER_CALL` | `5000` ms | Cumulative `perry.sleep_ms` budget per RPC call (independent of instruction budget) |
| `sleep_ms` per-call clamp | `0..=250` ms | Larger values are clamped down |
| `MAX_JSON_DEPTH` | `32` | Max nested depth for serialized responses |
| Max array / table size | `4096` | Max entries per array or object in module responses |
| `MAX_HID_OPS_PER_RPC` | `1536` | Max brokered HID operations per RPC call |
| `FAST_RPC_TIMEOUT` | `700` ms | Telemetry, live lighting, previews, bindings, perf sections, dry-run |
| `DEFAULT_RPC_TIMEOUT` | `4000` ms | `init`, `describe`, `validate_state`, `write_binding` |
| `LONG_RPC_TIMEOUT` | `15000` ms | `apply_state`, `upload_macros`, `run_diagnostics`, `pull_from_device`, `run_maintenance_action` |

### Removed Globals, Allowed Stdlibs & Redirected `print`

Set to `nil` before `lua.sandbox(true)`:

```text
io  os  package  debug  require  dofile  loadfile  load  loadstring  arg
```

Standard Luau safe libraries remain available under `lua.sandbox(true)`:

```text
bit32  buffer  coroutine  math  string  table  utf8  vector
```

Core safe globals also remain available (`assert`, `error`, `ipairs`, `next`, `pairs`, `pcall`, `select`, `tonumber`, `tostring`, `type`, `typeof`, `xpcall`, `table.pack`/`unpack`).

`print(...)` writes structured JSON-RPC log lines (or `[print] ...` on stderr in `--check` mode) so `stdout` carries strictly JSON-RPC.

For editor autocomplete and static typing, see [`perry.d.luau`](https://github.com/brightestautumn/Perry-Modules/blob/main/perry.d.luau) in `Perry-Modules`.

### Linux Process Hardening

- Closes all inherited file descriptors `>= 3`.
- Calls `prctl`: `PR_SET_PDEATHSIG(SIGTERM)`, `PR_SET_NO_NEW_PRIVS(1)`, `PR_SET_DUMPABLE(0)`.
- Applies `setrlimit`: `RLIMIT_FSIZE=0`, `RLIMIT_CORE=0`, `RLIMIT_NOFILE=32`.

---

## 2. `manifest.json` Schema

Parsed and validated by `crates/perry-sdk/src/types.rs` (`parse_module_manifest`).

| Field | Type | Default | Required | Notes |
|---|---|---|---|---|
| `schema_version` | integer | `1` | no | Manifest schema version |
| `id` | string | — | yes | Safe identifier (max 128 chars; ASCII alphanumeric, `.`, `_`, `-`; no `..`, leading `.`/`-`) |
| `slug` | string | folder name | yes | Safe identifier (max 96 chars) |
| `name` | string | — | yes | Display name (non-empty, no control chars) |
| `manufacturer` | string | `""` | no | Vendor label |
| `description` | string | `""` | no | Short summary for cards |
| `category` | string | `"other"` | no | `mouse` \| `keyboard` \| `speaker` \| `gamepad` \| `headset` \| `mic` \| `monitor` \| `other` |
| `version` | string | `"1.0.0"` | yes | Non-empty version string |
| `sdk_abi` | string | `"1.0"` | yes | Compatible when `major == 1` and `minor <= 0` |
| `runtime` | string | `"luau"` | yes | Strictly `"luau"` (case-insensitive) |
| `entry_script` | string | `"module.luau"` if present | yes | Safe relative subpath under module dir; symlink escapes rejected |
| `illustration` | string | `""` | no | Safe relative subpath to `.svg`, `.png`, `.jpg`, or `.webp` |
| `card_size` | string | `""` | no | Home grid span: `"1x1"`, `"1x2"`, `"2x1"`, or `"2x2"` (alias: `tile_size`) |
| `status` | string | `"untested"` | yes (policy) | `tested` (green) \| `untested` (yellow) \| `unverified` (red `"Placeholder"`) |
| `requires_internet` | bool | `false` | no | Keep `false` (sandbox forbids network access) |
| `homepage` | string | `""` | no | Optional URL |
| `matches` | array | `[]` | no | USB/HID match rules |
| `capabilities` | object | all `false` | no | Hardware capabilities object |
| `permissions` | string[] | `[]` | no | Recognized: `"hid"`, `"telemetry"`, `"uinput"`, `"firmware_update"` |
| `allowed_report_ids` | `(u8 \| hex)[]` | `[]` | no | Empty = unrestricted; non-empty = strict allowlist checked against `packet[0]` |

### `matches[]` Rule

| Field | Type | Default | Notes |
|---|---|---|---|
| `bus` | string | `"hid"` | Non-empty, no control chars |
| `vid` | integer or hex string | — | Required, `1..=65535` (e.g. `"0x30fa"`) |
| `pid` | integer or hex string | — | Required, `1..=65535` |
| `usage_page` | integer or hex string | omitted | Optional HID usage page filter |
| `usage` | integer or hex string | omitted | Optional HID usage filter |
| `interface` | integer | omitted | Optional USB interface number |

### `capabilities` Object

```text
controls  lighting  performance  macros  onboard_profiles  battery  firmware_update  telemetry  keyboard_remap
```

> `keyboard_remap` only takes effect when both `manifest.capabilities.keyboard_remap` and (if specified) `describe().capabilities.keyboard_remap` are `true`.

---

## 3. `perry.*` Sandbox API

Registered before `lua.sandbox(true)` in `crates/perry-module-host/src/main.rs`.

| Function | Arguments | Returns | Notes |
|---|---|---|---|
| `perry.log(level?, msg)` | `level?: string` (`"info"`), `msg: string` | `nil` | JSON-RPC log line (`"error"`, `"warn"`, or info); stderr in `--check` |
| `perry.send_feature(bytes)` | `{ number }` (`1..=1024`, `0..=255`) | `true` | Brokered `hid.send_feature`; disabled in `--check` |
| `perry.get_feature(report_id, length)` | `report_id: 0..255`, `length: 1..1024` | `{ number }` | Brokered `hid.get_feature` (array-tagged); disabled in `--check` |
| `perry.write_output(bytes)` | `{ number }` (`1..=1024`, `0..=255`) | `true` | Brokered `hid.write_output`; disabled in `--check` |
| `perry.read_input(timeout_ms?)` | `timeout_ms?: integer` (default `20`, clamped `0..=250`) | `{ number }` | Brokered `hid.read_input` (array-tagged); disabled in `--check` |
| `perry.poll_activity()` | none | `boolean` | Brokered `hid.poll_activity`; disabled in `--check` |
| `perry.sleep_ms(ms)` | `ms: integer` (clamped `0..=250`) | `nil` | Consumes `5000 ms` per-RPC sleep budget; no-op in `--check` |
| `perry.parse_hex(raw)` | `"#rrggbb"` or `"rrggbb"` | `{ r, g, b }` (`0..255`) | `{0, 0, 0}` on malformed input |
| `perry.to_hex(r, g, b)` | `r, g, b: integer` (clamped `0..=255`) | `"#rrggbb"` | Lowercase hex string |
| `perry.hex_packet(bytes)` | `{ number }` (`1..=1024`) | `string` | Formats bytes via `perry_sdk::format_packet_hex` |
| `perry.evdev_code(name)` | `string` (e.g. `"KEY_A"`, `"BTN_LEFT"`) | `integer` | Resolves via `perry_sdk::input_codes::resolve_input_code` |
| `perry.clamp(v, lo, hi)` | `v, lo, hi: number` | `number` | Clamps `v` into `[lo, hi]` |
| `perry.array(tbl?)` | `tbl?: table` | `table` | Tags table with `array_metatable` so empty tables serialize as `[]` |

---

## 4. `ctx` Object & `M.*` Hooks

`module.luau` must return a module table `M`. Every hook receives `ctx`:

```lua
ctx = {
  device = {
    vid = 0x30fa,          -- 0 in --check
    pid = 0x1440,          -- 0 in --check
    product = "...",       -- "Static Check" in --check
    manufacturer = "...",  -- "" in --check
    serial = "...",
    simulated = false,     -- true in --check or simulator mode
  }
}
```

Only `M.describe(ctx)` is required; all other hooks are optional.

| Hook | Extra Args | Timeout | Return Value |
|---|---|---|---|
| `M.init(ctx)` | — | `DEFAULT` (4 s) | Ignored; updates `ctx.device` |
| `M.describe(ctx)` | — | `DEFAULT` (4 s) | **Required** descriptor table (Section 5) |
| `M.validate_state(ctx, state)` | `state` | `DEFAULT` (4 s) | Normalized `state` table (or `nil`) |
| `M.apply_state(ctx, state, mode)` | `state`, `"preview"` \| `"commit"` | `LONG` (15 s) | Status string (defaults to `"Applied"`) |
| `M.apply_live_lighting(ctx, state)` | `state` | `FAST` (0.7 s) | Ignored |
| `M.dry_run_summary(ctx, state)` | `state` | `FAST` (0.7 s) | String summary |
| `M.read_bindings(ctx, state)` | `state` | `FAST` (0.7 s) | Array of `{ control_id, kind, action, label }` |
| `M.write_binding(ctx, state, control_id, binding)` | `state`, `control_id`, `binding` | `DEFAULT` (4 s) | Updated `state` table |
| `M.build_host_rules(ctx, state)` | `state` | `FAST` (0.7 s) | Array of `HostInputRule` |
| `M.performance_sections(ctx, state)` | `state` | `FAST` (0.7 s) | Array of `PerfSectionSpec` overriding static sections |
| `M.describe_live_color(ctx, state, hex, slot)` | `state`, `hex` (default `"#0077FF"`), `slot` (default `0`) | `FAST` (0.7 s) | `{ quantized_hex, hardware_readout, packet_hex }` |
| `M.upload_macros(ctx, macros)` | `MacroDef[]` | `LONG` (15 s) | Ignored *(experimental)* |
| `M.poll_telemetry(ctx)` | — | `FAST` (0.7 s) | `{ active_dpi_stage?, reactive_input_triggered?, battery_percent?, charging?, axes?: { [name]: number }, status_text?, state_patch?, resync_from_device? }` |
| `M.run_diagnostics(ctx, state)` | `state` | `LONG` (15 s) | `{ ok, in_sync, summary, divergence_items: string[], packet_log }` |
| `M.pull_from_device(ctx, state)` | `state` | `LONG` (15 s) | `{ state, notes: string[] }` |
| `M.run_maintenance_action(ctx, action_id, state)` | `action_id`, `state` | `LONG` (15 s) | `{ state, message }` |

---

## 5. `M.describe(ctx)` Descriptor Schema

### Top-Level Fields

| Field | Type | Fallback |
|---|---|---|
| `device_id` | string | `manifest.id` |
| `display_name` | string | `manifest.name` |
| `manufacturer` | string | `manifest.manufacturer` |
| `model_number` | string | `ctx.device.product` |
| `category` | string | `manifest.category` |
| `transport_name` | string | `"Simulated HID"` or `"USB HID"` (`wireless` / `2.4g` / `bluetooth` sets status to `Wireless`) |
| `firmware_version` | string | `""` |
| `capabilities` | object | Overrides `manifest.capabilities` booleans (`keyboard_remap` can only narrow) |
| `default_state` | table | `{}` |
| `builtin_presets` | array | Objects with non-empty `id` |
| `controls` | table | Optional Controls facet |
| `lighting` | table | Optional Lighting facet |
| `performance_sections` | array | Optional static Performance sections |
| `onboard` | table | `{ has_onboard_memory, onboard_profile_slots, memory_summary, firmware_capabilities: string[] }` |
| `maintenance_actions` | array | `{ id, label, description, destructive, requires_online }[]` |
| `onboard_macros` | table | Object presence enables `supports_onboard_macros()` |

### `controls`

```lua
controls = {
  remap_allowed = true,
  policy_notice = "",
  shell_finishes = { { "white", "Glacier White" } }, -- or { id = ..., label = ... }
  inputs = {
    {
      id = "left", label = "Left Click", svg_element_id = "",
      anchor_x = 0.36, anchor_y = 0.24, -- normalized 0.0..1.0 (default 0.5)
      kind = "button", programmable = true, supports_macros = true,
      physical_summary = "",
    },
  },
  available_actions = {
    { id = "mouse_left", category = "Mouse", label = "Left Click", kind = "mouse", action = "left", detail = "", host_only = false },
  },
}
```

### `lighting`

```lua
lighting = {
  color_range = {
    kind = "rgb8bit", -- monochrome | indexed | rgb4bit | rgb8bit
    bit_depth = 8, max_distinct_colors = 16777216,
    indexed_stops = { "#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF" },
    supports_wheel = true, range_label = "24-bit RGB (16.7M colors)",
  },
  min_brightness = 0, max_brightness = 7, min_speed = 0, max_speed = 5,
  supports_palette = false, palette_variable_size = false,
  default_palette_slots = 0, max_palette_slots = 0, supports_per_key = false,
  miniature_svg_highlights = {},
  zones = { { id = "primary", name = "Primary", svg_zone_id = "" } },
  effects = {
    {
      id = "single_static", name = "Static", description = "", preview_pattern = "static",
      uses_color = true, uses_palette = false, uses_speed = true,
      uses_brightness = true, uses_direction = false, uses_reactive_mask = false,
    },
  },
  builtin_presets = {}, -- { id, name, primary_color, palette, enabled_mask, builtin }
}
```

### `performance_sections[]` (`PerfControlType`)

| `type` string | Parsed Enum | Current UI Widget | Maturity |
|---|---|---|---|
| `"dpi_stages"` | `DpiStages` | DPI stage grid tiles (slider, enable switch, stage color well) | Stable |
| `"toggle"` | `Toggle` | M3 switch | Stable |
| `"segmented"` | `Segmented` | Connected button group | Stable |
| `"slider"` (default) | `Slider` | M3 slider | Stable |
| `"int_spin"` / `"spin"` | `IntSpin` | Fallback: M3 slider | Experimental |
| `"gamepad_deadzone"` / `"deadzone"` | `GamepadDeadzone` | Fallback: M3 slider | Experimental |
| `"response_curve"` | `ResponseCurve` | Fallback: M3 slider | Experimental |
| `"actuation_range"` / `"actuation"` | `ActuationRange` | Fallback: M3 slider | Experimental |
| `"graphic_eq"` / `"eq"` | `GraphicEq` | Fallback: M3 slider | Experimental |

---

## 6. Host-Recognized `default_state` & Data Schemas

Perry passes `state` through to your module opaquely, **except** for the keys below that the built-in tabs read and write directly. If your module includes these features, match these exact shapes:

### `state` (Mouse / Lighting / Perf)

```json
{
  "buttons": [
    { "id": "left_click", "kind": "mouse", "action": "left" }
  ],
  "active_dpi_stage": 0,
  "dpi_stages": [
    { "value": 800, "enabled": true, "color": "#FF0000" },
    { "value": 1600, "enabled": true, "color": "#FFFF00" }
  ],
  "polling_rate": 1000,
  "double_click_ms": 200,
  "lighting": {
    "mode": "single_static",
    "color": "#00BFA5",
    "brightness": 6,
    "speed": 3,
    "direction": 0,
    "symmetry": true,
    "user_colors": ["#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF"],
    "mode_palettes": {
      "single_static": ["#00BFA5", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF"]
    },
    "mode_colors": {
      "single_static": "#00BFA5"
    },
    "user_color_mask": 127,
    "react_button_mask": 63
  }
}
```

- **`dpi_stages`:** Array of **objects** `{ "value": int, "enabled": bool, "color": "#RRGGBB" }` (not bare numbers). `active_dpi_stage` is **0-indexed**.
- **`polling_rate` / `double_click_ms`:** When present on `state`, the Perf tab renders the side-by-side USB Polling Rate selector (`125`/`250`/`500`/`1000` Hz) and Double-Click Speed slider automatically, and skips duplicating them from `performance_sections`.
- **`lighting.user_colors` vs `lighting.palette`:** If `lighting.user_colors` exists, Perry reads and writes that key (supporting 6 or 7 slots); otherwise it uses `lighting.palette`.
- **`lighting.mode_palettes` / `lighting.mode_colors`:** Maintained automatically by Perry per effect ID so switching lighting modes never overwrites another mode's colors.

### `MacroDef` (passed to `M.upload_macros`)

```json
{
  "id": "macro_1",
  "name": "Copy",
  "repeat": "once",
  "repeat_count": 1,
  "backend": "host",
  "events": [
    { "kind": "key_down", "value": "KEY_LEFTCTRL", "delay_ms": 20 },
    { "kind": "key_down", "value": "KEY_C", "delay_ms": 20 },
    { "kind": "key_up", "value": "KEY_C", "delay_ms": 20 },
    { "kind": "key_up", "value": "KEY_LEFTCTRL", "delay_ms": 20 }
  ]
}
```

### `HostInputRule` (returned by `M.build_host_rules`)

```json
{
  "module_id": "org.perry.my-mouse",
  "vid": 12538,
  "pid": 5184,
  "source_input_kind": "mouse",
  "source_code": 275,
  "target_kind": "shortcut",
  "target_action": "CTRL+C",
  "allow_keyboard_remap": false
}
```

`module_id`, `vid`, and `pid` default to the active manifest/connection if omitted or `0`. `allow_keyboard_remap` is forced `false` unless `capabilities.keyboard_remap` is opted in.

### `catalogue.json` Entry Schema

Generated exclusively by `Perry-Modules/.github/scripts/build_catalogue.py` on merge to `main`:

```json
{
  "id": "org.perry.evofox-phantom-air",
  "slug": "evofox-phantom-air",
  "name": "EvoFox Phantom Air",
  "manufacturer": "Amkette / EvoFox",
  "category": "mouse",
  "version": "1.0.0",
  "sdk_abi": "1.0",
  "status": "tested",
  "requires_internet": false,
  "description": "...",
  "homepage": "https://github.com/brightestautumn/Perry-Modules/tree/main/evofox-phantom-air",
  "base_url": "https://raw.githubusercontent.com/brightestautumn/Perry-Modules/main/evofox-phantom-air",
  "files": ["manifest.json", "module.luau", "assets/device.png"],
  "download_url": "https://raw.githubusercontent.com/brightestautumn/Perry-Modules/main/evofox-phantom-air/manifest.json"
}
```

Perry's **Browse Modules → Install** button downloads each safe relative file from `base_url` (HTTPS only, no redirects, `2 MiB` cap per file) into a temporary directory, runs `validate_luau_module_package` (`perry-module-host --check`), and installs it into `$XDG_DATA_HOME/perry/modules/<slug>/`.

---

## 7. HID Broker Policy

Enforced in `check_hid_packet_safety` and `handle_broker_rpc` (`crates/perry-sdk/src/module_host.rs`):

1. Per-RPC HID ops must remain `<= 1536`.
2. A hardware or simulated transport must be attached.
3. Packet length must be `1..=1024` bytes.
4. `hid.send_feature`, `hid.write_output`, `hid.get_feature` require `"hid"` in `manifest.permissions`.
5. `hid.read_input`, `hid.poll_activity` require `"hid"` or `"telemetry"` in `manifest.permissions`.
6. If `manifest.allowed_report_ids` is non-empty, `packet[0]` / `report_id` must be in the list.
7. Writes (`send_feature` / `write_output`) `> 64` bytes require `"firmware_update"` permission.

---

## 8. JSON-RPC Wire Protocol (`stdin` / `stdout`)

- **Host → Worker request:** `{"id": 1, "method": "apply_state", "params": {"state": {...}, "mode": "commit"}}`
- **Host → Worker shutdown:** `{"id": 0, "method": "shutdown", "params": {}}`
- **Worker → Host log:** `{"log": {"level": "info", "msg": "..."}}`
- **Worker → Host broker RPC:** `{"rpc": "hid.send_feature", "bytes": [7, 1, 255, 0, 0]}`
  - **Reply:** `{"ok": true}` (or `{"ok": true, "bytes": [...]}` / `{"ok": true, "active": true}` / `{"ok": false, "error": "..."}`)
- **Worker → Host final result:** `{"id": 1, "ok": true, "has_method": true, "result": "Applied"}` (or `{"id": 1, "ok": false, "error": "..."}`)
