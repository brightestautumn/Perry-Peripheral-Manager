#include "phantom_air/protocol.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace phantom_air {

namespace {

struct ButtonEntry {
    ActionKind kind;
    std::string_view action;
    std::uint8_t code;
};

constexpr std::array<ButtonEntry, 12> kButtonTable = {{
    {ActionKind::Mouse, "left", 0x21},
    {ActionKind::Mouse, "middle", 0x22},
    {ActionKind::Mouse, "right", 0x23},
    {ActionKind::Mouse, "back", 0x24},
    {ActionKind::Mouse, "forward", 0x25},
    {ActionKind::Dpi, "cycle_up", 0x26},
    {ActionKind::Dpi, "cycle_down", 0x2C},
    {ActionKind::Profile, "next", 0x2D},
    {ActionKind::Lighting, "next", 0x35},
    {ActionKind::Mouse, "double_click", 0x28},
    {ActionKind::Mouse, "rapid_fire", 0x29},
    {ActionKind::Disabled, "disabled", 0x3F},
}};

Packet check_packet(const Packet& packet) {
    if (packet[0] != kFeatureReportId) {
        throw ProtocolError("Invalid feature report ID");
    }
    return packet;
}

}  // namespace

std::optional<std::uint8_t> lookup_button_code(ActionKind kind, std::string_view action) {
    for (const auto& entry : kButtonTable) {
        if (entry.kind == kind && entry.action == action) {
            return entry.code;
        }
    }
    return std::nullopt;
}

std::optional<ButtonBinding> lookup_binding_for_code(std::uint8_t code) {
    for (const auto& entry : kButtonTable) {
        if (entry.code == code) {
            return ButtonBinding{
                entry.kind,
                std::string(entry.action),
                std::string(to_string(entry.kind)) + ":" + std::string(entry.action),
            };
        }
    }
    return std::nullopt;
}

std::uint8_t encode_button(const ButtonBinding& binding) {
    auto code = lookup_button_code(binding.kind, binding.action);
    if (!code.has_value()) {
        throw ProtocolError(binding.label + " requires the Linux input service");
    }
    return *code;
}

int polling_divisor(int rate) {
    switch (rate) {
        case 125: return 7;
        case 250: return 3;
        case 500: return 1;
        case 1000: return 0;
        default: throw ProtocolError("Unsupported polling rate: " + std::to_string(rate));
    }
}

std::optional<int> polling_rate_from_divisor(std::uint8_t divisor) {
    switch (divisor) {
        case 7: return 125;
        case 3: return 250;
        case 1: return 500;
        case 0: return 1000;
        default: return std::nullopt;
    }
}

int dpi_to_scale_index(int dpi) {
    for (std::size_t i = 0; i < kSupportedDpi.size(); ++i) {
        if (kSupportedDpi[i] == dpi) {
            return static_cast<int>(i);
        }
    }
    throw ProtocolError("Unsupported DPI value: " + std::to_string(dpi));
}

std::uint8_t dpi_to_5bit_code(int dpi) {
    int index = dpi_to_scale_index(dpi);
    return static_cast<std::uint8_t>(index + 1 + (index >= 8 ? 1 : 0));
}

std::uint8_t dpi_to_scale_code(int dpi) {
    return static_cast<std::uint8_t>(dpi_to_5bit_code(dpi) & 0x0F);
}

std::uint8_t encode_dpi_high_bits(const Profile& profile) {
    std::uint8_t mask = 0;
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        if ((dpi_to_5bit_code(profile.dpi_stages[i].value) & 0x10) != 0) {
            mask |= static_cast<std::uint8_t>(1U << i);
        }
    }
    return mask;
}

std::optional<int> scale_code_to_dpi_5bit(std::uint8_t code5) {
    for (std::size_t i = 0; i < kSupportedDpi.size(); ++i) {
        std::uint8_t c = static_cast<std::uint8_t>(i + 1 + (i >= 8 ? 1 : 0));
        if (c == code5) {
            return kSupportedDpi[i];
        }
    }
    return std::nullopt;
}

std::optional<int> scale_code_to_dpi(std::uint8_t code) {
    for (std::size_t i = 0; i < kSupportedDpi.size(); ++i) {
        std::uint8_t c = static_cast<std::uint8_t>((i + 1 + (i >= 8 ? 1 : 0)) & 0x0F);
        if (c == code) {
            return kSupportedDpi[i];
        }
    }
    return std::nullopt;
}

