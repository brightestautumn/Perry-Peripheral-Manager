#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace perry::sdk {

inline constexpr std::string_view kAppName = "Perry";
inline constexpr std::string_view kAppVersion = "1.0.0";
inline constexpr int kSdkAbiMajor = 1;
inline constexpr int kSdkAbiMinor = 0;
inline constexpr std::string_view kSdkAbiString = "1.0";
inline constexpr std::string_view kGithubCoreUrl = "https://github.com/Perry-Linux/Perry";
inline constexpr std::string_view kGithubModulesUrl = "https://github.com/Perry-Linux/Perry-Modules";
inline constexpr std::string_view kDefaultCatalogUrl =
    "https://raw.githubusercontent.com/Perry-Linux/Perry-Modules/main/index.json";

class PerryError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class ValidationError : public PerryError {
public:
    using PerryError::PerryError;
};

class TransportError : public PerryError {
public:
    using PerryError::PerryError;
};

class ManifestError : public PerryError {
public:
    using PerryError::PerryError;
};

enum class DeviceCategory {
    Mouse,
    Keyboard,
    Gamepad,
    Headset,
    Other,
};

std::string_view to_string(DeviceCategory category);
std::string_view device_category_label(DeviceCategory category);
DeviceCategory device_category_from_string(std::string_view s);

enum class ConnectionStatus {
    Disconnected,
    Connecting,
    Wired,
    Wireless,
    Simulated,
    Error,
};

std::string_view to_string(ConnectionStatus status);
std::string_view connection_status_label(ConnectionStatus status);

enum class ColorRangeKind {
    Monochrome,      // Brightness only, no color wheel
    IndexedPalette,  // Small fixed or module-defined palette (<10, 10, etc.)
    Rgb4Bit,         // 4-bit per channel (4,096 discrete colors)
    Rgb8Bit,         // Full 24-bit RGB (16.7M / 1M+ colors)
};

struct LightingColorRange {
    ColorRangeKind kind = ColorRangeKind::Rgb8Bit;
    int bit_depth = 8;
    int max_distinct_colors = 16777216;
    std::vector<std::string> indexed_stops;  // Optional device-defined fixed palette
    bool supports_wheel = true;
    std::string range_label = "24-bit RGB (16.7M colors)";
};

struct UsbMatchRule {
    std::string bus = "hid";
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    std::optional<std::uint16_t> usage_page;
    std::optional<std::uint16_t> usage;
    std::optional<int> interface_num;

    bool operator==(const UsbMatchRule&) const = default;
};

struct ModuleCapabilities {
    bool controls = false;
    bool lighting = false;
    bool performance = false;
    bool macros = false;
    bool onboard_profiles = false;
    bool battery = false;
    bool firmware_update = false;
    bool telemetry = false;

    bool operator==(const ModuleCapabilities&) const = default;
};

struct ModuleManifest {
    int schema_version = 1;
    std::string id;
    std::string slug;
    std::string name;
    std::string manufacturer;
    std::string description;
    DeviceCategory category = DeviceCategory::Other;
    std::string version = "1.0.0";
    std::string sdk_abi = "1.0";
    std::string entry_library;
    std::string illustration;  // Optional SVG path relative to module root; empty = vacant / category fallback
    bool requires_internet = false;
    std::string homepage;

    std::vector<UsbMatchRule> matches;
    ModuleCapabilities capabilities;
    std::vector<std::string> permissions;

    // Runtime-only discovery fields (not required in manifest.json)
    bool enabled = true;
    std::string install_dir;

    void validate() const;
    bool is_abi_compatible() const;
    std::string resolved_illustration_path() const;
    std::string resolved_entry_library_path() const;
};

ModuleManifest parse_module_manifest(const nlohmann::json& j, const std::string& install_dir = "");
ModuleManifest load_module_manifest_file(const std::string& manifest_path);
nlohmann::json to_json(const ModuleManifest& m);

struct CatalogModuleEntry {
    std::string id;
    std::string slug;
    std::string name;
    std::string manufacturer;
    std::string description;
    DeviceCategory category = DeviceCategory::Other;
    std::string version = "1.0.0";
    std::string sdk_abi = "1.0";
    std::string download_url;
    std::string repo_subpath;  // e.g. Perry-Modules/<device-name>
    bool requires_internet = false;
    ModuleCapabilities capabilities;
    std::vector<std::string> permissions;
};

struct DeviceConnectionInfo {
    ConnectionStatus status = ConnectionStatus::Disconnected;
    std::string transport_name;
    std::string device_path;
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    std::string serial;
    std::string firmware_version;
    std::optional<int> battery_percent;
    bool charging = false;
    int link_quality_pct = -1;
    std::string detail;
};

struct MacroEvent {
    std::string kind = "key_down";  // key_down, key_up, mouse_down, mouse_up, wheel, delay
    std::string value;
    int delay_ms = 20;

    void validate() const;
    bool operator==(const MacroEvent&) const = default;
};

enum class MacroBackend {
    HostDaemon,
    OnboardFirmware,
};

struct MacroDef {
    std::string id;
    std::string name = "Macro";
    std::string repeat = "once";  // once, count, while_pressed, toggle
    int repeat_count = 1;
    MacroBackend backend = MacroBackend::HostDaemon;
    std::vector<MacroEvent> events;

    void validate() const;
    bool operator==(const MacroDef&) const = default;
};

struct ColorPreset {
    std::string id;
    std::string name;
    std::string primary_color = "#0077FF";
    std::vector<std::string> palette;
    std::uint32_t enabled_mask = 0x7F;
    bool builtin = false;

    bool operator==(const ColorPreset&) const = default;
};

enum class ProfileStorageKind {
    HostSide,
    OnboardFirmware,
};

struct PerryProfile {
    std::string id;
    std::string name = "Default";
    std::string module_id;
    DeviceCategory category = DeviceCategory::Other;
    ProfileStorageKind storage_kind = ProfileStorageKind::HostSide;
    int onboard_slot = -1;
    nlohmann::json module_state = nlohmann::json::object();

    bool operator==(const PerryProfile&) const = default;
};

struct AppPreferences {
    std::string theme = "blue";
    std::string density = "comfortable";  // comfortable | compact
    bool animations = true;
    std::string catalog_url = std::string(kDefaultCatalogUrl);
    std::string last_opened_module_id;

    bool operator==(const AppPreferences&) const = default;
};

// Serialize helpers
nlohmann::json to_json(const MacroEvent& e);
MacroEvent macro_event_from_json(const nlohmann::json& j);
nlohmann::json to_json(const MacroDef& m);
MacroDef macro_def_from_json(const nlohmann::json& j);
nlohmann::json to_json(const ColorPreset& p);
ColorPreset color_preset_from_json(const nlohmann::json& j);
nlohmann::json to_json(const PerryProfile& p);
PerryProfile profile_from_json(const nlohmann::json& j);
nlohmann::json to_json(const AppPreferences& prefs);
AppPreferences app_preferences_from_json(const nlohmann::json& j);

bool is_valid_hex_color(std::string_view hex);
std::string normalize_hex_color(std::string_view hex);

}  // namespace perry::sdk
