# Supported Devices & Experimental Status

This document tracks every peripheral module in [Perry-Modules](https://github.com/brightestautumn/Perry-Modules), its hardware verification status, device type, and which platform features/categories are currently experimental.

---

## Status Legend

Every module carries a mandatory `"status"` field in `manifest.json`, shown as a badge on **Modules** and **Browse Modules** cards:

| Status Value | UI Badge | Meaning |
|---|---|---|
| `"tested"` | **Tested** (green) | Verified on physical hardware (safe writes, readback/behavior confirmed) |
| `"untested"` | **Untested** (yellow) | Protocol drafted from captures/specs; hardware verification pending (`VERIFIED_HW = false`) |
| `"unverified"` | **Placeholder** (red) | Early stub, experimental skeleton, or uncertain protocol (`VERIFIED_HW = false`) |

---

## Supported Devices

| Device | Manufacturer | Module ID | Type | Status | Match IDs (`VID:PID`, usage page) | Capabilities |
|---|---|---|---|---|---|---|
| **EvoFox Phantom Air** | Amkette / EvoFox | `org.perry.evofox-phantom-air` | `mouse` | **Tested** | `0x30fa:0x1440`, `0x1e01`, `0x1441`, `0x1442`, `0x1450`, `0x1540`, `0x1040` (`0xff00`) | Controls, Lighting (single-color, palette, DPI-linked, `mono_water`), Performance (6 DPI stages, 8 presets), Macros, Onboard Profiles, Telemetry |

> No other device modules are shipped right now. Previous unverified/placeholder modules were intentionally removed so the catalogue only tracks modules you actively maintain and verify.

---

## Category & Feature Support Matrix

Perry standardizes workspace tabs per `DeviceCategory`, even when a category does not yet have a hardware-verified module.

| Category | Standard Tabs | Status | Notes |
|---|---|---|---|
| `mouse` | `Controls` · `Lighting` · `Perf` · `Macros` · `Device` | **Stable** | Exercised end-to-end on real hardware with EvoFox Phantom Air |
| `keyboard` | `Controls` · `Lighting` · `Perf` · `Macros` · `Device` | **Experimental** | Layout & `keyd` boundary implemented; no hardware-verified module yet (`keyboard_remap` disabled by default) |
| `gamepad` | `Controls` · `Lighting` · `Perf` · `Macros` · `Device` | **Experimental** | Tab layout exists; `gamepad_deadzone` currently falls back to slider |
| `headset` | `Audio` · `Lighting` · `Device` | **Experimental** | Tab layout exists; no hardware-verified module yet; `graphic_eq` falls back to slider |
| `speaker` | `Audio` · `Lighting` · `Device` | **Experimental** | Tab layout exists; no hardware-verified module yet |
| `mic` | `Audio` · `Lighting` · `Device` | **Experimental** | Tab layout exists; no hardware-verified module yet |
| `monitor` | `Display` · `Lighting` · `Device` | **Experimental** | Tab layout exists; no hardware-verified module yet (no DDC/CI backend built in) |
| `other` | `Controls` · `Lighting` · `Perf` · `Device` | **Experimental** | Generic fallback layout |

### Experimental Capabilities / Widgets

| Feature | State | Details |
|---|---|---|
| `PerfControlType`: `dpi_stages`, `toggle`, `segmented`, `slider` | **Stable** | Dedicated M3 widgets implemented |
| `PerfControlType`: `int_spin`, `gamepad_deadzone`, `response_curve`, `actuation_range`, `graphic_eq` | **Experimental** | Parsed by `perry-sdk`, currently rendered as horizontal sliders |
| `capabilities.keyboard_remap` | **Experimental / Opt-in** | Double-gated (manifest + `describe()`). Internal `BUS_I8042` keyboards remain owned by `keyd` |
| `capabilities.firmware_update` | **Experimental / Restricted** | Unlocks HID write payloads `> 64` bytes; no firmware flasher UI ships yet |
| `capabilities.battery` | **Minimal / Experimental** | Renders CMF-style battery bar below artwork on Controls when `telemetry.battery_percent` is returned |
| `onboard_macros` | **Experimental** | RPC hook exists (`M.upload_macros`), awaiting verified multi-device hardware testing |
| `lighting.supports_per_key` | **Experimental** | Descriptor field parsed; per-key matrix editor UI is not implemented yet |

---

## Adding a Device

Want your device listed here? Build a Luau module following [MODULE_GUIDE.md](MODULE_GUIDE.md) and submit a PR to [Perry-Modules](https://github.com/brightestautumn/Perry-Modules). Once merged and verified, add a row to this table (keeping the exact `"tested"` / `"untested"` / `"unverified"` status from its `manifest.json`).
