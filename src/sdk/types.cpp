#include "perry_sdk/types.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace perry::sdk {

namespace fs = std::filesystem;

namespace {

std::uint16_t parse_u16_hex_or_dec(const nlohmann::json& v, std::string_view field_name) {
    if (v.is_number_unsigned() || v.is_number_integer()) {
        int val = v.get<int>();
        if (val < 0 || val > 0xFFFF) {
            throw ManifestError("Out-of-range 16-bit value for " + std::string(field_name));
        }
        return static_cast<std::uint16_t>(val);
    }
    if (v.is_string()) {
        std::string s = v.get<std::string>();
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        if (s.empty()) throw ManifestError("Empty value for " + std::string(field_name));
        int base = 10;
        if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            s = s.substr(2);
            base = 16;
        }
        unsigned int out = 0;
        auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out, base);
        if (ec != std::errc{} || ptr != s.data() + s.size() || out > 0xFFFFU) {
            throw ManifestError("Invalid hex/decimal value for " + std::string(field_name));
        }
        return static_cast<std::uint16_t>(out);
    }
    throw ManifestError("Expected integer or hex string for " + std::string(field_name));
}

bool parse_abi_pair(std::string_view abi, int& out_major, int& out_minor) {
    auto dot = abi.find('.');
    if (dot == std::string_view::npos) return false;
    auto a = abi.substr(0, dot);
    auto b = abi.substr(dot + 1);
    if (a.empty() || b.empty()) return false;
    auto [p1, e1] = std::from_chars(a.data(), a.data() + a.size(), out_major);
    auto [p2, e2] = std::from_chars(b.data(), b.data() + b.size(), out_minor);
    return e1 == std::errc{} && p1 == a.data() + a.size() && e2 == std::errc{} &&
           p2 == b.data() + b.size();
}

}  // namespace

std::string_view to_string(DeviceCategory category) {
    switch (category) {
        case DeviceCategory::Mouse: return "mouse";
        case DeviceCategory::Keyboard: return "keyboard";
        case DeviceCategory::Gamepad: return "gamepad";
        case DeviceCategory::Headset: return "headset";
        case DeviceCategory::Other: return "other";
    }
    return "other";
}

std::string_view device_category_label(DeviceCategory category) {
    switch (category) {
        case DeviceCategory::Mouse: return "Mouse";
        case DeviceCategory::Keyboard: return "Keyboard";
        case DeviceCategory::Gamepad: return "Gamepad";
        case DeviceCategory::Headset: return "Headset";
        case DeviceCategory::Other: return "Peripheral";
    }
    return "Peripheral";
}

DeviceCategory device_category_from_string(std::string_view s) {
    std::string lower;
    lower.reserve(s.size());
    for (char c : s) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (lower == "mouse") return DeviceCategory::Mouse;
    if (lower == "keyboard") return DeviceCategory::Keyboard;
    if (lower == "gamepad" || lower == "controller") return DeviceCategory::Gamepad;
    if (lower == "headset" || lower == "audio") return DeviceCategory::Headset;
    return DeviceCategory::Other;
}

std::string_view to_string(ConnectionStatus status) {
    switch (status) {
        case ConnectionStatus::Disconnected: return "disconnected";
        case ConnectionStatus::Connecting: return "connecting";
        case ConnectionStatus::Wired: return "wired";
        case ConnectionStatus::Wireless: return "wireless";
        case ConnectionStatus::Simulated: return "simulated";
        case ConnectionStatus::Error: return "error";
    }
    return "disconnected";
}

std::string_view connection_status_label(ConnectionStatus status) {
    switch (status) {
        case ConnectionStatus::Disconnected: return "Disconnected";
        case ConnectionStatus::Connecting: return "Connecting";
        case ConnectionStatus::Wired: return "Connected · Wired";
        case ConnectionStatus::Wireless: return "Connected · Wireless";
        case ConnectionStatus::Simulated: return "Simulated";
        case ConnectionStatus::Error: return "Connection Error";
    }
    return "Disconnected";
}

