#include <gtest/gtest.h>

#include <algorithm>
#include <memory>

#include "phantom_air/constants.hpp"
#include "phantom_air/device_driver.hpp"

using namespace phantom_air;

namespace {

class StubKeyboardDriver final : public IDeviceDriver {
public:
    StubKeyboardDriver() {
        spec_.id = "stub_tkl_keyboard";
        spec_.vendor_name = "Test";
        spec_.model_name = "TKL Mechanical";
        spec_.category = DeviceCategory::Keyboard;
        spec_.usb_ids = {{0x1234, 0x5678, "USB Wired"}};
        spec_.lighting.color_depth = ColorDepth::Rgb8Bit;
        spec_.performance.has_actuation_tuning = true;
    }
    const DeviceSpec& spec() const override { return spec_; }
    bool matches(const DeviceInfo& info) const override {
        return info.vendor_id == 0x1234 && info.product_id == 0x5678;
    }
    std::vector<DeviceInfo> discover(const std::filesystem::path&) const override { return {}; }
    std::unique_ptr<DeviceBackend> open_backend(
        const std::optional<DeviceInfo>&, bool) const override {
        return std::make_unique<SimulatorDevice>();
    }
    Configuration default_configuration() const override { return Configuration{}; }
    std::vector<std::string> preset_names() const override { return {}; }
    Profile build_preset(std::string_view) const override { return Profile{}; }
    std::vector<int> supported_dpi(const std::optional<DeviceInfo>&) const override { return {}; }

private:
    DeviceSpec spec_;
};

class StubGamepadDriver final : public IDeviceDriver {
public:
    StubGamepadDriver() {
        spec_.id = "stub_pro_gamepad";
        spec_.vendor_name = "Test";
        spec_.model_name = "Pro Controller";
        spec_.category = DeviceCategory::Gamepad;
        spec_.usb_ids = {{0x4321, 0x8765, "Bluetooth / USB"}};
        spec_.lighting.color_depth = ColorDepth::Rgb8Bit;
        spec_.performance.has_axis_deadzone = true;
        spec_.performance.has_trigger_hair = true;
    }
    const DeviceSpec& spec() const override { return spec_; }
    bool matches(const DeviceInfo& info) const override {
        return info.vendor_id == 0x4321 && info.product_id == 0x8765;
    }
    std::vector<DeviceInfo> discover(const std::filesystem::path&) const override { return {}; }
    std::unique_ptr<DeviceBackend> open_backend(
        const std::optional<DeviceInfo>&, bool) const override {
        return std::make_unique<SimulatorDevice>();
    }
    Configuration default_configuration() const override { return Configuration{}; }
    std::vector<std::string> preset_names() const override { return {}; }
    Profile build_preset(std::string_view) const override { return Profile{}; }
    std::vector<int> supported_dpi(const std::optional<DeviceInfo>&) const override { return {}; }

private:
    DeviceSpec spec_;
};

}  // namespace

TEST(DeviceRegistryTest, BuiltinIncludesEvoFoxPhantomAirCapabilities) {
    const auto& registry = DeviceRegistry::builtin();
    const auto* driver = registry.find_driver("evofox_phantom_air");
    ASSERT_NE(driver, nullptr);

    const DeviceSpec& spec = driver->spec();
    EXPECT_EQ(spec.category, DeviceCategory::Mouse);
    EXPECT_EQ(spec.controls.size(), kButtonCount);
    EXPECT_EQ(spec.lighting.color_depth, ColorDepth::Nib4Bit);
    EXPECT_TRUE(spec.lighting.supports_free_rgb_sliders);
    EXPECT_EQ(spec.lighting.palette_swatches.size(), 10u);
    EXPECT_EQ(std::find(spec.lighting.palette_swatches.begin(),
                        spec.lighting.palette_swatches.end(), "#ffffff"),
              spec.lighting.palette_swatches.end());
    EXPECT_EQ(spec.lighting.palette_slots, kUserColorCount);
    EXPECT_FALSE(spec.controls[5].host_remappable);
    EXPECT_TRUE(spec.controls[0].host_remappable);
    ASSERT_TRUE(spec.performance.double_click_ms_range.has_value());
    EXPECT_EQ(*spec.performance.double_click_ms_range,
              (std::pair<int, int>{kDoubleClickMinMs, kDoubleClickMaxMs}));

    // Verify wired & wireless USB PID matching
    DeviceInfo wired{"/dev/hidraw0", "USB Gaming Mouse", kUsbVendorId, kUsbProductId, 1, std::nullopt, false};
    DeviceInfo wired_alt{"/dev/hidraw3", "INSTANT USB GAMING MOUSE", kUsbVendorId, kUsbProductIdWiredAlt, 1, std::nullopt, false};
    DeviceInfo wireless{"/dev/hidraw1", "2.4G Wireless Mouse", kUsbVendorId, 0x1540, 1, std::nullopt, false};
    DeviceInfo other{"/dev/hidraw2", "Generic Keyboard", 0x046D, 0xC31C, 1, std::nullopt, false};
    EXPECT_EQ(registry.find_driver_for(wired), driver);
    EXPECT_EQ(registry.find_driver_for(wired_alt), driver);
    EXPECT_EQ(registry.find_driver_for(wireless), driver);
    EXPECT_EQ(registry.find_driver_for(other), nullptr);

    auto wired_dpi = driver->supported_dpi(wired);
    auto wired_alt_dpi = driver->supported_dpi(wired_alt);
    auto wireless_dpi = driver->supported_dpi(wireless);
    EXPECT_EQ(wired_dpi.front(), 600);
    EXPECT_EQ(wired_alt_dpi.front(), 600);
    EXPECT_EQ(wireless_dpi.front(), 200);
}

TEST(DeviceRegistryTest, SupportsMouseKeyboardAndGamepadExtensibility) {
    DeviceRegistry reg = DeviceRegistry::with_builtin_drivers();
    reg.register_driver(std::make_unique<StubKeyboardDriver>());
    reg.register_driver(std::make_unique<StubGamepadDriver>());

    EXPECT_EQ(reg.drivers_in(DeviceCategory::Mouse).size(), 1u);
    EXPECT_EQ(reg.drivers_in(DeviceCategory::Keyboard).size(), 1u);
    EXPECT_EQ(reg.drivers_in(DeviceCategory::Gamepad).size(), 1u);

    const auto* kbd = reg.find_driver("stub_tkl_keyboard");
    ASSERT_NE(kbd, nullptr);
    EXPECT_TRUE(kbd->spec().performance.has_actuation_tuning);

    const auto* pad = reg.find_driver("stub_pro_gamepad");
    ASSERT_NE(pad, nullptr);
    EXPECT_TRUE(pad->spec().performance.has_axis_deadzone);
    EXPECT_TRUE(pad->spec().performance.has_trigger_hair);

    DeviceInfo kbd_info{"/dev/hidraw8", "Test TKL", 0x1234, 0x5678, 1, std::nullopt, false};
    DeviceInfo pad_info{"/dev/hidraw9", "Test Pad", 0x4321, 0x8765, 1, std::nullopt, false};
    EXPECT_EQ(reg.find_driver_for(kbd_info), kbd);
    EXPECT_EQ(reg.find_driver_for(pad_info), pad);
}
