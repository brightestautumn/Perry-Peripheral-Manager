#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "phantom_air/models.hpp"

namespace phantom_air {

/// High-level hardware category so one codebase can host mice, keyboards, and gamepads.
enum class DeviceCategory {
    Mouse,
    Keyboard,
    Gamepad,
};

constexpr std::string_view to_string(DeviceCategory category) {
    switch (category) {
        case DeviceCategory::Mouse: return "mouse";
        case DeviceCategory::Keyboard: return "keyboard";
        case DeviceCategory::Gamepad: return "gamepad";
    }
    return "mouse";
}

constexpr std::string_view category_display_name(DeviceCategory category) {
    switch (category) {
        case DeviceCategory::Mouse: return "Mouse";
        case DeviceCategory::Keyboard: return "Keyboard";
        case DeviceCategory::Gamepad: return "Gamepad";
    }
    return "Mouse";
}

/// Resolution of hardware color registers (determines swatch grid vs full RGB UI).
enum class ColorDepth {
    None,
    Nib4Bit,  // 4-bit per channel (16 levels per R/G/B, e.g. Instant A825/S203)
    Rgb8Bit,  // Full 24-bit RGB
};

struct UsbIdPair {
    std::uint16_t vendor_id = 0;
    std::uint16_t product_id = 0;
    std::string transport_label;  // e.g. "USB Wired", "2.4 GHz Dongle", "Bluetooth"
};

/// Describes an interactive remappable control (mouse button, keyboard key/zone, gamepad input).
struct ControlInputSpec {
    std::size_t index = 0;
    std::string id;
    std::string label;
    std::string short_label;
    double anchor_x = 0.5;   // Normalized [0..1] X anchor inside preview artwork
    double anchor_y = 0.5;   // Normalized [0..1] Y anchor inside preview artwork
    bool left_side = true;   // Preferred callout wing side
    ButtonBinding default_binding;
    bool hardware_remappable = true;
    bool host_remappable = true;
    bool supports_reactive_light = true;
};

/// Capability bits for a single lighting preset supported by a device.
struct LightingModeCapability {
    LightingMode mode = LightingMode::Off;
    std::string id;
    std::string label;
    bool supports_speed = false;
    bool supports_brightness = false;
    bool supports_primary_color = false;
    bool supports_user_palette = false;
    std::uint8_t direction_mask = 0;  // Bitmask over direction 0..3
    bool supports_symmetry = false;
    bool supports_reactive_controls = false;
    bool supports_custom_editor = false;
};

/// Lighting hardware capabilities advertised by a device driver.
struct LightingCapability {
    bool supported = true;
    ColorDepth color_depth = ColorDepth::Nib4Bit;
    bool supports_free_rgb_sliders = true;
    std::size_t palette_slots = 0;
    std::vector<std::string> palette_swatches;
    std::vector<LightingModeCapability> modes;
};

/// Performance / sensor tuning capabilities advertised by a device driver.
struct PerformanceCapability {
    bool has_dpi = false;
    std::size_t dpi_stage_count = 0;
    std::vector<int> wired_dpi_values;
    std::vector<int> wireless_dpi_values;
    std::vector<int> polling_rates_hz;
    std::optional<std::pair<int, int>> double_click_ms_range;
    std::optional<std::pair<int, int>> rapid_fire_ms_range;
    std::optional<std::pair<int, int>> scroll_speed_range;
    bool has_stage_colors = false;
    bool has_axis_deadzone = false;     // For gamepads
    bool has_trigger_hair = false;      // For analog keyboards / gamepads
    bool has_actuation_tuning = false;  // For hall-effect keyboards
};

/// Full declarative specification for a supported peripheral.
struct DeviceSpec {
    std::string id;
    std::string vendor_name;
    std::string model_name;
    DeviceCategory category = DeviceCategory::Mouse;
    std::string summary;
    std::string illustration_resource;  // QRC or relative SVG artwork path
    std::vector<std::string> finishes;  // e.g. {"white", "red", "black"}
    std::vector<UsbIdPair> usb_ids;
    std::size_t profile_count = 4;
    bool supports_macros = true;
    std::size_t macro_limit = 12;
    std::vector<ControlInputSpec> controls;
    LightingCapability lighting;
    PerformanceCapability performance;
};

}  // namespace phantom_air
