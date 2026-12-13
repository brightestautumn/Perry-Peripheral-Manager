#pragma once

#include <memory>

#include "phantom_air/device_driver.hpp"

namespace phantom_air::devices {

/// Driver for the EvoFox Phantom Air series (Wired Instant A825 30fa:1440 and Wireless S203 variants).
class EvoFoxPhantomAirDriver final : public IDeviceDriver {
public:
    EvoFoxPhantomAirDriver();

    const DeviceSpec& spec() const override { return spec_; }
    bool matches(const DeviceInfo& info) const override;
    std::vector<DeviceInfo> discover(
        const std::filesystem::path& sys_class = "/sys/class/hidraw") const override;
    std::unique_ptr<DeviceBackend> open_backend(
        const std::optional<DeviceInfo>& device = std::nullopt,
        bool simulate = false) const override;
    Configuration default_configuration() const override;
    std::vector<std::string> preset_names() const override;
    Profile build_preset(std::string_view preset_name) const override;
    std::vector<int> supported_dpi(
        const std::optional<DeviceInfo>& device = std::nullopt) const override;

private:
    DeviceSpec spec_;
};

std::unique_ptr<IDeviceDriver> make_evofox_phantom_air_driver();

}  // namespace phantom_air::devices