bool is_valid_hex_color(std::string_view hex) {
    if (hex.size() != 7 || hex[0] != '#') return false;
    for (std::size_t i = 1; i < 7; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(hex[i]))) return false;
    }
    return true;
}

std::string normalize_hex_color(std::string_view hex) {
    std::string out(hex);
    if (out.size() == 6 && out[0] != '#') out.insert(out.begin(), '#');
    if (!is_valid_hex_color(out)) throw ValidationError("Invalid hex color: " + std::string(hex));
    for (std::size_t i = 1; i < out.size(); ++i) {
        out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[i])));
    }
    return out;
}

void ModuleManifest::validate() const {
    if (id.empty()) throw ManifestError("Module manifest missing non-empty 'id'");
    if (slug.empty()) throw ManifestError("Module manifest missing non-empty 'slug'");
    if (name.empty()) throw ManifestError("Module manifest missing non-empty 'name'");
    if (version.empty()) throw ManifestError("Module manifest missing 'version'");
    if (sdk_abi.empty()) throw ManifestError("Module manifest missing 'sdk_abi'");
    if (entry_library.empty()) throw ManifestError("Module manifest missing 'entry_library'");
    for (const auto& rule : matches) {
        if (rule.vid == 0 || rule.pid == 0) {
            throw ManifestError("Match rule requires non-zero vid and pid");
        }
    }
}

bool ModuleManifest::is_abi_compatible() const {
    int maj = 0;
    int min = 0;
    if (!parse_abi_pair(sdk_abi, maj, min)) return false;
    return maj == kSdkAbiMajor && min <= kSdkAbiMinor;
}

std::string ModuleManifest::resolved_illustration_path() const {
    if (illustration.empty() || install_dir.empty()) return "";
    fs::path p(illustration);
    if (p.is_absolute()) return p.string();
    return (fs::path(install_dir) / p).string();
}

std::string ModuleManifest::resolved_entry_library_path() const {
    if (entry_library.empty() || install_dir.empty()) return "";
    fs::path p(entry_library);
    if (p.is_absolute()) return p.string();
    return (fs::path(install_dir) / p).string();
}

ModuleManifest parse_module_manifest(const nlohmann::json& j, const std::string& install_dir) {
    if (!j.is_object()) throw ManifestError("Manifest root must be a JSON object");
    ModuleManifest m;
    m.schema_version = j.value("schema_version", 1);
    m.id = j.value("id", "");
    m.slug = j.value("slug", "");
    if (m.slug.empty() && !install_dir.empty()) {
        m.slug = fs::path(install_dir).filename().string();
    }
    m.name = j.value("name", "");
    m.manufacturer = j.value("manufacturer", "");
    m.description = j.value("description", "");
    m.category = device_category_from_string(j.value("category", "other"));
    m.version = j.value("version", "1.0.0");
    m.sdk_abi = j.value("sdk_abi", "1.0");
    m.entry_library = j.value("entry_library", "");
    m.illustration = j.value("illustration", "");
    m.requires_internet = j.value("requires_internet", false);
    m.homepage = j.value("homepage", "");
    m.install_dir = install_dir;

    if (j.contains("matches") && j.at("matches").is_array()) {
        for (const auto& rj : j.at("matches")) {
            UsbMatchRule r;
            r.bus = rj.value("bus", "hid");
            r.vid = parse_u16_hex_or_dec(rj.at("vid"), "vid");
            r.pid = parse_u16_hex_or_dec(rj.at("pid"), "pid");
            if (rj.contains("usage_page") && !rj.at("usage_page").is_null()) {
                r.usage_page = parse_u16_hex_or_dec(rj.at("usage_page"), "usage_page");
            }
            if (rj.contains("usage") && !rj.at("usage").is_null()) {
                r.usage = parse_u16_hex_or_dec(rj.at("usage"), "usage");
            }
            if (rj.contains("interface") && !rj.at("interface").is_null()) {
                r.interface_num = rj.at("interface").get<int>();
            }
            m.matches.push_back(std::move(r));
        }
    }

    if (j.contains("capabilities") && j.at("capabilities").is_object()) {
        const auto& c = j.at("capabilities");
        m.capabilities.controls = c.value("controls", false);
        m.capabilities.lighting = c.value("lighting", false);
        m.capabilities.performance = c.value("performance", false);
        m.capabilities.macros = c.value("macros", false);
        m.capabilities.onboard_profiles = c.value("onboard_profiles", false);
        m.capabilities.battery = c.value("battery", false);
        m.capabilities.firmware_update = c.value("firmware_update", false);
        m.capabilities.telemetry = c.value("telemetry", false);
    }

    if (j.contains("permissions") && j.at("permissions").is_array()) {
        for (const auto& p : j.at("permissions")) {
            if (p.is_string()) m.permissions.push_back(p.get<std::string>());
        }
    }

    m.validate();
    return m;
}

