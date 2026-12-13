#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "phantom_air/device.hpp"
#include "phantom_air/device_spec.hpp"
#include "phantom_air/models.hpp"

namespace phantom_air {

struct DiscoveredDeviceEntry {
    DeviceInfo info;
    std::string driver_id;
    DeviceCategory category = DeviceCategory::Mouse;
};

/// Abstract driver interface for every supported mouse, keyboard, or gamepad.
/// New contributors implement this interface + register their driver in DeviceRegistry.
class IDeviceDriver {
public:
    virtual ~IDeviceDriver() = default;

    /// Declarative specification of capabilities, controls, lighting, and performance options.
    virtual const DeviceSpec& spec() const = 0;

    /// Returns true if an enumerated HID interface belongs to this peripheral family.
    virtual bool matches(const DeviceInfo& info) const = 0;

    /// Enumerates physical HID interfaces matching this device under sysfs.
    virtual std::vector<DeviceInfo> discover(
        const std::filesystem::path& sys_class = "/sys/class/hidraw") const = 0;

    /// Opens a real hardware backend or simulator backend for this peripheral.
    virtual std::unique_ptr<DeviceBackend> open_backend(
        const std::optional<DeviceInfo>& device = std::nullopt,
        bool simulate = false) const = 0;

    /// Returns the default multi-profile configuration tailored to this device.
    virtual Configuration default_configuration() const = 0;

    /// Returns built-in named presets (name -> profile) applicable to this device.
    virtual std::vector<std::string> preset_names() const = 0;
    virtual Profile build_preset(std::string_view preset_name) const = 0;

    /// Returns the list of selectable DPI values for the given hardware interface (if applicable).
    virtual std::vector<int> supported_dpi(const std::optional<DeviceInfo>& device = std::nullopt) const = 0;
};

/// Central registry managing built-in and dynamically registered peripheral drivers.
class DeviceRegistry {
public:
    DeviceRegistry() = default;

    static DeviceRegistry with_builtin_drivers();
    static const DeviceRegistry& builtin();

    void register_driver(std::unique_ptr<IDeviceDriver> driver);

    const std::vector<std::unique_ptr<IDeviceDriver>>& drivers() const { return drivers_; }
    std::vector<const IDeviceDriver*> drivers_in(DeviceCategory category) const;

    const IDeviceDriver* find_driver(std::string_view id) const;
    const IDeviceDriver* find_driver_for(const DeviceInfo& info) const;

    std::vector<DiscoveredDeviceEntry> discover_all(
        const std::filesystem::path& sys_class = "/sys/class/hidraw") const;

private:
    std::vector<std::unique_ptr<IDeviceDriver>> drivers_;
};

}  // namespace phantom_air
