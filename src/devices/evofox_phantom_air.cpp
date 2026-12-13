#include "phantom_air/devices/evofox_phantom_air.hpp"

#include <algorithm>
#include <array>

#include "phantom_air/constants.hpp"

namespace phantom_air::devices {

namespace {

std::vector<std::string> curated_4bit_swatches() {
    std::vector<std::string> out;
    out.reserve(kCuratedHardwareSwatches.size());
    for (auto hex : kCuratedHardwareSwatches) {
        out.emplace_back(hex);
    }
    return out;
}

std::vector<LightingModeCapability> build_lighting_modes() {
    return {
        {LightingMode::CycleBreathing, "cycle_breathing", "Cycle Breathing", true, true, false, true, 0x00, false, false, true},
        {LightingMode::SingleStatic, "single_static", "Static Color", false, true, true, false, 0x00, false, false, false},
        {LightingMode::DpiStatic, "dpi_static", "DPI Static", false, true, false, false, 0x00, false, false, false},
        {LightingMode::DpiBreathing, "dpi_breathing", "DPI Breathing", true, true, false, false, 0x00, false, false, false},
        {LightingMode::FlowingWater, "flowing_water", "Flowing Water", true, true, false, true, 0x0F, true, false, true},
        {LightingMode::MonoWater, "mono_water", "Mono Water", true, true, false, true, 0x07, true, false, true},
        {LightingMode::Comet, "comet", "Comet Streak", true, true, false, true, 0x07, true, false, true},
        {LightingMode::Neon, "neon", "Neon", true, true, false, false, 0x03, false, false, false},
        {LightingMode::Ambilight, "ambilight", "Ambilight", true, true, false, false, 0x03, true, false, false},
        {LightingMode::Flicker, "flicker", "Flicker", true, true, false, false, 0x00, false, false, false},
        {LightingMode::StarTrek, "star_trek", "Star Trek", false, true, false, false, 0x00, false, false, false},
        {LightingMode::Ripple, "ripple", "Ripple", true, true, false, false, 0x03, false, false, false},
        {LightingMode::Enraptured, "enraptured", "Enraptured", true, true, false, false, 0x00, false, false, false},
        {LightingMode::Reactive, "reactive", "Button Response", true, true, false, false, 0x00, false, true, false},
        {LightingMode::Off, "off", "LED Off", false, false, false, false, 0x00, false, false, false},
    };
}

}  // namespace

EvoFoxPhantomAirDriver::EvoFoxPhantomAirDriver() {
    spec_.id = "evofox_phantom_air";
    spec_.vendor_name = "EvoFox";
    spec_.model_name = "Phantom Air";
    spec_.category = DeviceCategory::Mouse;
    spec_.summary = "Instant A825 (Wired) / S203 (Wireless) 6-button RGB gaming mouse";
    spec_.illustration_resource = ":/assets/mouse_phantom_air.svg";
    spec_.finishes = {"white", "red", "black"};
    spec_.usb_ids = {
        {kUsbVendorId, kUsbProductId, "USB Wired (A825)"},
        {kUsbVendorId, 0x1441, "USB Wired Variant"},
        {kUsbVendorId, 0x1442, "USB Wired Variant"},
        {kUsbVendorId, kUsbProductIdWiredAlt, "USB Wired Variant (A825)"},
        {kUsbVendorId, 0x1450, "2.4 GHz / S203 Wireless"},
        {kUsbVendorId, 0x1540, "2.4 GHz / S203 Wireless"},
        {kUsbVendorId, 0x1040, "2.4 GHz Receiver"},
    };
    spec_.profile_count = kProfileCount;
    spec_.supports_macros = true;
    spec_.macro_limit = kMacroLimit;

    const auto defaults = default_bindings();
    spec_.controls = {
        {0, "left", "Left Button", "LMB", 0.24, 0.25, true, defaults[0], true, true, true},
        {1, "right", "Right Button", "RMB", 0.76, 0.25, false, defaults[1], true, true, true},
        {2, "middle", "Wheel Click", "MMB", 0.50, 0.24, false, defaults[2], true, true, true},
        {3, "back", "Back Button", "Back", 0.14, 0.54, true, defaults[3], true, true, true},
        {4, "forward", "Forward Button", "Fwd", 0.14, 0.43, true, defaults[4], true, true, true},
        {5, "dpi", "DPI Button", "DPI", 0.50, 0.37, false, defaults[5], true, false, true},
    };

    spec_.lighting = LightingCapability{
        true,
        ColorDepth::Nib4Bit,
        true,
        kUserColorCount,
        curated_4bit_swatches(),
        build_lighting_modes(),
    };

    spec_.performance.has_dpi = true;
    spec_.performance.dpi_stage_count = kDpiStageCount;
    for (int d : kSupportedDpi) {
        if (d >= kWiredA825MinDpi) spec_.performance.wired_dpi_values.push_back(d);
        if (d >= kWirelessS203MinDpi) spec_.performance.wireless_dpi_values.push_back(d);
    }
    spec_.performance.polling_rates_hz.assign(kPollingRates.begin(), kPollingRates.end());
    spec_.performance.double_click_ms_range = std::make_pair(kDoubleClickMinMs, kDoubleClickMaxMs);
    spec_.performance.rapid_fire_ms_range = std::make_pair(10, 1000);
    spec_.performance.scroll_speed_range = std::make_pair(1, 10);
    spec_.performance.has_stage_colors = true;
}

bool EvoFoxPhantomAirDriver::matches(const DeviceInfo& info) const {
    if (info.vendor_id != kUsbVendorId) {
        return false;
    }
    for (const auto& id : spec_.usb_ids) {
        if (info.product_id == id.product_id) {
            return true;
        }
    }
    auto contains = [](std::string_view hay, std::string_view needle) {
        return std::search(hay.begin(), hay.end(), needle.begin(), needle.end(),
                           [](char a, char b) {
                               return std::tolower(static_cast<unsigned char>(a)) ==
                                      std::tolower(static_cast<unsigned char>(b));
                           }) != hay.end();
    };
    return contains(info.name, "Gaming Mouse") || contains(info.name, "Phantom") ||
           contains(info.name, "2.4G") || contains(info.name, "Wireless") ||
           contains(info.name, "S203") || contains(info.name, "A825");
}

std::vector<DeviceInfo> EvoFoxPhantomAirDriver::discover(
    const std::filesystem::path& sys_class) const {
    return discover_devices(sys_class);
}

std::unique_ptr<DeviceBackend> EvoFoxPhantomAirDriver::open_backend(
    const std::optional<DeviceInfo>& device, bool simulate) const {
    if (!simulate) {
        if (device.has_value() && !device->simulated && !device->path.empty() && matches(*device)) {
            return std::make_unique<HidrawDevice>(*device);
        }
        auto found = discover();
        if (!found.empty()) {
            return std::make_unique<HidrawDevice>(found.front());
        }
    }
    return std::make_unique<SimulatorDevice>();
}

Configuration EvoFoxPhantomAirDriver::default_configuration() const {
    Configuration cfg;
    cfg.device_id = spec_.id;
    return cfg;
}

std::vector<std::string> EvoFoxPhantomAirDriver::preset_names() const {
    std::vector<std::string> out;
    for (const auto& preset : builtin_presets()) {
        out.push_back(preset.id);
    }
    return out;
}

Profile EvoFoxPhantomAirDriver::build_preset(std::string_view preset_name) const {
    return make_preset_profile(preset_from_string(preset_name));
}

std::vector<int> EvoFoxPhantomAirDriver::supported_dpi(
    const std::optional<DeviceInfo>& device) const {
    if (device.has_value()) {
        return supported_dpi_for_sensor(detect_sensor_model(*device));
    }
    return spec_.performance.wired_dpi_values;
}

std::unique_ptr<IDeviceDriver> make_evofox_phantom_air_driver() {
    return std::make_unique<EvoFoxPhantomAirDriver>();
}

}  // namespace phantom_air::devices
