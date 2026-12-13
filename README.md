# Phantom Air Control (Aether) for Linux

A native **C++20** peripheral suite (`phantom_core`, `phantom-air-control`, `phantom-air-cli`, and `phantom-air-inputd`) built on a clean multi-device driver framework supporting **mice, keyboards, and gamepads**.

First-party hardware support ships out of the box for **EvoFox Phantom Air** (`30fa:1440` wired Instant A825 and `30fa:1441 / 1442 / 1450 / 1540 / 1040` wireless/S203 variants), verified against official Windows USB captures (`Gaming Mouse 3.0.exe`).

## Key Features

- **Extensible Multi-Device Architecture (`DeviceSpec` + `IDeviceDriver` + `DeviceRegistry`)**:
  - Clean separation between declarative device capabilities (`Mouse`, `Keyboard`, `Gamepad`), protocol serialization, transport backends, and Qt6 Material Expressive UI.
  - Ready for contributors to add new mice, keyboards, and gamepads (see [docs/adding_a_device.md](docs/adding_a_device.md)).
- **Tap-to-Popup Key Remapping**:
  - Interactive device canvas stays **calm and static** outside the Lighting page.
  - No button selected by default; tap any control on the device preview to open a floating **Material Expressive** remap popup (`KeyRemapPopup`), and tap outside or press `Esc` to close and unfocus.
  - Native onboard actions plus Linux `evdev`/`uinput` host service (`phantom-air-inputd`) actions: arbitrary key chords (`chord:CTRL+SHIFT+T`), sequences (`seq:A,B,ENTER`), media keys, precision DPI hold (`0.25x`), scroll multiplier (`1–10x`), rapid-fire, and macros.
- **Accurate Windows-Parity RGB Lighting**:
  - Hardware-exact EEPROM serialization matching official Windows captures (`Cycle Breathing`, `Static Color`, `DPI Static`, `DPI Breathing`, `Flowing Water`, `Mono Water`, `Comet`, `Neon`, `Ambilight`, `Flicker`, `Star Trek`, `Ripple`, `Enraptured`, `Button Response`, `LED Off`).
  - **Discrete Hardware Color Picker**: Presents the exact 4-bit per-channel swatches (`0..15` R/G/B steps) supported by the Instant A825/S203 controller instead of unfaithful continuous colors, adapting to 24-bit RGB for future devices.
  - **7-Slot Custom Palette & Controls**: Configure custom colors `1..7` with per-slot checkboxes (`0x001D` bitmask), Clockwise / Counter-CW / Two-way / Overwrite directions, Symmetry, Speed (`0–5`), and Brightness (`0–7`).
  - **Interactive Button Response**: When `Button Response` (`Reactive`) mode is active on the Lighting page, callouts display Material Expressive toggle indicators and tapping buttons on the mouse preview includes or excludes them from live hardware click flashes.
- **Performance & Sensor Tuning**:
  - 6 independent DPI stages with enable toggles, custom indicator colors, and sensor-aware steps (`Instant A825` wired `600–12,800 DPI`, `Instant S203` wireless `200–12,800 DPI`).
  - Real `125 / 250 / 500 / 1000 Hz` USB polling rates, hardware Double-Click Timer (`0x001A`, `8–300 ms`), Rapid-Fire interval (`0x07 0x17`, `10–1000 ms`), and Wheel Scroll speed (`1–10x`).
- **Hardware Safety**:
  - Sparse EEPROM diffing, atomic config & `hardware-backup.json` snapshots, readback verification, button health probe (`probe-buttons`), and official 89-transaction factory baseline reset (`baseline-reset`).

## Cross-Distro Build Dependencies

| Distro | Packages |
|---|---|
| **Arch / Manjaro / CachyOS** | `base-devel cmake ninja nlohmann-json qt6-base qt6-svg gtest linux-api-headers` |
| **Debian / Ubuntu / Pop!_OS / Mint** | `build-essential cmake ninja-build nlohmann-json3-dev qt6-base-dev qt6-svg-dev libgtest-dev linux-libc-dev` |
| **Fedora / RHEL / Nobara** | `gcc-c++ cmake ninja-build nlohmann-json-devel qt6-qtbase-devel qt6-qtsvg-devel gtest-devel kernel-headers` |
| **openSUSE Tumbleweed / Leap** | `gcc-c++ cmake ninja nlohmann_json-devel qt6-widgets-devel qt6-svg-devel gtest linux-glibc-devel` |

## Build, Test & Run

```bash
make build
make test
./build/phantom-air-control --simulate   # offline preview without hardware
```

## CLI Usage

```bash
./build/phantom-air-cli list
./build/phantom-air-cli doctor
./build/phantom-air-cli status
./build/phantom-air-cli probe-buttons
./build/phantom-air-cli apply --profile 1
./build/phantom-air-cli pull-from-device
./build/phantom-air-cli set-lighting single_static --color '#00bbff' --brightness 6
./build/phantom-air-cli set-lighting reactive --react-mask 7 --brightness 6
./build/phantom-air-cli baseline-reset --yes
```

## Install

```bash
./scripts/install.sh
```

Installs binaries (`phantom-air-control`, `phantom-air-cli`, `phantom-air-inputd`), desktop entries, generated systemd user service (`phantom-air-input.service` matching your install prefix), and cross-distro udev rules (`60-phantom-air.rules` in `/usr/lib/udev/rules.d`, `/lib/udev/rules.d`, or `/etc/udev/rules.d`).

## Contributing & Architecture

- [CONTRIBUTING.md](CONTRIBUTING.md)
- [docs/architecture.md](docs/architecture.md)
- [docs/adding_a_device.md](docs/adding_a_device.md)
- [docs/PROTOCOL.md](docs/PROTOCOL.md)
- [docs/SUPPORT.md](docs/SUPPORT.md)