bool is_ambiguous_scale_code(std::uint8_t code) {
    int count = 0;
    for (std::size_t i = 0; i < kSupportedDpi.size(); ++i) {
        std::uint8_t c = static_cast<std::uint8_t>((i + 1 + (i >= 8 ? 1 : 0)) & 0x0F);
        if (c == code) {
            ++count;
        }
    }
    return count > 1;
}

std::optional<int> alternative_scale_value(std::uint8_t code, int known_value) {
    for (std::size_t i = 0; i < kSupportedDpi.size(); ++i) {
        std::uint8_t c = static_cast<std::uint8_t>((i + 1 + (i >= 8 ? 1 : 0)) & 0x0F);
        if (c == code && kSupportedDpi[i] != known_value) {
            return kSupportedDpi[i];
        }
    }
    return std::nullopt;
}

bool profile_requires_host(const Profile& profile) {
    if (profile.scroll_speed != 1) {
        return true;
    }
    static constexpr std::array<std::pair<ActionKind, std::string_view>, 5> expected = {{
        {ActionKind::Mouse, "left"},
        {ActionKind::Mouse, "right"},
        {ActionKind::Mouse, "middle"},
        {ActionKind::Mouse, "back"},
        {ActionKind::Mouse, "forward"},
    }};
    for (std::size_t i = 0; i < 5; ++i) {
        if (profile.buttons[i].kind != expected[i].first ||
            profile.buttons[i].action != expected[i].second) {
            return true;
        }
    }
    return false;
}

std::array<std::uint8_t, 3> encode_dpi_values(const Profile& profile) {
    std::array<std::uint8_t, 6> encoded{};
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        encoded[i] = dpi_to_scale_code(profile.dpi_stages[i].value);
    }
    return {{
        static_cast<std::uint8_t>((encoded[0] << 4) | encoded[1]),
        static_cast<std::uint8_t>((encoded[2] << 4) | encoded[3]),
        static_cast<std::uint8_t>((encoded[4] << 4) | encoded[5]),
    }};
}

std::uint8_t encode_enabled_dpi_mask(const Profile& profile) {
    std::uint8_t mask = 0;
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        if (profile.dpi_stages[i].enabled) {
            mask |= static_cast<std::uint8_t>(1U << i);
        }
    }
    if (mask == 0) {
        throw ProtocolError("At least one DPI stage must be enabled");
    }
    return mask;
}

std::string_view fragment_domain(std::uint16_t address) {
    switch (address) {
        case 0x0008: return kDomainButtons;
        case 0x0013:
        case 0x0015: return kDomainDpiValues;
        case 0x0018:
        case 0x0019:
        case 0x001A:
        case 0x001E: return kDomainDpiState;
        case 0x001C:
        case 0x001D:
        case 0x0033:
        case 0x003A:
        case 0x003E:
        case 0x003F: return kDomainLighting;
        case 0x0020:
        case 0x0028:
        case 0x0030: return kDomainStageColors;
        default: return "";
    }
}

std::vector<std::string> all_considered_domains() {
    return {
        std::string(kDomainButtons),
        std::string(kDomainDpiState),
        std::string(kDomainDpiValues),
        std::string(kDomainStageColors),
        std::string(kDomainLighting),
    };
}

MemoryFragments encode_buttons_fragment(const Profile& profile, bool force_physical_buttons) {
    profile.validate();
    std::array<std::uint8_t, kButtonCount> button_codes{};
    const bool use_host = profile_requires_host(profile);
    for (std::size_t i = 0; i < kButtonCount; ++i) {
        if (i < 5 && (force_physical_buttons || use_host)) {
            button_codes[i] = kPhysicalButtonCodes[i];
            continue;
        }
        auto native_code = lookup_button_code(profile.buttons[i].kind, profile.buttons[i].action);
        if (native_code.has_value()) {
            button_codes[i] = *native_code;
        } else {
            if (i == 5) {
                throw ProtocolError(
                    "Keyboard, media, precision, and macro bindings are only "
                    "available on buttons 1–5; the DPI button supports native actions");
            }
            button_codes[i] = kPhysicalButtonCodes[i];
        }
    }
    std::vector<std::uint8_t> ordered(kButtonCount);
    for (std::size_t reg = 0; reg < kButtonCount; ++reg) {
        ordered[reg] = button_codes[kButtonRegisterOrder[reg]];
    }
    return {{0x0008, std::move(ordered)}};
}

