# System Architecture

Phantom Air Control separates hardware protocol logic, device discovery, host-level input injection, and the desktop UI into clean C++20 modules.

## Layer Breakdown

```text
+-----------------------------------------------------------------------+
|  Applications                                                         |
|  - Qt6 GUI (src/gui/) : MainWindow, MouseInteractiveWidget, Popups    |
|  - CLI (src/cli/)     : phantom-air-cli (list, status, apply, ...)    |
|  - Daemon (src/daemon/): phantom-air-inputd (evdev + uinput service)  |
+-----------------------------------+-----------------------------------+
                                    |
+-----------------------------------v-----------------------------------+
|  Multi-Device Abstraction (include/phantom_air/ & src/core/)          |
|  - DeviceSpec & ControlInputSpec (Mouse / Keyboard / Gamepad metadata)|
|  - IDeviceDriver + DeviceRegistry (discovery, presets, backends)      |
|  - Concrete Drivers (src/devices/evofox_phantom_air.cpp, ...)         |
+-----------------------------------+-----------------------------------+
                                    |
+-----------------------------------v-----------------------------------+
|  Core Protocol & Persistence (src/core/)                              |
|  - models.hpp/cpp     : Profiles, Bindings, Lighting, Macros, JSON    |
|  - protocol.hpp/cpp   : Sparse EEPROM encoding/decoding, LUTs, 4-bit  |
|  - device.hpp/cpp     : HidrawDevice, SimulatorDevice, sysfs probing  |
|  - storage.hpp/cpp    : Atomic XDG JSON persistence & HW backup       |
|  - input_service.*    : evdev grab, uinput emission, kcminputrc mirror|
+-----------------------------------------------------------------------+
```

## Multi-Device Support Model

Every supported peripheral implements `phantom_air::IDeviceDriver` (`include/phantom_air/device_driver.hpp`) and exposes a declarative `phantom_air::DeviceSpec` (`include/phantom_air/device_spec.hpp`):

- **`DeviceCategory`**: `Mouse`, `Keyboard`, or `Gamepad`.
- **`controls`**: Normalized vector coordinates (`anchor_x`, `anchor_y`), display labels, default bindings, hardware vs. host remappability (`hardware_remappable`, `host_remappable`), and Button Response participation (`supports_reactive_light`).
- **`lighting`**: Supported `ColorDepth` (`None`, `Nib4Bit` 16-level hardware channels, or `Rgb8Bit` 24-bit RGB), curated swatches, palette slot count, and per-mode capability flags (`LightingModeCapability`: speed, brightness, primary color, 7-slot user palette, direction bitmask `0..3`, symmetry).
- **`performance`**: Optional sensor DPI tables, polling rates, double-click range, rapid-fire range, scroll multiplier range, or future keyboard actuation / gamepad axis deadzone flags.

The Qt6 GUI (`MainWindow`, `MouseInteractiveWidget`, `HardwareColorPicker`, `KeyRemapPopup`) reads directly from `DeviceSpec` so unsupported sliders, continuous color wheels, or impossible directions are automatically hidden per device and lighting mode.

## Threading & Safety Model

- **`MainWindow` (Qt GUI thread)**: Never blocks on `ioctl` / HID I/O or `evdev` reads.
- **`HidWorker` (`QThread`)**: Owns the `DeviceBackend`, coalesces live lighting previews, monitors reactive clicks for `Button Response`, and verifies EEPROM readback after `Apply`.
- **`phantom-air-inputd`**: Runs standalone (via systemd user service) when host-only features are used (keyboard chords, media keys, macros, precision DPI, scroll scaling, or software Button Response hooks).
