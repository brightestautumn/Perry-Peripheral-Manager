# Contributing to Phantom Air Control

Welcome! This project is structured so contributors can improve UI/UX, add protocol fixes, or implement support for entirely new **mice, keyboards, and gamepads** without modifying unrelated subsystems.

## Architecture Overview

Read [docs/architecture.md](docs/architecture.md) first to understand the layer boundaries (`models` -> `protocol` -> `device` -> `DeviceRegistry` / `IDeviceDriver` -> CLI / Daemon / Qt6 GUI).

Read [docs/adding_a_device.md](docs/adding_a_device.md) when adding support for a new USB HID peripheral.

## Local Development Workflow

```bash
# Configure & build with warnings enabled
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build

# Run C++ unit test suite
ctest --test-dir build --output-on-failure

# Launch GUI without hardware attached
./build/phantom-air-control --simulate
```

Before opening a pull request:
1. Build cleanly with zero `-Wall -Wextra -Wpedantic` warnings.
2. Add or update unit tests in `tests/` (`test_device_registry.cpp`, `test_protocol.cpp`, `test_device.cpp`, etc.) and verify `ctest` passes 100%.
3. Keep device-specific protocol bytes and control definitions inside your driver (`src/devices/<vendor>_<model>.cpp`) rather than scattering VID/PID checks across the GUI.

## HID Hardware Testing & Safety Rules

- Never probe undocumented EEPROM commands blindly on live hardware with mismatched report lengths or missing `FeatureReportId` framing. Always inspect the HID report descriptor first.
- Use `baseline-reset --yes` (or `--dry-run` first) when validating new USB captures against the EvoFox Phantom Air EEPROM layout.
- Keep `SimulatorDevice` accurate for CI and headless screenshot verification so UI changes can be tested without physical hardware.