MemoryFragments encode_dpi_values_fragment(const Profile& profile) {
    profile.validate();
    auto packed = encode_dpi_values(profile);
    return {
        {0x0013, {encode_dpi_high_bits(profile)}},
        {0x0015, {packed[0], packed[1], packed[2]}},
    };
}

MemoryFragments encode_dpi_state_fragment(const Profile& profile) {
    profile.validate();
    auto dc = static_cast<std::uint16_t>(profile.double_click_ms);
    return {
        {0x0018, {static_cast<std::uint8_t>(0x18 + profile.active_dpi_stage)}},
        {0x0019, {encode_enabled_dpi_mask(profile)}},
        {0x001A, {static_cast<std::uint8_t>(dc & 0xFFU),
                  static_cast<std::uint8_t>((dc >> 8) & 0xFFU)}},
        {0x001E, {static_cast<std::uint8_t>(polling_divisor(profile.polling_rate))}},
    };
}

MemoryFragments encode_stage_colors_fragment(const Profile& profile) {
    profile.validate();
    // Persistent indicator colors span 18 bytes at 0x0020..0x0031 (3 bytes R,G,B per stage):
    // high nibble = quantized active-low user color LED_USER[0..5], low nibble = DPI stage color.
    const auto user_cols = effective_user_colors(profile.lighting);
    std::array<std::uint8_t, 18> seq{};
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        auto [ur, ug, ub] = parse_hex_color(user_cols[i]);
        auto [dr, dg, db] = parse_hex_color(profile.dpi_stages[i].color);
        seq[3 * i + 0] = static_cast<std::uint8_t>(
            (quantized_inverted_nibble(ur) << 4) | quantized_inverted_nibble(dr));
        seq[3 * i + 1] = static_cast<std::uint8_t>(
            (quantized_inverted_nibble(ug) << 4) | quantized_inverted_nibble(dg));
        seq[3 * i + 2] = static_cast<std::uint8_t>(
            (quantized_inverted_nibble(ub) << 4) | quantized_inverted_nibble(db));
    }
    std::vector<std::uint8_t> block20(seq.begin(), seq.begin() + 8);
    std::vector<std::uint8_t> block28(seq.begin() + 8, seq.begin() + 16);
    std::vector<std::uint8_t> block30(seq.begin() + 16, seq.end());
    return {
        {0x0020, std::move(block20)},
        {0x0028, std::move(block28)},
        {0x0030, std::move(block30)},
    };
}

namespace {

std::uint8_t encode_color_mask_byte(const LightingSettings& l, const LightingCode& code) {
    if (code.single_user_color) return 0x81;
    std::uint8_t mask7 = static_cast<std::uint8_t>(l.user_color_mask & 0x7FU);
    if (mask7 == 0) mask7 = 0x7F;
    return static_cast<std::uint8_t>(0x80U | mask7);
}

std::uint8_t encode_mode_speed_byte(const LightingSettings& l, const LightingCode& code) {
    if (l.mode == LightingMode::Off) return 0x97;
    int speed = std::max(0, std::min(5, l.speed));
    return static_cast<std::uint8_t>(code.mode | speed);
}

std::uint8_t encode_direction_zone_byte(const LightingSettings& l) {
    return static_cast<std::uint8_t>(
        (l.symmetry ? 0x40 : 0x00) | ((l.direction & 0x03) << 4) | 0x0B);
}

}  // namespace

MemoryFragments encode_lighting_fragment(const Profile& profile) {
    profile.validate();
    const LightingSettings& l = profile.lighting;
    LightingCode code = lighting_code_for(l.mode);
    const auto user_cols = effective_user_colors(l);
    auto [u6r, u6g, u6b] = parse_hex_color(user_cols[6]);
    int eff_brightness = (l.mode == LightingMode::Off) ? 0 : l.brightness;

    std::uint8_t byte_1c = encode_mode_speed_byte(l, code);
    std::uint8_t byte_1d = encode_color_mask_byte(l, code);
    std::uint8_t byte_33 = code.extended ? 0xBF : 0x3F;
    std::uint8_t byte_3a = encode_direction_zone_byte(l);
    std::uint8_t byte_3e = static_cast<std::uint8_t>(
        (quantized_inverted_nibble(u6r) << 4) | quantized_inverted_nibble(u6g));
    std::uint8_t byte_3f = static_cast<std::uint8_t>(
        (((7 - eff_brightness) & 0x07) << 4) | quantized_inverted_nibble(u6b));

    return {
        {0x001C, {byte_1c, byte_1d}},
        {0x0033, {byte_33}},
        {0x003A, {byte_3a}},
        {0x003E, {byte_3e, byte_3f}},
    };
}

