#pragma once

#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>
#include <QTimer>
#include <memory>
#include <vector>

#include "perry_sdk/facets.hpp"
#include "perry_sdk/module_loader.hpp"
#include "perry_sdk/storage.hpp"
#include "perry_sdk/types.hpp"

namespace perry::app {

struct ModuleCardInfo {
    perry::sdk::ModuleManifest manifest;
    std::string abi_error;
    perry::sdk::ConnectionStatus status = perry::sdk::ConnectionStatus::Disconnected;
    std::string status_text;
    std::optional<int> battery_percent;
    std::string resolved_svg;  // Module illustration or default category SVG; empty = vacant
    bool simulated = false;
};

/// Owns module discovery (zero built-in by default), offline/online storage, runtime
/// IDeviceInstance lifecycle, hotplug polling, host-rule sync, and telemetry polling.
class AppController : public QObject {
    Q_OBJECT
public:
    explicit AppController(bool global_simulate = false,
                           std::vector<std::string> custom_modules_dirs = {},
                           QObject* parent = nullptr);
    ~AppController() override;

    perry::sdk::ModuleRegistry& registry() { return registry_; }
    const perry::sdk::ModuleRegistry& registry() const { return registry_; }
    perry::sdk::PerryStorage& storage() { return storage_; }
    const perry::sdk::PerryStorage& storage() const { return storage_; }
    const perry::sdk::AppPreferences& preferences() const { return prefs_; }

    void update_preferences(const perry::sdk::AppPreferences& prefs);

    void rescan_modules_and_devices();
    std::vector<ModuleCardInfo> module_cards() const;

    // Open a peripheral into the active workspace (hardware if attached, or simulated if requested)
    bool open_module_workspace(const std::string& module_id, bool simulate_mode = false);
    void close_workspace();

    bool has_active_workspace() const { return active_instance_ != nullptr; }
    const std::string& active_module_id() const { return active_module_id_; }
    const perry::sdk::ModuleManifest& active_manifest() const { return active_manifest_; }
    perry::sdk::ModuleCapabilities active_capabilities() const;
    std::string active_svg_path() const;

    perry::sdk::IDeviceInstance* active_instance() { return active_instance_.get(); }
    const perry::sdk::IDeviceInstance* active_instance() const { return active_instance_.get(); }
    const perry::sdk::DeviceConnectionInfo& active_connection() const { return active_conn_; }

    // Global Profiles for active module
    perry::sdk::ModuleSavedData& active_module_data() { return active_data_; }
    const perry::sdk::ModuleSavedData& active_module_data() const { return active_data_; }
    perry::sdk::PerryProfile& active_profile();
    const perry::sdk::PerryProfile& active_profile() const;
    nlohmann::json& active_state();
    const nlohmann::json& active_state() const;

    void mark_state_edited(bool push_live_lighting = false);
    bool is_dirty() const { return dirty_; }
    void apply_active_profile_to_device();
    std::string build_dry_run_summary() const;
    bool pull_state_from_device();
    void run_maintenance_action(const std::string& action_id);
    perry::sdk::DiagnosticReport run_device_diagnostics();

    // Profile CRUD
    void select_profile(const std::string& profile_id);
    void create_profile(const std::string& name, perry::sdk::ProfileStorageKind kind);
    void rename_active_profile(const std::string& new_name);
    void duplicate_active_profile();
    void delete_active_profile();
    void import_profile(const std::string& file_path);
    void export_active_profile(const std::string& file_path) const;

    // Color presets scoped to active module
    void save_color_preset(const std::string& name,
                           const std::string& primary_color,
                           const std::vector<std::string>& palette,
                           std::uint32_t mask);
    void delete_color_preset(const std::string& preset_id);
    void rename_color_preset(const std::string& preset_id, const std::string& new_name);

    // Global Macros (host daemon + optional onboard firmware)
    const std::vector<perry::sdk::MacroDef>& macros() const { return macros_; }
    void save_macros_and_sync(const std::vector<perry::sdk::MacroDef>& macros);

    // Offline Module Install / Uninstall / Enable
    bool install_module_from_dir(const std::string& dir_path, QString& out_msg);
    bool uninstall_module(const std::string& module_id);
    void set_module_enabled(const std::string& module_id, bool enabled);
    bool sync_udev_rules(QString& out_msg);

    // Backup & Restore
    bool export_backup(const std::string& file_path, QString& out_msg);
    bool restore_backup(const std::string& file_path, QString& out_msg);

    std::string resolve_illustration_for(const perry::sdk::ModuleManifest& m) const;

signals:
    void modules_changed();
    void workspace_opened(const QString& module_id);
    void workspace_closed();
    void profile_changed();
    void state_changed();
    void connection_updated();
    void telemetry_received(const perry::sdk::TelemetryFrame& frame);
    void status_toast(const QString& msg, bool is_error);
    void preferences_changed(const perry::sdk::AppPreferences& prefs);

private slots:
    void on_poll_tick();

private:
    void sync_host_daemon_rules();
    void ensure_valid_active_profile();

    bool global_simulate_ = false;
    perry::sdk::PerryStorage storage_;
    perry::sdk::ModuleRegistry registry_;
    perry::sdk::AppPreferences prefs_;
    std::vector<perry::sdk::MacroDef> macros_;

    std::vector<perry::sdk::DiscoveredHidDevice> attached_hid_;

    std::string active_module_id_;
    perry::sdk::ModuleManifest active_manifest_;
    std::unique_ptr<perry::sdk::IDeviceInstance> active_instance_;
    perry::sdk::DeviceConnectionInfo active_conn_;
    perry::sdk::ModuleSavedData active_data_;
    bool dirty_ = false;
    bool workspace_simulated_ = false;

    QTimer* poll_timer_ = nullptr;
    QTimer* live_light_timer_ = nullptr;
};

}  // namespace perry::app
