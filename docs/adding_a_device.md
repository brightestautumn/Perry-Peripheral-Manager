# Adding a New Mouse, Keyboard, or Gamepad

Follow these steps to add first-class support for another HID peripheral using `DeviceSpec`, `IDeviceDriver`, and `DeviceRegistry`.

## Step 1: Create Your Driver Header & Source

Create `include/phantom_air/devices/<your_device>.hpp` and `src/devices/<your_device>.cpp`:

```cpp
#pragma once

#include <memory>
#include "phantom_air/device_driver.hpp"

namespace phantom_air::devices {

class ExampleKeyboardDriver final : public IDeviceDriver {
public:
    ExampleKeyboardDriver();

    const DeviceSpec& spec() const override { return spec_; }
    bool matches(const DeviceInfo& info) const override;
    std::vector<DeviceInfo> discover(const std::filesystem::path& sys_class) const override;
    std::unique_ptr<DeviceBackend> open_backend(
        const std::optional<DeviceInfo>& device, bool simulate) const override;

    Configuration default_configuration() const override;
    std::vector<std::string> preset_names() const override;
    Profile build_preset(std::string_view preset_name) const override;
    std::vector<int> supported_dpi(const std::optional<DeviceInfo>& device) const override;

private:
    DeviceSpec spec_;
};

std::unique_ptr<IDeviceDriver> make_example_keyboard_driver();

}  // namespace phantom_air::devices
```

In your constructor, populate `spec_`:
- Set `spec_.category = DeviceCategory::Mouse`, `DeviceCategory::Keyboard`, or `DeviceCategory::Gamepad`.
- Populate `spec_.usb_ids` with all wired and 2.4 GHz / Bluetooth VID:PID pairs.
- Populate `spec_.controls` with normalized artwork anchors and capability booleans (`hardware_remappable`, `host_remappable`, `supports_reactive_light`).
- Populate `spec_.lighting` (`ColorDepth::Nib4Bit` vs `ColorDepth::Rgb8Bit`, swatches, and `modes`).
- Populate `spec_.performance` (`has_dpi`, `polling_rates_hz`, or `has_actuation_tuning` / `has_axis_deadzone`).

## Step 2: Register the Driver

Register your factory inside `DeviceRegistry::with_builtin_drivers()` in `src/core/device_registry.cpp`:

```cpp
registry.register_driver(devices::make_example_keyboard_driver());
```

Add `src/devices/<your_device>.cpp` to `phantom_core` in `CMakeLists.txt`.

## Step 3: Add Udev Permissions

Add matching `SUBSYSTEM=="hidraw"` and `SUBSYSTEM=="input"` `MODE="0660", TAG+="uaccess"` entries to `data/60-phantom-air.rules` (or a new `.rules` file).

## Step 4: Add Vector Artwork (Optional for Custom Canvas)

Place an SVG chassis asset under `src/gui/assets/` and list it in `src/gui/resources.qrc` so `spec_.illustration_resource` resolves cleanly.

## Step 5: Write Tests & Verify

Add unit coverage in `tests/test_device_registry.cpp` verifying:
- `DeviceRegistry::builtin().find_driver("<your_id>")` returns non-null.
- `drivers_in(DeviceCategory::<Category>)` includes your device.
- `matches()` accepts your USB VID:PID pair and rejects unrelated devices.
- Run `make test` and confirm zero failures.
