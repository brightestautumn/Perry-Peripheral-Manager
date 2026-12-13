#include "perry_sdk/storage.hpp"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

#include "perry_sdk/log.hpp"

namespace perry::sdk {

namespace fs = std::filesystem;

namespace {

std::string sanitize_filename(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (char c : in) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "module" : out;
}

std::string iso_timestamp_now() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&tt, &tm);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S");
    return oss.str();
}

nlohmann::json read_json_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw PerryError("Unable to open file: " + path);
    nlohmann::json j;
    in >> j;
    return j;
}

nlohmann::json module_data_to_json(const ModuleSavedData& d) {
    nlohmann::json profs = nlohmann::json::array();
    for (const auto& p : d.profiles) profs.push_back(to_json(p));
    nlohmann::json presets = nlohmann::json::array();
    for (const auto& cp : d.color_presets) presets.push_back(to_json(cp));
    return {
        {"schema_version", 1},
        {"module_id", d.module_id},
        {"active_profile_id", d.active_profile_id},
        {"profiles", std::move(profs)},
        {"color_presets", std::move(presets)},
        {"custom_palettes", d.custom_palettes},
    };
}

ModuleSavedData module_data_from_json(const nlohmann::json& j) {
    ModuleSavedData d;
    d.module_id = j.value("module_id", "");
    d.active_profile_id = j.value("active_profile_id", "");
    if (j.contains("profiles") && j.at("profiles").is_array()) {
        for (const auto& pj : j.at("profiles")) d.profiles.push_back(profile_from_json(pj));
    }
    if (j.contains("color_presets") && j.at("color_presets").is_array()) {
        for (const auto& cj : j.at("color_presets")) {
            d.color_presets.push_back(color_preset_from_json(cj));
        }
    }
    if (j.contains("custom_palettes") && j.at("custom_palettes").is_array()) {
        for (const auto& arr : j.at("custom_palettes")) {
            if (!arr.is_array()) continue;
            std::vector<std::string> pal;
            for (const auto& s : arr) {
                if (s.is_string()) pal.push_back(s.get<std::string>());
            }
            d.custom_palettes.push_back(std::move(pal));
        }
    }
    return d;
}

}  // namespace

std::string PerryStorage::default_config_dir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return (fs::path(xdg) / "perry").string();
    }
    const char* home = std::getenv("HOME");
    return (fs::path(home ? home : "/tmp") / ".config" / "perry").string();
}

std::string PerryStorage::default_data_dir() {
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return (fs::path(xdg) / "perry").string();
    }
    const char* home = std::getenv("HOME");
    return (fs::path(home ? home : "/tmp") / ".local" / "share" / "perry").string();
}

PerryStorage::PerryStorage(std::string config_root)
    : config_dir_(config_root.empty() ? default_config_dir() : std::move(config_root)) {}

void PerryStorage::atomic_write_json(const std::string& path, const nlohmann::json& j) {
    fs::path p(path);
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) throw PerryError("Failed opening " + tmp.string() + " for write");
        out << j.dump(2) << '\n';
        if (!out.good()) throw PerryError("Failed writing " + tmp.string());
    }
    fs::rename(tmp, p);
}

AppPreferences PerryStorage::load_preferences() const {
    fs::path p = fs::path(config_dir_) / "preferences.json";
    if (!fs::exists(p)) return AppPreferences{};
    return app_preferences_from_json(read_json_file(p.string()));
}

void PerryStorage::save_preferences(const AppPreferences& prefs) const {
    atomic_write_json((fs::path(config_dir_) / "preferences.json").string(), to_json(prefs));
}

bool PerryStorage::is_module_enabled(const std::string& module_id) const {
    fs::path p = fs::path(config_dir_) / "module-states.json";
    if (!fs::exists(p)) return true;
    try {
        auto j = read_json_file(p.string());
        if (j.is_object() && j.contains(module_id) && j.at(module_id).is_boolean()) {
            return j.at(module_id).get<bool>();
        }
    } catch (...) {
    }
    return true;
}

void PerryStorage::set_module_enabled(const std::string& module_id, bool enabled) const {
    fs::path p = fs::path(config_dir_) / "module-states.json";
    nlohmann::json j = nlohmann::json::object();
    if (fs::exists(p)) {
        try {
            j = read_json_file(p.string());
            if (!j.is_object()) j = nlohmann::json::object();
        } catch (...) {
            j = nlohmann::json::object();
        }
    }
    j[module_id] = enabled;
    atomic_write_json(p.string(), j);
}

std::string PerryStorage::module_data_path(const std::string& module_id) const {
    return (fs::path(config_dir_) / "modules" / (sanitize_filename(module_id) + ".json")).string();
}

