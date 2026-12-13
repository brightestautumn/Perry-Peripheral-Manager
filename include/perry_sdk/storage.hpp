#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "perry_sdk/types.hpp"

namespace perry::sdk {

struct ModuleSavedData {
    std::string module_id;
    std::string active_profile_id;
    std::vector<PerryProfile> profiles;
    std::vector<ColorPreset> color_presets;
    std::vector<std::vector<std::string>> custom_palettes;
};

struct PerryBackupBundle {
    int schema_version = 1;
    std::string created_at;
    std::string app_version;
    AppPreferences preferences;
    std::vector<MacroDef> macros;
    std::vector<ModuleSavedData> modules;
};

/// Offline XDG storage manager for Perry app preferences, per-module profiles, presets,
/// macros, runtime logs, and full portable backup/restore bundles.
class PerryStorage {
public:
    explicit PerryStorage(std::string config_root = "");

    const std::string& config_dir() const { return config_dir_; }
    static std::string default_config_dir();
    static std::string default_data_dir();

    // App Preferences
    AppPreferences load_preferences() const;
    void save_preferences(const AppPreferences& prefs) const;

    // Module Enabled/Disabled states
    bool is_module_enabled(const std::string& module_id) const;
    void set_module_enabled(const std::string& module_id, bool enabled) const;

    // Per-module Profiles, Color Presets & Custom Palettes
    ModuleSavedData load_module_data(const std::string& module_id,
                                     DeviceCategory default_category = DeviceCategory::Other,
                                     const nlohmann::json& default_state = nlohmann::json::object()) const;
    void save_module_data(const ModuleSavedData& data) const;

    // Global Device-Agnostic Macros
    std::vector<MacroDef> load_macros() const;
    void save_macros(const std::vector<MacroDef>& macros) const;

    // Import / Export Single Profile
    void export_profile_file(const PerryProfile& profile, const std::string& path) const;
    PerryProfile import_profile_file(const std::string& path) const;

    // Full Offline Backup & Restore
    PerryBackupBundle create_backup_bundle() const;
    void export_backup_file(const std::string& path) const;
    PerryBackupBundle preview_backup_file(const std::string& path) const;
    PerryBackupBundle restore_backup_file(const std::string& path) const;

private:
    std::string config_dir_;

    static void atomic_write_json(const std::string& path, const nlohmann::json& j);
    std::string module_data_path(const std::string& module_id) const;
};

}  // namespace perry::sdk
