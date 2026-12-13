# Perry — Peripheral Manager for Linux

**Perry** is a lightweight, modular, offline-first peripheral management suite for Linux written in **C++20** and **Qt6** with a **Material 3 Expressive** interface.

Instead of hardcoding everything around a single mouse or bundling bloated vendor bloatware, Perry separates the core manager from hardware device drivers and follows one central principle:

> **The physical device is the interface.**  
> Select physical inputs directly on layered SVG device artwork, configure capability-driven workspaces, and install only the peripheral modules you actually own.

---

## Architecture & Repositories

Perry uses a decoupled, zero-default-modules architecture:

- **Core Manager (`Perry-Peripheral-Manager`)** — Owns the application shell (`Home`, `Extensions`, `Settings`), Material 3 Expressive design system (`libperry_ui`), interactive layered SVG canvas, global profiles & color presets, macro studio, host input daemon (`perry-inputd`), startup log viewer, offline backup/restore, and the Qt-free C++20 module SDK (`libperry_sdk`). **Zero device modules are installed by default.**
- **External Modules (`Perry-Modules`)** — Maintained completely separately with one self-contained directory per device (`Perry-Modules/<device-name>/`). Users can install local module directories offline or browse remote indexes on demand.

### Built Targets

| Component | Purpose |
|---|---|
| `perry` | Qt6 Material 3 Expressive desktop application |
| `libperry_sdk` (`Perry::SDK`) | Pure C++20 SDK, capability facets (`Controls`, `Lighting`, `Performance`, `Macros`, `Device`), HID/transport abstractions, storage, and logging |
| `libperry_ui` (`Perry::UI`) | Reusable Material 3 Expressive UI library, custom color wheel, Material icons, and SVG canvas engine |
| `perry-modctl` | CLI utility to `install`, `validate`, `list`, `remove`, `sync-udev`, `backup`, `restore`, `init`, and `simulate` modules |
| `perry-inputd` | Linux `evdev` / `uinput` host service executing desktop shortcuts, sequences, and host-side macros |

---

## Highlights

- **Zero Built-in Bloat, Offline-First:** Running installed modules, switching profiles, editing DPI/lighting, recording macros, viewing startup logs, and exporting/restoring backups work **100% offline**. Internet access is only used when you explicitly search an online module catalog or check for updates (unless a third-party module itself declares `"requires_internet": true`).
- **Capability-Driven Workspace:** By default, the navigation rail shows **Home**, **Extensions**, and **Settings**. When you open a peripheral, Perry builds the device workspace (**Controls**, **Lighting**, **Perf**, **Macros**, **Device**) strictly from the capabilities exposed by that module.
- **Interactive SVG Device Stage:** Layered SVG illustrations highlight exact physical elements on hover/tap with collision-free callout pills, variant shell finishes, and hardware-accurate lighting previews.
- **Multi-Peripheral Support & `keyd` Boundary:** Built around unified facets for **mice, keyboards, gamepads, and headsets**. System-level keyboard remapping is intentionally out of scope (handled externally via [`keyd`](https://github.com/rvaiya/keyd)).
- **Appearance, Logs & Portable Backups:** Categorized Settings menu with dynamic Material 3 palettes, density options, live runtime logs since startup, and single-file JSON backup/restore covering every installed module.

---

## Dependencies

CMake (`>= 3.22`), Ninja, C++20 compiler, `nlohmann_json`, Qt6 (`Widgets`, `Svg`, `Network`), `GTest` (for unit tests), and Linux kernel headers (`uinput`/`hidraw`):

| Distro | Packages |
|---|---|
| **Arch / CachyOS / Manjaro** | `base-devel cmake ninja nlohmann-json qt6-base qt6-svg gtest linux-api-headers` |
| **Debian / Ubuntu / Pop!_OS** | `build-essential cmake ninja-build nlohmann-json3-dev qt6-base-dev qt6-svg-dev libgtest-dev linux-libc-dev` |
| **Fedora / Nobara** | `gcc-c++ cmake ninja-build nlohmann-json-devel qt6-qtbase-devel qt6-qtsvg-devel gtest-devel kernel-headers` |
| **openSUSE Tumbleweed / Leap** | `gcc-c++ cmake ninja nlohmann_json-devel qt6-widgets-devel qt6-svg-devel gtest linux-glibc-devel` |

---

## Build, Test & Install

```bash
# Configure and build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build -j

# Run SDK & core test suites
ctest --test-dir build --output-on-failure

# Install locally to ~/.local/bin and ~/.local/lib
cmake --install build --prefix "$HOME/.local"
```

Launch Perry:

```bash
perry
# Or launch against a module offline using the built-in simulator:
perry --simulate --open <module-id>
```

Available CLI options for `perry`:
- `--simulate` — force simulated transport without hardware
- `--modules-dir <path>` — scan an additional module directory
- `--open <module-id>` — open directly into a module workspace
- `--shell-tab <0|1|2>` — open directly to `Home` (`0`), `Extensions` (`1`), or `Settings` (`2`)
- `--tab <controls|lighting|perf|macros|device>` — jump to a workspace tab

---

## Managing & Building Modules (`perry-modctl`)

Modules live independently under `~/.local/share/perry/modules/<device-name>/` (or `/usr/lib/perry/modules/<device-name>/`). You can install them from the **Extensions** tab in the UI or via `perry-modctl`:

```bash
perry-modctl list                        # List installed modules
perry-modctl validate <module-dir>       # Verify manifest.json and SDK ABI
perry-modctl install <module-dir>        # Install local module offline
perry-modctl sync-udev                   # Generate udev rules for installed modules
perry-modctl init <dir> --category mouse # Scaffold a new Perry-Modules/<device-name> skeleton
perry-modctl simulate <module-dir>       # Preview module in Perry simulator
perry-modctl backup backup.json          # Export offline preferences, profiles & macros
perry-modctl restore backup.json         # Restore saved backup bundle
```

---

## Documentation

- [Module User & Developer Guide (`docs/MODULES.md`)](docs/MODULES.md)
- [Architecture Overview (`docs/architecture.md`)](docs/architecture.md)
- [Adding a Device Driver (`docs/adding_a_device.md`)](docs/adding_a_device.md)
- [Contributing (`CONTRIBUTING.md`)](CONTRIBUTING.md)
