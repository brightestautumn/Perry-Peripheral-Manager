#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "phantom_air/constants.hpp"
#include "phantom_air/models.hpp"

namespace phantom_air {

class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

using Packet = std::array<std::uint8_t, kFeatureReportLength>;

inline constexpr std::array<std::uint8_t, 6> kPhysicalButtonCodes = {
    0x21, 0x23, 0x22, 0x24, 0x25, 0x26,
};
inline constexpr std::array<std::size_t, 6> kButtonRegisterOrder = {
    0, 2, 1, 3, 4, 5,
};

inline constexpr std::string_view kDomainButtons = "buttons";
inline constexpr std::string_view kDomainDpiValues = "dpi values";
inline constexpr std::string_view kDomainDpiState = "dpi state";
inline constexpr std::string_view kDomainStageColors = "stage colors";
inline constexpr std::string_view kDomainLighting = "lighting";

struct LightingCode {
    std::uint8_t mode = 0;
    bool supports_color = false;
    bool extended = false;
    bool single_user_color = false;
    bool uses_user_palette = false;
};

std::optional<std::uint8_t> lookup_button_code(ActionKind kind, std::string_view action);
std::optional<ButtonBinding> lookup_binding_for_code(std::uint8_t code);
std::uint8_t encode_button(const ButtonBinding& binding);

int polling_divisor(int rate);
std::optional<int> polling_rate_from_divisor(std::uint8_t divisor);

int dpi_to_scale_index(int dpi);
std::uint8_t dpi_to_5bit_code(int dpi);
std::uint8_t dpi_to_scale_code(int dpi);
std::uint8_t encode_dpi_high_bits(const Profile& profile);
std::optional<int> scale_code_to_dpi_5bit(std::uint8_t code5);
std::optional<int> scale_code_to_dpi(std::uint8_t code);
bool is_ambiguous_scale_code(std::uint8_t code);
std::optional<int> alternative_scale_value(std::uint8_t code, int known_value);

bool profile_requires_host(const Profile& profile);

std::array<std::uint8_t, 3> encode_dpi_values(const Profile& profile);
std::uint8_t encode_enabled_dpi_mask(const Profile& profile);

std::string_view fragment_domain(std::uint16_t address);
std::vector<std::string> all_considered_domains();

using MemoryFragments = std::map<std::uint16_t, std::vector<std::uint8_t>>;

MemoryFragments encode_buttons_fragment(const Profile& profile, bool force_physical_buttons = false);
MemoryFragments encode_dpi_values_fragment(const Profile& profile);
MemoryFragments encode_dpi_state_fragment(const Profile& profile);
MemoryFragments encode_stage_colors_fragment(const Profile& profile);
MemoryFragments encode_lighting_fragment(const Profile& profile);
MemoryFragments encode_profile_memory(const Profile& profile, bool include_buttons = true,
                                      bool force_physical_buttons = false);

std::vector<Packet> encode_memory_finalize();
Packet encode_fire_interval(int interval_ms);

LightingCode lighting_code_for(LightingMode mode);
std::array<std::string, kUserColorCount> effective_user_colors(const LightingSettings& lighting);
bool lighting_uses_primary_color(LightingMode mode);
bool lighting_uses_user_palette(LightingMode mode);
bool stage_colors_hidden(const Profile& profile);

std::tuple<int, int, int> parse_hex_color(std::string_view color);
std::optional<std::string> normalize_hex_color(std::string_view text);
std::string rgba_to_hex(double red, double green, double blue);
std::uint8_t quantized_inverted_nibble(int channel);
std::string quantized_midpoint(std::string_view color);
std::string quantize_to_4bit_hex(std::string_view color);

Packet encode_color(int slot, std::string_view color);
Packet encode_lighting(const LightingSettings& settings);
std::vector<Packet> encode_lighting_transaction(
    const LightingSettings& settings,
    const std::array<std::string, kDpiStageCount>& dpi_colors);
Packet encode_button_response_flash(int speed, std::uint8_t color_mask = 0x81);
Packet encode_button_response_restore(int speed);

Packet encode_memory_packet(int operation, int address, int offset = 0,
                            int value = 0, int last_offset = 0);

struct MemoryReadTransaction {
    std::vector<Packet> prepare;
    std::vector<Packet> reads;
    std::vector<Packet> finish;
};

MemoryReadTransaction encode_memory_read_transaction(int address, int length);
std::vector<Packet> encode_memory_write_transaction(int address, const std::vector<std::uint8_t>& data);

std::string format_packet(const Packet& packet);

}  // namespace phantom_air