ModuleSavedData PerryStorage::load_module_data(const std::string& module_id,
                                                DeviceCategory default_category,
                                                const nlohmann::json& default_state) const {
    std::string p = module_data_path(module_id);
    if (fs::exists(p)) {
        ModuleSavedData d = module_data_from_json(read_json_file(p));
        d.module_id = module_id;
        if (!d.profiles.empty()) {
            if (d.active_profile_id.empty()) d.active_profile_id = d.profiles.front().id;
            return d;
        }
    }

    ModuleSavedData fresh;
    fresh.module_id = module_id;
    PerryProfile def;
    def.id = "default";
    def.name = "Default";
    def.module_id = module_id;
    def.category = default_category;
    def.storage_kind = ProfileStorageKind::HostSide;
    def.module_state = default_state;
    fresh.active_profile_id = def.id;
    fresh.profiles.push_back(std::move(def));
    return fresh;
}

void PerryStorage::save_module_data(const ModuleSavedData& data) const {
    atomic_write_json(module_data_path(data.module_id), module_data_to_json(data));
}

std::vector<MacroDef> PerryStorage::load_macros() const {
    fs::path p = fs::path(config_dir_) / "macros.json";
    if (!fs::exists(p)) return {};
    nlohmann::json j = read_json_file(p.string());
    std::vector<MacroDef> out;
    if (j.is_array()) {
        for (const auto& mj : j) out.push_back(macro_def_from_json(mj));
    }
    return out;
}

void PerryStorage::save_macros(const std::vector<MacroDef>& macros) const {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& m : macros) arr.push_back(to_json(m));
    atomic_write_json((fs::path(config_dir_) / "macros.json").string(), arr);
}

void PerryStorage::export_profile_file(const PerryProfile& profile, const std::string& path) const {
    atomic_write_json(path, to_json(profile));
}

PerryProfile PerryStorage::import_profile_file(const std::string& path) const {
    return profile_from_json(read_json_file(path));
}

PerryBackupBundle PerryStorage::create_backup_bundle() const {
    PerryBackupBundle bundle;
    bundle.schema_version = 1;
    bundle.created_at = iso_timestamp_now();
    bundle.app_version = std::string(kAppVersion);
    try {
        bundle.preferences = load_preferences();
    } catch (...) {
    }
    try {
        bundle.macros = load_macros();
    } catch (...) {
    }

    fs::path mod_dir = fs::path(config_dir_) / "modules";
    std::error_code ec;
    if (fs::exists(mod_dir, ec) && fs::is_directory(mod_dir, ec)) {
        for (const auto& entry : fs::directory_iterator(mod_dir, ec)) {
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") continue;
            try {
                bundle.modules.push_back(module_data_from_json(read_json_file(entry.path().string())));
            } catch (...) {
            }
        }
    }
    return bundle;
}

void PerryStorage::export_backup_file(const std::string& path) const {
    auto b = create_backup_bundle();
    nlohmann::json mods = nlohmann::json::array();
    for (const auto& m : b.modules) mods.push_back(module_data_to_json(m));
    nlohmann::json macs = nlohmann::json::array();
    for (const auto& mc : b.macros) macs.push_back(to_json(mc));

    nlohmann::json j{
        {"schema_version", b.schema_version},
        {"bundle_kind", "perry-settings-backup"},
        {"created_at", b.created_at},
        {"app_version", b.app_version},
        {"preferences", to_json(b.preferences)},
        {"macros", std::move(macs)},
        {"modules", std::move(mods)},
    };
    atomic_write_json(path, j);
    log_info("backup", "Exported offline backup (" + std::to_string(b.modules.size()) +
                           " module configs) -> " + path);
}

PerryBackupBundle PerryStorage::preview_backup_file(const std::string& path) const {
    nlohmann::json j = read_json_file(path);
    if (j.value("bundle_kind", "") != "perry-settings-backup") {
        throw ValidationError("Not a valid Perry settings backup archive");
    }
    PerryBackupBundle b;
    b.schema_version = j.value("schema_version", 1);
    b.created_at = j.value("created_at", "");
    b.app_version = j.value("app_version", "");
    if (j.contains("preferences")) b.preferences = app_preferences_from_json(j.at("preferences"));
    if (j.contains("macros") && j.at("macros").is_array()) {
        for (const auto& mj : j.at("macros")) b.macros.push_back(macro_def_from_json(mj));
    }
    if (j.contains("modules") && j.at("modules").is_array()) {
        for (const auto& modj : j.at("modules")) b.modules.push_back(module_data_from_json(modj));
    }
    return b;
}

PerryBackupBundle PerryStorage::restore_backup_file(const std::string& path) const {
    PerryBackupBundle b = preview_backup_file(path);
    save_preferences(b.preferences);
    save_macros(b.macros);
    for (const auto& mod : b.modules) {
        if (!mod.module_id.empty()) save_module_data(mod);
    }
    log_info("backup", "Restored offline backup from " + path + " (" +
                           std::to_string(b.modules.size()) + " modules, " +
                           std::to_string(b.macros.size()) + " macros)");
    return b;
}

}  // namespace perry::sdk