MemoryFragments encode_profile_memory(const Profile& profile, bool include_buttons,
                                      bool force_physical_buttons) {
    MemoryFragments fragments = encode_dpi_values_fragment(profile);
    for (auto& [addr, bytes] : encode_dpi_state_fragment(profile)) {
        fragments.emplace(addr, std::move(bytes));
    }
    for (auto& [addr, bytes] : encode_stage_colors_fragment(profile)) {
        fragments.emplace(addr, std::move(bytes));
    }
    for (auto& [addr, bytes] : encode_lighting_fragment(profile)) {
        fragments.emplace(addr, std::move(bytes));
    }
    if (include_buttons) {
        for (auto& [addr, bytes] : encode_buttons_fragment(profile, force_physical_buttons)) {
            fragments.emplace(addr, std::move(bytes));
        }
    }
    return fragments;
}

std::vector<Packet> encode_memory_finalize() {
    return {
        encode_memory_packet(0x10, 0x0000),
        encode_memory_packet(0x00, 0x0000),
        check_packet(Packet{{kFeatureReportId, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}}),
    };
}

Packet encode_fire_interval(int interval_ms) {
    if (interval_ms < 10 || interval_ms > 1000) {
        throw ProtocolError("Fire interval must be from 10 to 1000 ms");
    }
    return check_packet(Packet{{
        0x07, 0x17,
        static_cast<std::uint8_t>((interval_ms >> 8) & 0xFF),
        static_cast<std::uint8_t>(interval_ms & 0xFF),
        0, 0, 0, 0,
    }});
}

LightingCode lighting_code_for(LightingMode mode) {
    switch (mode) {
        case LightingMode::DpiBreathing: return {0x80, false, false, false, false};
        case LightingMode::CycleBreathing: return {0x90, false, false, false, true};
        case LightingMode::DpiStatic: return {0xA0, false, false, false, false};
        case LightingMode::SingleStatic: return {0xA0, true, false, false, false};
        case LightingMode::FlowingWater: return {0xB0, false, false, false, true};
        case LightingMode::MonoWater: return {0xC0, false, false, false, true};
        case LightingMode::Comet: return {0xD0, false, false, false, true};
        case LightingMode::Neon: return {0xE0, false, false, false, false};
        case LightingMode::Ambilight: return {0xF0, false, false, false, false};
        case LightingMode::Flicker: return {0x80, false, true, false, false};
        case LightingMode::StarTrek: return {0x90, false, true, false, false};
        case LightingMode::Ripple: return {0xA0, false, true, false, false};
        case LightingMode::Enraptured: return {0xB0, false, true, false, false};
        case LightingMode::Reactive: return {0x98, false, false, false, false};
        case LightingMode::SingleBreathing: return {0x90, true, false, true, true};
        case LightingMode::CycleColor: return {0x90, false, false, false, true};
        case LightingMode::Off: return {0x90, false, false, false, false};
    }
    return {0x90, false, false, false, false};
}

std::array<std::string, kUserColorCount> effective_user_colors(const LightingSettings& lighting) {
    std::array<std::string, kUserColorCount> cols{};
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        cols[i] = normalize_hex_color(lighting.user_colors[i]).value_or(lighting.user_colors[i]);
    }
    if (lighting_code_for(lighting.mode).single_user_color) {
        cols[0] = normalize_hex_color(lighting.color).value_or(lighting.color);
    }
    return cols;
}

bool lighting_uses_primary_color(LightingMode mode) {
    if (mode == LightingMode::Off) return false;
    LightingCode code = lighting_code_for(mode);
    return code.supports_color || code.single_user_color;
}

bool lighting_uses_user_palette(LightingMode mode) {
    return mode != LightingMode::Off && lighting_code_for(mode).uses_user_palette;
}

bool stage_colors_hidden(const Profile& profile) {
    return profile.lighting.mode == LightingMode::Off;
}

