# UI Architecture & Declarative Module UI Guide

This guide explains:
1. **How Perry handles UI internally**
2. **How module developers are supposed to make UI**

---

## 1. How Perry's UI Is Handled

Perry's UI is **100% host-rendered in Rust** using `egui 0.38`, `eframe 0.38` (`glow` + Wayland/X11 + AccessKit), and a custom Material 3 Expressive component library (`crates/perry-ui/`).

Modules run in a headless sandboxed Luau subprocess (`perry-module-host`). They **cannot** render widgets, ship HTML/JS/CSS, open windows, load fonts, or access the GPU.

### `perry-ui` Subsystems

| File / Folder | Responsibility |
|---|---|
| `color.rs` / `theme.rs` | Independent **`AppTheme`** (`light`, `dark`, `amoled`, `system`) × **`ColorPalette`** (`perry`, `gruvbox`, `tokyonight`, `dracula`, `catppuccin`, `nord`, `rosepine`, `gtk`, `qt`), plus centralized `ThemeLabels` |
| `tokens.rs` | Material 3 Expressive shapes (`M3Shape`), elevations (`M3Elevation`), typography (`M3Type`), density (`M3Density`: `Comfy` / `Compact`) |
| `motion.rs` | Optional spring physics (`SpringSpec`, `emphasized_decelerate`) |
| `lucide_data.rs` / `icons.rs` | 44 bundled **Lucide v0.469.0** SVGs rasterized lazily via `resvg` into cached tinted textures |
| `components/` | Cards, chips, buttons, connected button groups, sliders, switches, color wheel, search bar, dialogs, snackbars, FAB, floating navigation bar |
| `components/canvas.rs` | Artwork loader (`.svg` via `resvg`/`tiny-skia`, `.png`/`.jpg`/`.webp` via `image`), auto-crop via opaque `content_uv`, capped at `640px` max side, plus RGB effect preview cards |
| `kb_nav.rs` | Page-scoped keyboard focus, unified `:focus-visible` ring, auto-scroll on focus gain |

### UX & Safety Invariants

- **Keyboard navigation:** `Tab` switches shell pages or device tabs. Arrow keys focus strictly inside the active page's primary content (top-bar Back/Restart, bottom navbar, and Apply FAB stay out of page focus). Starting targets: Home = device grid, Modules = `Browse Modules`, Perf = first profile tile, Controls = key callouts, Macros = macro list. `Enter` toggles/activates; on DPI tiles, `Enter` enters slider adjust mode (`←`/`→`) and double-`Enter` opens the color picker with auto-focused, pre-selected hex input. `Esc` exits adjust/modal or returns Home.
- **Scroll clipping:** Every custom painter inside a `ScrollArea` intersects its clip rect with `ui.clip_rect()`.
- **Non-blocking updates & crash UI:** Module calls run on `crates/perry-app/src/module_worker.rs`. If a module crashes or times out, Perry opens a **Module Crashed** modal with close button, crash reason, expandable crash-only mini-log, **Restart Module**, and **Copy Logs**. Device pages also provide an icon-only **Restart** button in the top-right header.
- **Session & updates:** Settings displays only the current session (`Wayland` or `X11`), a GitHub repo icon link, and an explicit on-demand **Updates** checker.

---

## 2. How Module Developers Make UI

You **never write UI code**. Instead, you declare **structured metadata and artwork**, and Perry renders a complete themed, keyboard-navigable workspace automatically.

### Declarative Mapping