ModuleManifest load_module_manifest_file(const std::string& manifest_path) {
    std::ifstream in(manifest_path);
    if (!in) throw ManifestError("Unable to open manifest: " + manifest_path);
    nlohmann::json j;
    try {
        in >> j;
    } catch (const std::exception& ex) {
        throw ManifestError("Invalid JSON in " + manifest_path + ": " + ex.what());
    }
    return parse_module_manifest(j, fs::path(manifest_path).parent_path().string());
}

nlohmann::json to_json(const ModuleManifest& m) {
    auto hex4 = [](std::uint16_t v) {
        std::ostringstream oss;
        oss << "0x" << std::hex;
        oss.width(4);
        oss.fill('0');
        oss << v;
        return oss.str();
    };
    nlohmann::json matches = nlohmann::json::array();
    for (const auto& r : m.matches) {
        nlohmann::json mj{
            {"bus", r.bus},
            {"vid", hex4(r.vid)},
            {"pid", hex4(r.pid)},
        };
        if (r.usage_page) mj["usage_page"] = hex4(*r.usage_page);
        if (r.usage) mj["usage"] = hex4(*r.usage);
        if (r.interface_num) mj["interface"] = *r.interface_num;
        matches.push_back(std::move(mj));
    }
    return nlohmann::json{
        {"schema_version", m.schema_version},
        {"id", m.id},
        {"slug", m.slug},
        {"name", m.name},
        {"manufacturer", m.manufacturer},
        {"description", m.description},
        {"category", std::string(to_string(m.category))},
        {"version", m.version},
        {"sdk_abi", m.sdk_abi},
        {"entry_library", m.entry_library},
        {"illustration", m.illustration},
        {"requires_internet", m.requires_internet},
        {"homepage", m.homepage},
        {"matches", matches},
        {"capabilities",
         {{"controls", m.capabilities.controls},
          {"lighting", m.capabilities.lighting},
          {"performance", m.capabilities.performance},
          {"macros", m.capabilities.macros},
          {"onboard_profiles", m.capabilities.onboard_profiles},
          {"battery", m.capabilities.battery},
          {"firmware_update", m.capabilities.firmware_update},
          {"telemetry", m.capabilities.telemetry}}},
        {"permissions", m.permissions},
    };
}

void MacroEvent::validate() const {
    if (kind != "key_down" && kind != "key_up" && kind != "mouse_down" && kind != "mouse_up" &&
        kind != "wheel" && kind != "delay") {
        throw ValidationError("Unsupported macro event kind: " + kind);
    }
    if (delay_ms < 0 || delay_ms > 60000) {
        throw ValidationError("Macro event delay must be 0..60000 ms");
    }
}

void MacroDef::validate() const {
    if (name.empty()) throw ValidationError("Macro name cannot be empty");
    if (repeat != "once" && repeat != "count" && repeat != "while_pressed" && repeat != "toggle") {
        throw ValidationError("Invalid macro repeat mode: " + repeat);
    }
    if (repeat_count < 1 || repeat_count > 255) {
        throw ValidationError("Macro repeat count must be 1..255");
    }
    for (const auto& ev : events) ev.validate();
}

nlohmann::json to_json(const MacroEvent& e) {
    return {{"kind", e.kind}, {"value", e.value}, {"delay_ms", e.delay_ms}};
}