std::tuple<int, int, int> parse_hex_color(std::string_view color) {
    if (color.size() != 7 || color[0] != '#') {
        throw ProtocolError("Color must use #RRGGBB notation");
    }
    auto hex_byte = [&](std::size_t pos) -> int {
        int value = 0;
        for (std::size_t i = 0; i < 2; ++i) {
            char ch = color[pos + i];
            int digit = -1;
            if (ch >= '0' && ch <= '9') digit = ch - '0';
            else if (ch >= 'a' && ch <= 'f') digit = 10 + (ch - 'a');
            else if (ch >= 'A' && ch <= 'F') digit = 10 + (ch - 'A');
            else throw ProtocolError("Color must use #RRGGBB notation");
            value = (value << 4) | digit;
        }
        return value;
    };
    return {hex_byte(1), hex_byte(3), hex_byte(5)};
}

std::optional<std::string> normalize_hex_color(std::string_view text) {
    auto trim_ws_and_quotes = [](std::string_view s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
        while (!s.empty() && (s.front() == '\'' || s.front() == '"')) s.remove_prefix(1);
        while (!s.empty() && (s.back() == '\'' || s.back() == '"')) s.remove_suffix(1);
        return s;
    };
    std::string_view cleaned = trim_ws_and_quotes(text);
    if (cleaned.size() >= 2 && (cleaned.substr(0, 2) == "0x" || cleaned.substr(0, 2) == "0X")) {
        cleaned.remove_prefix(2);
    }
    if (!cleaned.empty() && cleaned.front() == '#') {
        cleaned.remove_prefix(1);
    }
    std::string expanded;
    if (cleaned.size() == 3) {
        for (char c : cleaned) {
            expanded.push_back(c);
            expanded.push_back(c);
        }
    } else if (cleaned.size() == 6) {
        expanded = std::string(cleaned);
    } else {
        return std::nullopt;
    }
    for (char& c : expanded) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) {
            return std::nullopt;
        }
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return "#" + expanded;
}

std::string rgba_to_hex(double red, double green, double blue) {
    auto clamp_byte = [](double v) -> int {
        double c = std::max(0.0, std::min(1.0, v));
        int scaled = static_cast<int>(std::llround(c * 255.0));
        return std::max(0, std::min(255, scaled));
    };
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x",
                  clamp_byte(red), clamp_byte(green), clamp_byte(blue));
    return std::string(buf);
}

std::uint8_t quantized_inverted_nibble(int channel) {
    if (channel < 0 || channel > 255) {
        throw ProtocolError("RGB channel out of range");
    }
    return static_cast<std::uint8_t>(0x0F - (channel / 16));
}

std::string quantized_midpoint(std::string_view color) {
    auto [red, green, blue] = parse_hex_color(color);
    int r = (15 - quantized_inverted_nibble(red)) * 16 + 8;
    int g = (15 - quantized_inverted_nibble(green)) * 16 + 8;
    int b = (15 - quantized_inverted_nibble(blue)) * 16 + 8;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
    return std::string(buf);
}

std::string quantize_to_4bit_hex(std::string_view color) {
    auto [red, green, blue] = parse_hex_color(color);
    int r = (15 - quantized_inverted_nibble(red)) * 17;
    int g = (15 - quantized_inverted_nibble(green)) * 17;
    int b = (15 - quantized_inverted_nibble(blue)) * 17;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
    return std::string(buf);
}

Packet encode_color(int slot, std::string_view color) {
    if (slot < 0 || slot > 5) {
        throw ProtocolError("Color slot must be from 0 to 5");
    }
    auto [red, green, blue] = parse_hex_color(color);
    auto r = quantized_inverted_nibble(red);
    auto g = quantized_inverted_nibble(green);
    auto b = quantized_inverted_nibble(blue);
    return check_packet(Packet{{
        0x07, 0x14,
        static_cast<std::uint8_t>((slot << 5) | r),
        static_cast<std::uint8_t>((g << 4) | b),
        0, 0, 0, 0,
    }});
}

Packet encode_lighting(const LightingSettings& settings) {
    try {
        settings.validate();
    } catch (const ValidationError& ex) {
        throw ProtocolError(ex.what());
    }
    LightingCode code = lighting_code_for(settings.mode);
    int brightness = (settings.mode == LightingMode::Off) ? 0 : settings.brightness;
    std::uint8_t color_mask = encode_color_mask_byte(settings, code);
    std::uint8_t mode_and_speed = encode_mode_speed_byte(settings, code);
    std::uint8_t direction_and_zone = encode_direction_zone_byte(settings);
    std::uint8_t inverted_brightness = static_cast<std::uint8_t>((7 - brightness) & 0x07);
    return check_packet(Packet{{
        0x07, 0x13,
        color_mask,
        mode_and_speed,
        direction_and_zone,
        inverted_brightness,
        static_cast<std::uint8_t>(code.extended ? 0x80U : 0x00U),
        0x02,
    }});
}

