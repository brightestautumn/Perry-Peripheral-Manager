#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace phantom_air {

inline constexpr std::string_view kAppId = "io.github.phantomair.Control";
inline constexpr std::string_view kAppName = "Aether";
inline constexpr std::string_view kAppVersion = PHANTOM_AIR_VERSION;

inline constexpr std::uint16_t kUsbVendorId = 0x30FA;
inline constexpr std::uint16_t kUsbProductId = 0x1440;
inline constexpr std::uint16_t kUsbProductIdWiredAlt = 0x1E01;
inline constexpr int kUsbInterface = 1;
inline constexpr std::uint8_t kFeatureReportId = 0x07;
inline constexpr std::size_t kFeatureReportLength = 8;

inline constexpr bool is_wired_product_id(std::uint16_t pid) {
    return pid == kUsbProductId || pid == 0x1441 || pid == 0x1442 ||
           pid == kUsbProductIdWiredAlt;
}

inline constexpr bool is_wireless_product_id(std::uint16_t pid) {
    return pid == 0x1450 || pid == 0x1540 || pid == 0x1040;
}

inline constexpr bool is_supported_product_id(std::uint16_t pid) {
    return is_wired_product_id(pid) || is_wireless_product_id(pid);
}

inline constexpr int kWiredA825MinDpi = 600;
inline constexpr int kWirelessS203MinDpi = 200;
inline constexpr int kMaxDpi = 12800;

inline constexpr std::size_t kProfileCount = 4;
inline constexpr std::size_t kDpiStageCount = 6;
inline constexpr std::size_t kUserColorCount = 7;
inline constexpr std::size_t kButtonCount = 6;
inline constexpr std::size_t kMacroLimit = 12;

// Exact discrete DPI/CPI values supported by the Instant A825 sensor SoC
// (200 to 12,800 DPI across 23 hardware scale codes).
inline constexpr std::array<int, 23> kSupportedDpi = {
    200,  400,  600,  800,  1000, 1200, 1400, 1600,
    1800, 2000, 2400, 3200, 4000, 4800, 5600, 6400,
    7200, 8000, 8800, 9600, 10400, 11200, 12800,
};

inline constexpr std::array<int, 4> kPollingRates = {125, 250, 500, 1000};

inline constexpr std::array<std::string_view, kButtonCount> kButtonNames = {
    "Left button",
    "Right button",
    "Wheel click",
    "Back",
    "Forward",
    "DPI button",
};

inline constexpr std::array<int, kDpiStageCount> kDefaultDpi = {
    600, 1200, 2400, 4800, 7200, 12800,
};

inline constexpr std::array<std::string_view, kDpiStageCount> kDefaultDpiColors = {
    "#0077ff", "#00ffaa", "#ffee00", "#ff5500", "#ff0000", "#7700ff",
};

inline constexpr std::array<std::string_view, kUserColorCount> kDefaultUserColors = {
    "#ffee00", "#0077ff", "#ff0077", "#00ff44", "#ff0000", "#00ffff", "#7700ff",
};

inline constexpr int kDoubleClickMinMs = 8;
inline constexpr int kDoubleClickMaxMs = 300;
inline constexpr int kDefaultDoubleClickMs = 50;
inline constexpr std::uint8_t kDefaultReactButtonMask = 0x3F;

// Exact 10 saturated colors exposed by the official Windows software (skin_selcolor.ini /
// color_normal.jpg), aligned to the 4-bit active-low LED channel steps. White and low-saturation
// pastels are excluded because hardware current-sharing renders them inaccurately.
inline constexpr std::array<std::string_view, 10> kCuratedHardwareSwatches = {
    "#ff0000", "#ff0077", "#7700ff", "#0022ff", "#0077ff",
    "#00ffff", "#00ffaa", "#22ff00", "#ffee00", "#ff5500",
};

inline constexpr std::string_view kServiceName = "Phantom Air Control Virtual Mouse";

}  // namespace phantom_air