| What You Declare | Where | What Perry Renders |
|---|---|---|
| `category` | `manifest.json` | Standardized workspace tab bar for that hardware class |
| `card_size` (`1x1`, `1x2`, `2x1`, `2x2`) | `manifest.json` | Tile span in the Home grid |
| `status` (`tested`, `untested`, `unverified`) | `manifest.json` | Green **Tested**, yellow **Untested**, or red **Placeholder** badge |
| `illustration` | `manifest.json` + `assets/` | Centered tile thumbnail and interactive Controls stage |
| `controls.inputs[]` (`anchor_x`, `anchor_y`) | `M.describe()` | Leader-line callout labels with left/right anchored popovers |
| `controls.available_actions[]` | `M.describe()` | Filterable action picker inside the callout popover |
| `capabilities.battery` + `battery_percent` | `manifest.json` + `M.poll_telemetry()` | Minimal battery percentage bar below the artwork on Controls *(no repeated device name)* |
| `lighting.zones[]` | `M.describe()` | Zone pills (hidden automatically when `zones.len() <= 1`) |
| `lighting.effects[]` | `M.describe()` | Visual effect grid (`off` is filtered out; master LED switch sits in the header) |
| `lighting.color_range` + `uses_color` / `uses_palette` | `M.describe()` | Color wheel, hex input (red border on invalid format), 6 default swatches (`#FF0000`–`#FF00FF`), per-mode palettes, or **DPI Stage Colors** (`S1`–`S6`) for `dpi_*` modes |
| `performance_sections[]` | `M.describe()` / `M.performance_sections()` | Grouped settings rows & DPI stage tiles (with clickable color circles) |
| `builtin_presets[]` | `M.describe()` | Profile grid tiles in Performance |
| `onboard_macros` + `capabilities.macros` | `M.describe()` + `manifest.json` | Macro editor and uploader |
| `onboard` + `maintenance_actions[]` | `M.describe()` | Hardware identity, sync/diagnostics card, maintenance actions on Device tab |

### Standardized Tabs per Category

| `category` | Tabs | Status |
|---|---|---|
| `mouse` | `Controls` · `Lighting` · `Perf` · `Macros` · `Device` | Stable |
| `keyboard`, `gamepad` | `Controls` · `Lighting` · `Perf` · `Macros` · `Device` | Experimental |
| `headset`, `speaker`, `mic` | `Audio` · `Lighting` · `Device` | Experimental |
| `monitor` | `Display` · `Lighting` · `Device` | Experimental |
| `other` | `Controls` · `Lighting` · `Perf` · `Device` | Experimental |

---

## 3. Lighting Effect Preview Patterns

Perry matches `effect.id` first, then falls back to `effect.preview_pattern`:

- Recognized IDs: `single_static`, `single_breathing`, `dpi_static`, `dpi_breathing`, `flowing_water`, `cycle_breathing`, `mono_water`, `comet`, `neon`, `ambilight`, `flicker`, `star_trek`, `ripple`, `enraptured`, `reactive`, `off`
- Recognized fallback `preview_pattern` values: `flow`, `neon`, `mono_water`, `breathing`, `dpi_breath`, `cycle_breath`, `flicker`, `static`, `off`

For single-color effects (`single_static`, `single_breathing`, `mono_water`), set `uses_color = true` and `uses_palette = false` so Perry exposes a single color control and keeps each mode's palette isolated.

---

## 4. Performance Controls (`performance_sections[]`)

- **Stable widgets:** `"dpi_stages"`, `"toggle"`, `"segmented"`, `"slider"`.
- **Experimental (slider fallback today):** `"int_spin"`, `"gamepad_deadzone"`, `"response_curve"`, `"actuation_range"`, `"graphic_eq"`.

---

## 5. Artwork & Asset Rules

- Prefer `.svg`, `.png`, or `.webp` with **transparent backgrounds** (Perry auto-crops transparent margins via `content_uv`).
- Keep images lean — rasters above `640px` are downscaled on load anyway.
- Use upright, symmetrical orientation so left/right Controls callouts align cleanly.
- Calibrate anchors interactively with `perry-modctl pick-anchors <module-dir>` and copy the normalized `0.0..1.0` coordinates back into `module.luau`.

---

## 6. Why Declarative Instead of Module UI Code?

- **Security:** Modules stay confined to a headless 16 MiB Luau sandbox with no GPU, font, or window access.
- **Consistency:** Every device inherits the user's palette, Light/Dark/AMOLED mode, density, animations, Lucide icons, and keyboard navigation.
- **Low bloat & RAM:** One native Rust UI serves every device instead of bundling toolkits or webviews per module.