std::vector<Packet> encode_lighting_transaction(
    const LightingSettings& settings,
    const std::array<std::string, kDpiStageCount>& dpi_colors) {
    LightingCode code = lighting_code_for(settings.mode);
    std::vector<Packet> packets;
    packets.reserve(kDpiStageCount + 1);
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        packets.push_back(encode_color(static_cast<int>(i),
                                       code.supports_color ? settings.color : dpi_colors[i]));
    }
    packets.push_back(encode_lighting(settings));
    return packets;
}

Packet encode_button_response_flash(int speed, std::uint8_t color_mask) {
    int safe_speed = std::max(0, std::min(5, speed));
    std::uint8_t mask = static_cast<std::uint8_t>(0x80U | (color_mask & 0x7FU));
    if ((mask & 0x7FU) == 0) mask = 0x81;
    // Live click flash report matching Gaming Mouse 3.0.exe (0x42da72): brief static pulse.
    return check_packet(Packet{{
        0x07, 0x13,
        mask,
        static_cast<std::uint8_t>(0x10U | (safe_speed & 0x07)),
        0x0B,
        0x00,
        0x00,
        0x02,
    }});
}

Packet encode_button_response_restore(int speed) {
    int safe_speed = std::max(0, std::min(5, speed));
    return check_packet(Packet{{
        0x07, 0x13,
        0xFF,
        static_cast<std::uint8_t>(0x98U | (safe_speed & 0x07)),
        0x0B,
        0x00,
        0x00,
        0x02,
    }});
}

Packet encode_memory_packet(int operation, int address, int offset,
                            int value, int last_offset) {
    auto check_byte = [](const char* name, int v) {
        if (v < 0 || v > 0xFF) {
            throw ProtocolError(std::string("Memory ") + name + " must fit in one byte");
        }
    };
    check_byte("operation", operation);
    check_byte("offset", offset);
    check_byte("value", value);
    check_byte("last offset", last_offset);
    if (address < 0 || address > 0xFFFF) {
        throw ProtocolError("Memory address must fit in two bytes");
    }
    return check_packet(Packet{{
        kFeatureReportId, 0x18,
        static_cast<std::uint8_t>(operation),
        static_cast<std::uint8_t>(offset),
        static_cast<std::uint8_t>(address & 0xFF),
        static_cast<std::uint8_t>((address >> 8) & 0xFF),
        static_cast<std::uint8_t>(value),
        static_cast<std::uint8_t>(last_offset),
    }});
}

MemoryReadTransaction encode_memory_read_transaction(int address, int length) {
    if (length < 1 || length > 256) {
        throw ProtocolError("Memory transaction length must be from 1 to 256 bytes");
    }
    int last = length - 1;
    MemoryReadTransaction tx;
    for (int i = 0; i < length; ++i) {
        tx.prepare.push_back(encode_memory_packet(0x03, address, i, 0, last));
    }
    tx.prepare.push_back(encode_memory_packet(0x00, address));
    for (int i = 0; i < length; ++i) {
        tx.reads.push_back(encode_memory_packet(0x05, address, i, 0, last));
    }
    // Windows (0x4286d0) closes a read transaction ONLY with 0x00 idle; sending 0x09 after
    // 0x03(0x00) preparation would commit zeros into EEPROM.
    tx.finish.push_back(encode_memory_packet(0x00, 0x0000));
    return tx;
}

std::vector<Packet> encode_memory_write_transaction(int address, const std::vector<std::uint8_t>& data) {
    if (data.empty() || data.size() > 256) {
        throw ProtocolError("Memory transaction length must be from 1 to 256 bytes");
    }
    int last = static_cast<int>(data.size()) - 1;
    std::vector<Packet> frames;
    frames.reserve(data.size() + 2);
    for (std::size_t i = 0; i < data.size(); ++i) {
        frames.push_back(encode_memory_packet(0x03, address, static_cast<int>(i), data[i], last));
    }
    frames.push_back(encode_memory_packet(0x09, address, 0, 0, last));
    frames.push_back(encode_memory_packet(0x00, address));
    return frames;
}

std::string format_packet(const Packet& packet) {
    std::ostringstream out;
    out << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < packet.size(); ++i) {
        if (i > 0) out << ' ';
        out << std::setw(2) << static_cast<int>(packet[i]);
    }
    return out.str();
}

}  // namespace phantom_air