MacroEvent macro_event_from_json(const nlohmann::json& j) {
    MacroEvent e;
    e.kind = j.value("kind", "key_down");
    e.value = j.value("value", "");
    e.delay_ms = j.value("delay_ms", 20);
    e.validate();
    return e;
}

nlohmann::json to_json(const MacroDef& m) {
    nlohmann::json evs = nlohmann::json::array();
    for (const auto& e : m.events) evs.push_back(to_json(e));
    return {
        {"id", m.id},
        {"name", m.name},
        {"repeat", m.repeat},
        {"repeat_count", m.repeat_count},
        {"backend", m.backend == MacroBackend::OnboardFirmware ? "onboard" : "host"},
        {"events", std::move(evs)},
    };
}

MacroDef macro_def_from_json(const nlohmann::json& j) {
    MacroDef m;
    m.id = j.value("id", "");
    m.name = j.value("name", "Macro");
    m.repeat = j.value("repeat", "once");
    m.repeat_count = j.value("repeat_count", 1);
    m.backend = j.value("backend", "host") == "onboard" ? MacroBackend::OnboardFirmware
                                                        : MacroBackend::HostDaemon;
    if (j.contains("events") && j.at("events").is_array()) {
        for (const auto& ej : j.at("events")) {
            m.events.push_back(macro_event_from_json(ej));
        }
    }
    m.validate();
    return m;
}

nlohmann::json to_json(const ColorPreset& p) {
    return {
        {"id", p.id},
        {"name", p.name},
        {"primary_color", p.primary_color},
        {"palette", p.palette},
        {"enabled_mask", p.enabled_mask},
        {"builtin", p.builtin},
    };
}

ColorPreset color_preset_from_json(const nlohmann::json& j) {
    ColorPreset p;
    p.id = j.value("id", "");
    p.name = j.value("name", "Preset");
    p.primary_color = j.value("primary_color", "#0077FF");
    if (j.contains("palette") && j.at("palette").is_array()) {
        for (const auto& col : j.at("palette")) {
            if (col.is_string()) p.palette.push_back(col.get<std::string>());
        }
    }
    p.enabled_mask = j.value("enabled_mask", 0x7FU);
    p.builtin = j.value("builtin", false);
    return p;
}

nlohmann::json to_json(const PerryProfile& p) {
    return {
        {"id", p.id},
        {"name", p.name},
        {"module_id", p.module_id},
        {"category", std::string(to_string(p.category))},
        {"storage_kind", p.storage_kind == ProfileStorageKind::OnboardFirmware ? "onboard" : "host"},
        {"onboard_slot", p.onboard_slot},
        {"module_state", p.module_state},
    };
}

PerryProfile profile_from_json(const nlohmann::json& j) {
    PerryProfile p;
    p.id = j.value("id", "default");
    p.name = j.value("name", "Default");
    p.module_id = j.value("module_id", "");
    p.category = device_category_from_string(j.value("category", "other"));
    p.storage_kind = j.value("storage_kind", "host") == "onboard"
                         ? ProfileStorageKind::OnboardFirmware
                         : ProfileStorageKind::HostSide;
    p.onboard_slot = j.value("onboard_slot", -1);
    p.module_state = j.value("module_state", nlohmann::json::object());
    return p;
}

nlohmann::json to_json(const AppPreferences& prefs) {
    return {
        {"theme", prefs.theme},
        {"density", prefs.density},
        {"animations", prefs.animations},
        {"catalog_url", prefs.catalog_url},
        {"last_opened_module_id", prefs.last_opened_module_id},
    };
}

AppPreferences app_preferences_from_json(const nlohmann::json& j) {
    AppPreferences p;
    p.theme = j.value("theme", "blue");
    p.density = j.value("density", "comfortable");
    p.animations = j.value("animations", true);
    p.catalog_url = j.value("catalog_url", std::string(kDefaultCatalogUrl));
    p.last_opened_module_id = j.value("last_opened_module_id", "");
    return p;
}

}  // namespace perry::sdk
