#include "phantom_air/device_driver.hpp"

#include <algorithm>

#include "phantom_air/devices/evofox_phantom_air.hpp"

namespace phantom_air {

DeviceRegistry DeviceRegistry::with_builtin_drivers() {
    DeviceRegistry reg;
    reg.register_driver(devices::make_evofox_phantom_air_driver());
    // Contributors: register additional Mouse / Keyboard / Gamepad drivers here!
    return reg;
}

const DeviceRegistry& DeviceRegistry::builtin() {
    static const DeviceRegistry instance = with_builtin_drivers();
    return instance;
}

void DeviceRegistry::register_driver(std::unique_ptr<IDeviceDriver> driver) {
    if (!driver) return;
    drivers_.push_back(std::move(driver));
}

std::vector<const IDeviceDriver*> DeviceRegistry::drivers_in(DeviceCategory category) const {
    std::vector<const IDeviceDriver*> out;
    for (const auto& drv : drivers_) {
        if (drv->spec().category == category) {
            out.push_back(drv.get());
        }
    }
    return out;
}

const IDeviceDriver* DeviceRegistry::find_driver(std::string_view id) const {
    for (const auto& drv : drivers_) {
        if (drv->spec().id == id) {
            return drv.get();
        }
    }
    return nullptr;
}

const IDeviceDriver* DeviceRegistry::find_driver_for(const DeviceInfo& info) const {
    for (const auto& drv : drivers_) {
        if (drv->matches(info)) {
            return drv.get();
        }
    }
    return nullptr;
}

std::vector<DiscoveredDeviceEntry> DeviceRegistry::discover_all(
    const std::filesystem::path& sys_class) const {
    std::vector<DiscoveredDeviceEntry> all;
    for (const auto& drv : drivers_) {
        for (auto& dev : drv->discover(sys_class)) {
            all.push_back(DiscoveredDeviceEntry{
                std::move(dev),
                drv->spec().id,
                drv->spec().category,
            });
        }
    }
    return all;
}

}  // namespace phantom_air
