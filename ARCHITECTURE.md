# Perry Architecture & Directory Guide

**Perry** is structured so every subsystem has a single clear responsibility, zero vendor-specific device logic lives in the core manager, and the UI layer can be redesigned or replaced without touching hardware discovery, device plugins, profiles, or virtual input handling.

---

## 1. Repository Layout

```text
Peripheral Manager/
├── include/
│   ├── perry_sdk/          # Pure C++20 SDK (Zero Qt dependency)
│   │   ├── types.hpp       # Manifest, categories, profiles, presets, macros, prefs
│   │   ├── facets.hpp      # Hardware capability contracts & module ABI
│   │   ├── transport.hpp   # HID discovery & IHidTransport / SimulatedHidTransport
│   │   ├── module_loader.hpp # Lazy manifest scanning & module lifecycle
│   │   ├── storage.hpp     # XDG config, per-module profiles, offline backup/restore
│   │   ├── input_rules.hpp # Host-side action rule persistence
│   │   ├── input_codes.hpp # Linux evdev KEY_*/BTN_* resolution & chord parser
│   │   └── log.hpp         # Thread-safe startup-to-present structured LogStore
│   └── perry_ui/           # View layer contracts (currently Material 3 Qt6 widgets)
│       ├── theme.hpp       # Palette tokens & stylesheet builder
│       ├── icons.hpp       # Vector icon rendering
│       ├── widgets.hpp     # Reusable buttons, sliders, dropdowns, visualizers
│       ├── color_wheel.hpp # HSV wheel, custom palette chips & preset dropdown
│       └── device_canvas.hpp # Layered SVG renderer & interactive callout pills
├── src/
│   ├── sdk/                # Implementation of Perry::SDK
│   ├── ui/                 # Implementation of Perry::UI (swappable visual theme layer)
│   ├── app/                # Perry desktop shell & capability-driven workspace views
│   │   ├── main.cpp        # CLI flags & startup initialization
│   │   ├── app_controller.* # Runtime state, discovery, profiles, backup & polling
│   │   ├── main_window.*   # Navigation rail, workspace bar & view routing
│   │   ├── shell_pages.*   # Home, Extensions catalog browser, Settings
│   │   ├── controls_lighting_tabs.cpp
│   │   └── perf_macros_device_tabs.cpp
│   ├── daemon/
│   │   └── perry_inputd.cpp # Background evdev/uinput daemon for macros & host remaps
│   └── tools/
│       └── perry_modctl.cpp # Offline CLI manager (install, validate, sync-udev, init)
├── data/                   # Desktop entry, AppStream metadata, icon, udev/systemd units
├── scripts/                # Build/run & local install helpers
└── tests/                  # Unit tests for Perry::SDK (test_perry_sdk.cpp)
```

External device drivers live in a completely separate sibling repository:

```text
Perry-Modules/
├── index.json              # Catalog index with category & manufacturer metadata
└── <device-name>/          # One isolated directory per peripheral
    ├── manifest.json       # VID/PID/usage_page rules, category, capabilities, permissions
    ├── assets/device.svg   # Optional layered SVG artwork
    └── ...                 # Driver implementation & module tests
```

---

## 2. Core Boundaries

1. **Zero Built-in Hardware Knowledge:** `perry` ships with **0 installed peripheral modules** (`Home`, `Extensions`, `Settings` at startup). Device discovery matches attached HID/input devices solely against installed `manifest.json` rules.
2. **UI Decoupled from Hardware (`src/ui/` vs `src/sdk/`):** `Perry::SDK` has **zero Qt dependency**. `src/ui/` contains purely visual widgets (currently a temporary Material 3 Expressive Qt6 theme that can be replaced without altering `AppController`, storage, or plugin contracts).
3. **Hardware-First Scope (No Unrelated OS Duplication):** Perry exposes real firmware/hardware features for **Mice, Keyboards, Gamepads, and Headsets** (`Controls`, `Lighting`, `Performance`/calibration, `Macros`, `Device`). Software audio DSP (`EasyEffects`/PipeWire EQ) and OS-wide monitor/fan utilities are intentionally excluded.
4. **Offline-First Operation:** Everything works offline (installed plugins, simulator mode, profiles, color presets, macros, logs, backups). Network calls happen only when explicitly searching the `Extensions` catalog or clicking **Check for Updates**.

---

## 3. Target Plugin Ecosystem Evolution

The codebase is arranged cleanly for the planned sandboxed plugin runtime upgrade:

- **Single lightweight plugin runtime (Sandboxed Lua):** Move device drivers from compiled `.so` libraries to an isolated worker binary (`perry-plugin-host` embedding Lua) running one `plugin.lua` per active device over `stdin`/`stdout` JSON IPC.
- **Brokered hardware safety:** Plugins never receive filesystem access, shell execution, sockets, debug APIs, or raw `/dev/hidraw*` paths. Core opens only the exact device matching `manifest.json` and exposes narrow byte-report calls with firmware-flash gating (`firmware_update` permission).
- **Rich Catalog Browser (`Extensions`):** Search & filter modules in `index.json` by **Device Category** (`mouse`, `keyboard`, `gamepad`, `headset`) and **Manufacturer / Brand**, with offline local-folder install kept first-class.
- **Optional External Keyboard Remapping:** Lift the strict `keyd` block inside [`input_rules.cpp`](src/sdk/input_rules.cpp) & [`perry_inputd.cpp`](src/daemon/perry_inputd.cpp) into a per-device opt-in capability so external keyboards can use either onboard keymap writes or `perry-inputd` `VID:PID`-scoped remapping.
