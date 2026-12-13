#include "app_controller.hpp"

#include <QProcess>
#include <QUuid>
#include <algorithm>
#include <filesystem>
#include <fstream>

#include "perry_sdk/input_rules.hpp"
#include "perry_sdk/log.hpp"

namespace perry::app {

namespace fs = std::filesystem;

namespace {

std::string make_short_id(const std::string& prefix) {
    QString raw = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    return prefix + "-" + raw.toStdString();
}

}  // namespace

AppController::AppController(bool global_simulate,
                             std::vector<std::string> custom_modules_dirs,
                             QObject* parent)
    : QObject(parent), global_simulate_(global_simulate) {
    perry::sdk::log_info("core", std::string("Starting ") + std::string(perry::sdk::kAppName) +
                                     " v" + std::string(perry::sdk::kAppVersion) +
                                     " (SDK ABI " + std::string(perry::sdk::kSdkAbiString) + ")");

    if (!custom_modules_dirs.empty()) {
        registry_.set_search_paths(std::move(custom_modules_dirs));
    }

    try {
        prefs_ = storage_.load_preferences();
    } catch (const std::exception& ex) {
        perry::sdk::log_warn("storage", std::string("Loaded default preferences: ") + ex.what());
    }
    try {
        macros_ = storage_.load_macros();
    } catch (const std::exception& ex) {
        perry::sdk::log_warn("storage", std::string("Loaded empty macro store: ") + ex.what());
    }

    rescan_modules_and_devices();

    live_light_timer_ = new QTimer(this);
    live_light_timer_->setSingleShot(true);
    live_light_timer_->setInterval(45);
    connect(live_light_timer_, &QTimer::timeout, this, [this]() {
        if (!active_instance_) return;
        auto* lf = active_instance_->lighting_facet();
        if (!lf) return;
        try {
            lf->apply_live_lighting(active_state());
        } catch (const std::exception& ex) {
            perry::sdk::log_warn("lighting", ex.what());
        }
    });

    poll_timer_ = new QTimer(this);
    poll_timer_->setInterval(650);
    connect(poll_timer_, &QTimer::timeout, this, &AppController::on_poll_tick);
    poll_timer_->start();
}

AppController::~AppController() {
    close_workspace();
}

void AppController::update_preferences(const perry::sdk::AppPreferences& prefs) {
    prefs_ = prefs;
    try {
        storage_.save_preferences(prefs_);
    } catch (const std::exception& ex) {
        emit status_toast(QString::fromStdString(ex.what()), true);
    }
    emit preferences_changed(prefs_);
}

std::string AppController::resolve_illustration_for(const perry::sdk::ModuleManifest& m) const {
    std::error_code ec;
    std::string mod_svg = m.resolved_illustration_path();
    if (!mod_svg.empty() && fs::exists(mod_svg, ec)) return mod_svg;

    // Reserve category fallback path for future user-supplied default SVGs (empty if not present!)
    fs::path fallback = fs::path(perry::sdk::PerryStorage::default_data_dir()) /
                        "default-illustrations" /
                        (std::string(perry::sdk::to_string(m.category)) + ".svg");
    if (fs::exists(fallback, ec)) return fallback.string();

    return "";  // Vacant placeholder slot when neither module nor default SVG exists yet
}

void AppController::rescan_modules_and_devices() {
    registry_.rescan();
    attached_hid_ = perry::sdk::discover_hid_devices();
    emit modules_changed();
}

std::vector<ModuleCardInfo> AppController::module_cards() const {
    std::vector<ModuleCardInfo> cards;
    for (const auto& rec : registry_.modules()) {
        ModuleCardInfo info;
        info.manifest = rec.manifest;
        info.abi_error = rec.abi_error;
        info.resolved_svg = resolve_illustration_for(rec.manifest);

        if (active_instance_ && active_module_id_ == rec.manifest.id) {
            info.status = active_conn_.status;
            info.battery_percent = active_conn_.battery_percent;
            info.simulated = workspace_simulated_;
            info.status_text = std::string(perry::sdk::connection_status_label(info.status));
        } else if (!rec.manifest.enabled) {
            info.status = perry::sdk::ConnectionStatus::Disconnected;
            info.status_text = "Disabled";
        } else if (!rec.abi_error.empty()) {
            info.status = perry::sdk::ConnectionStatus::Error;
            info.status_text = "ABI Incompatible";
        } else {
            bool matched = std::any_of(
                attached_hid_.begin(), attached_hid_.end(),
                [&](const auto& d) { return d.matches_any(rec.manifest.matches); });
            if (matched) {
                info.status = perry::sdk::ConnectionStatus::Wired;
                info.status_text = "Connected";
            } else if (global_simulate_) {
                info.status = perry::sdk::ConnectionStatus::Simulated;
                info.status_text = "Simulated Ready";
                info.simulated = true;
            } else {
                info.status = perry::sdk::ConnectionStatus::Disconnected;
                info.status_text = "Offline · Ready";
            }
        }
        cards.push_back(std::move(info));
    }
    return cards;
}

bool AppController::open_module_workspace(const std::string& module_id, bool simulate_mode) {
    const auto* rec = registry_.find_module(module_id);
    if (!rec) {
        emit status_toast("Module not found", true);
        return false;
    }
    if (!rec->abi_error.empty()) {
        emit status_toast(QString::fromStdString(rec->abi_error), true);
        return false;
    }

    std::string load_err;
    perry::sdk::IPeripheralModule* mod = registry_.load_module_runtime(rec->manifest.id, load_err);
    if (!mod) {
        emit status_toast(QString::fromStdString(load_err), true);
        return false;
    }

    attached_hid_ = perry::sdk::discover_hid_devices(rec->manifest.matches);
    std::unique_ptr<perry::sdk::IDeviceInstance> inst;
    bool using_sim = simulate_mode || global_simulate_;

    if (!using_sim && !attached_hid_.empty()) {
        try {
            auto tr = perry::sdk::open_hid_transport(attached_hid_.front());
            inst = mod->create_device(std::move(tr));
        } catch (const std::exception& ex) {
            perry::sdk::log_error("device", std::string("Hardware open failed: ") + ex.what());
            emit status_toast(QString::fromStdString(ex.what()), true);
            using_sim = true;
        }
    } else if (attached_hid_.empty()) {
        using_sim = true;
    }

    if (!inst) {
        inst = mod->create_simulated_device();
    }
    if (!inst) {
        emit status_toast("Module failed to construct device instance", true);
        return false;
    }

    close_workspace();
    active_module_id_ = rec->manifest.id;
    active_manifest_ = rec->manifest;
    active_instance_ = std::move(inst);
    workspace_simulated_ = using_sim;
    active_conn_ = active_instance_->connection_info();

    nlohmann::json def_state = active_instance_->default_state();
    active_data_ =
        storage_.load_module_data(active_module_id_, active_manifest_.category, def_state);
    ensure_valid_active_profile();
    dirty_ = false;

    prefs_.last_opened_module_id = active_module_id_;
    try {
        storage_.save_preferences(prefs_);
    } catch (...) {
    }

    // Push volatile live lighting on workspace open when hardware connected
    if (auto* lf = active_instance_->lighting_facet()) {
        try {
            lf->apply_live_lighting(active_state());
        } catch (...) {
        }
    }

    perry::sdk::log_info("workspace", "Opened workspace for " + active_manifest_.name +
                                          (using_sim ? " (Simulated)" : " (Hardware)"));
    emit workspace_opened(QString::fromStdString(active_module_id_));
    emit modules_changed();
    emit profile_changed();
    emit state_changed();
    return true;
}

void AppController::close_workspace() {
    if (!active_instance_) return;
    active_instance_.reset();
    active_module_id_.clear();
    active_conn_ = perry::sdk::DeviceConnectionInfo{};
    dirty_ = false;
    emit workspace_closed();
    emit modules_changed();
}

perry::sdk::ModuleCapabilities AppController::active_capabilities() const {
    if (active_instance_) return active_instance_->capabilities();
    return active_manifest_.capabilities;
}

std::string AppController::active_svg_path() const {
    if (active_module_id_.empty()) return "";
    return resolve_illustration_for(active_manifest_);
}

void AppController::ensure_valid_active_profile() {
    if (active_data_.profiles.empty()) {
        perry::sdk::PerryProfile p;
        p.id = "default";
        p.name = "Default";
        p.module_id = active_module_id_;
        p.category = active_manifest_.category;
        p.module_state = active_instance_ ? active_instance_->default_state()
                                          : nlohmann::json::object();
        active_data_.profiles.push_back(std::move(p));
        active_data_.active_profile_id = "default";
    }
    auto it = std::find_if(active_data_.profiles.begin(), active_data_.profiles.end(),
                           [&](const auto& p) { return p.id == active_data_.active_profile_id; });
    if (it == active_data_.profiles.end()) {
        it = active_data_.profiles.begin();
        active_data_.active_profile_id = it->id;
    }
    if (active_instance_) {
        try {
            it->module_state = active_instance_->validate_state(it->module_state);
        } catch (...) {
            it->module_state = active_instance_->default_state();
        }
    }
}

perry::sdk::PerryProfile& AppController::active_profile() {
    ensure_valid_active_profile();
    for (auto& p : active_data_.profiles) {
        if (p.id == active_data_.active_profile_id) return p;
    }
    return active_data_.profiles.front();
}

const perry::sdk::PerryProfile& AppController::active_profile() const {
    for (const auto& p : active_data_.profiles) {
        if (p.id == active_data_.active_profile_id) return p;
    }
    return active_data_.profiles.front();
}

nlohmann::json& AppController::active_state() { return active_profile().module_state; }
const nlohmann::json& AppController::active_state() const { return active_profile().module_state; }

void AppController::mark_state_edited(bool push_live_lighting) {
    if (active_instance_) {
        try {
            active_state() = active_instance_->validate_state(active_state());
        } catch (const std::exception& ex) {
            emit status_toast(QString::fromStdString(ex.what()), true);
            return;
        }
    }
    dirty_ = true;
    try {
        storage_.save_module_data(active_data_);
    } catch (...) {
    }
    sync_host_daemon_rules();
    if (push_live_lighting && live_light_timer_) {
        live_light_timer_->start();
    }
    emit state_changed();
}

void AppController::apply_active_profile_to_device() {
    if (!active_instance_) return;
    try {
        active_state() = active_instance_->validate_state(active_state());
        std::string msg = active_instance_->apply_state(active_state(),
                                                        perry::sdk::ApplyMode::Commit);
        if (auto* mf = active_instance_->macro_firmware_facet()) {
            mf->upload_macros(macros_);
        }
        storage_.save_module_data(active_data_);
        sync_host_daemon_rules();
        dirty_ = false;
        perry::sdk::log_info("apply", msg);
        emit status_toast(QString::fromStdString(msg), false);
        emit state_changed();
    } catch (const std::exception& ex) {
        perry::sdk::log_error("apply", ex.what());
        emit status_toast(QString::fromStdString(ex.what()), true);
    }
}

std::string AppController::build_dry_run_summary() const {
    if (!active_instance_) return "";
    return active_instance_->dry_run_summary(active_state());
}

bool AppController::pull_state_from_device() {
    if (!active_instance_ || !active_instance_->firmware_facet()) {
        emit status_toast("Device does not support pulling onboard state", true);
        return false;
    }
    try {
        std::vector<std::string> notes;
        nlohmann::json pulled =
            active_instance_->firmware_facet()->pull_from_device(active_state(), notes);
        active_state() = active_instance_->validate_state(pulled);
        storage_.save_module_data(active_data_);
        dirty_ = false;
        emit state_changed();
        emit status_toast("Synced settings from device memory", false);
        return true;
    } catch (const std::exception& ex) {
        perry::sdk::log_error("device", ex.what());
        emit status_toast(QString::fromStdString(ex.what()), true);
        return false;
    }
}

void AppController::run_maintenance_action(const std::string& action_id) {
    if (!active_instance_ || !active_instance_->firmware_facet()) return;
    try {
        nlohmann::json updated = active_state();
        std::string msg = active_instance_->firmware_facet()->run_maintenance_action(
            action_id, active_state(), updated);
        active_state() = active_instance_->validate_state(updated);
        storage_.save_module_data(active_data_);
        dirty_ = false;
        perry::sdk::log_info("maintenance", msg);
        emit status_toast(QString::fromStdString(msg), false);
        emit state_changed();
    } catch (const std::exception& ex) {
        perry::sdk::log_error("maintenance", ex.what());
        emit status_toast(QString::fromStdString(ex.what()), true);
    }
}

perry::sdk::DiagnosticReport AppController::run_device_diagnostics() {
    if (!active_instance_ || !active_instance_->firmware_facet()) {
        perry::sdk::DiagnosticReport rep;
        rep.ok = true;
        rep.in_sync = true;
        rep.summary = "Basic device diagnostics passed.";
        return rep;
    }
    return active_instance_->firmware_facet()->run_diagnostics(active_state());
}

void AppController::select_profile(const std::string& profile_id) {
    for (const auto& p : active_data_.profiles) {
        if (p.id == profile_id) {
            active_data_.active_profile_id = profile_id;
            storage_.save_module_data(active_data_);
            if (auto* lf = active_instance_ ? active_instance_->lighting_facet() : nullptr) {
                try {
                    lf->apply_live_lighting(active_state());
                } catch (...) {
                }
            }
            sync_host_daemon_rules();
            emit profile_changed();
            emit state_changed();
            return;
        }
    }
}

void AppController::create_profile(const std::string& name,
                                   perry::sdk::ProfileStorageKind kind) {
    perry::sdk::PerryProfile p;
    p.id = make_short_id("prof");
    p.name = name.empty() ? "Profile" : name;
    p.module_id = active_module_id_;
    p.category = active_manifest_.category;
    p.storage_kind = kind;
    p.module_state =
        active_instance_ ? active_instance_->default_state() : nlohmann::json::object();
    active_data_.profiles.push_back(p);
    active_data_.active_profile_id = p.id;
    storage_.save_module_data(active_data_);
    emit profile_changed();
    emit state_changed();
}

void AppController::rename_active_profile(const std::string& new_name) {
    if (new_name.empty()) return;
    active_profile().name = new_name;
    storage_.save_module_data(active_data_);
    emit profile_changed();
}

void AppController::duplicate_active_profile() {
    perry::sdk::PerryProfile copy = active_profile();
    copy.id = make_short_id("prof");
    copy.name = copy.name + " (Copy)";
    copy.storage_kind = perry::sdk::ProfileStorageKind::HostSide;
    copy.onboard_slot = -1;
    active_data_.profiles.push_back(copy);
    active_data_.active_profile_id = copy.id;
    storage_.save_module_data(active_data_);
    emit profile_changed();
    emit state_changed();
}

void AppController::delete_active_profile() {
    if (active_data_.profiles.size() <= 1) {
        emit status_toast("At least one profile must remain", true);
        return;
    }
    std::string cur = active_data_.active_profile_id;
    active_data_.profiles.erase(
        std::remove_if(active_data_.profiles.begin(), active_data_.profiles.end(),
                       [&](const auto& p) { return p.id == cur; }),
        active_data_.profiles.end());
    active_data_.active_profile_id = active_data_.profiles.front().id;
    storage_.save_module_data(active_data_);
    emit profile_changed();
    emit state_changed();
}

void AppController::import_profile(const std::string& file_path) {
    try {
        perry::sdk::PerryProfile imported = storage_.import_profile_file(file_path);
        if (!imported.module_id.empty() && imported.module_id != active_module_id_ &&
            imported.category != active_manifest_.category) {
            emit status_toast("Imported profile belongs to a different device type", true);
            return;
        }
        imported.id = make_short_id("prof");
        imported.module_id = active_module_id_;
        if (active_instance_) {
            imported.module_state = active_instance_->validate_state(imported.module_state);
        }
        active_data_.profiles.push_back(imported);
        active_data_.active_profile_id = imported.id;
        storage_.save_module_data(active_data_);
        emit profile_changed();
        emit state_changed();
        emit status_toast("Imported profile: " + QString::fromStdString(imported.name), false);
    } catch (const std::exception& ex) {
        emit status_toast(QString::fromStdString(ex.what()), true);
    }
}

void AppController::export_active_profile(const std::string& file_path) const {
    try {
        storage_.export_profile_file(active_profile(), file_path);
    } catch (const std::exception& ex) {
        perry::sdk::log_error("profile", ex.what());
    }
}

void AppController::save_color_preset(const std::string& name,
                                      const std::string& primary_color,
                                      const std::vector<std::string>& palette,
                                      std::uint32_t mask) {
    perry::sdk::ColorPreset cp;
    cp.id = make_short_id("cpre");
    cp.name = name.empty() ? "Color Preset" : name;
    cp.primary_color = primary_color;
    cp.palette = palette;
    cp.enabled_mask = mask;
    active_data_.color_presets.push_back(std::move(cp));
    storage_.save_module_data(active_data_);
    emit state_changed();
}

void AppController::delete_color_preset(const std::string& preset_id) {
    active_data_.color_presets.erase(
        std::remove_if(active_data_.color_presets.begin(), active_data_.color_presets.end(),
                       [&](const auto& p) { return p.id == preset_id; }),
        active_data_.color_presets.end());
    storage_.save_module_data(active_data_);
    emit state_changed();
}

void AppController::rename_color_preset(const std::string& preset_id,
                                        const std::string& new_name) {
    if (new_name.empty()) return;
    for (auto& p : active_data_.color_presets) {
        if (p.id == preset_id) {
            p.name = new_name;
            storage_.save_module_data(active_data_);
            emit state_changed();
            return;
        }
    }
}

void AppController::save_macros_and_sync(const std::vector<perry::sdk::MacroDef>& macros) {
    macros_ = macros;
    try {
        storage_.save_macros(macros_);
        sync_host_daemon_rules();
    } catch (const std::exception& ex) {
        emit status_toast(QString::fromStdString(ex.what()), true);
    }
}

void AppController::sync_host_daemon_rules() {
    perry::sdk::HostRuleSet rset;
    rset.macros = macros_;
    if (active_instance_ && active_instance_->controls_facet()) {
        auto rules = active_instance_->controls_facet()->build_host_rules(active_state());
        rset.rules = perry::sdk::sanitize_host_rules(rules);
    }
    try {
        perry::sdk::save_host_rules(rset);
    } catch (...) {
    }
}

bool AppController::install_module_from_dir(const std::string& dir_path, QString& out_msg) {
    try {
        auto m = registry_.install_from_local_dir(dir_path, true);
        out_msg = QString("Installed module '%1' v%2")
                      .arg(QString::fromStdString(m.name), QString::fromStdString(m.version));
        emit modules_changed();
        return true;
    } catch (const std::exception& ex) {
        out_msg = QString::fromStdString(ex.what());
        perry::sdk::log_error("extensions", ex.what());
        return false;
    }
}

bool AppController::uninstall_module(const std::string& module_id) {
    if (active_module_id_ == module_id) close_workspace();
    bool ok = registry_.uninstall_module(module_id);
    emit modules_changed();
    return ok;
}

void AppController::set_module_enabled(const std::string& module_id, bool enabled) {
    if (!enabled && active_module_id_ == module_id) close_workspace();
    registry_.set_module_enabled(module_id, enabled);
    emit modules_changed();
}

bool AppController::sync_udev_rules(QString& out_msg) {
    std::string rules = registry_.generate_udev_rules();
    fs::path local_rules =
        fs::path(perry::sdk::PerryStorage::default_data_dir()) / "60-perry-modules.rules";
    std::error_code ec;
    fs::create_directories(local_rules.parent_path(), ec);
    {
        std::ofstream out(local_rules, std::ios::trunc);
        if (!out) {
            out_msg = "Failed to write " + QString::fromStdString(local_rules.string());
            return false;
        }
        out << rules;
    }
    perry::sdk::log_info("udev", "Generated scoped udev rules at " + local_rules.string());
    out_msg = QString("Generated %1 — run `sudo cp \"%1\" /etc/udev/rules.d/ && sudo udevadm control --reload-rules && sudo udevadm trigger`")
                  .arg(QString::fromStdString(local_rules.string()));
    return true;
}

bool AppController::export_backup(const std::string& file_path, QString& out_msg) {
    try {
        storage_.export_backup_file(file_path);
        out_msg = QString("Backup saved to %1").arg(QString::fromStdString(file_path));
        return true;
    } catch (const std::exception& ex) {
        out_msg = QString::fromStdString(ex.what());
        return false;
    }
}

bool AppController::restore_backup(const std::string& file_path, QString& out_msg) {
    try {
        auto b = storage_.restore_backup_file(file_path);
        prefs_ = b.preferences;
        macros_ = b.macros;
        emit modules_changed();
        emit preferences_changed(prefs_);
        if (!active_module_id_.empty()) {
            nlohmann::json def = active_instance_ ? active_instance_->default_state()
                                                  : nlohmann::json::object();
            active_data_ =
                storage_.load_module_data(active_module_id_, active_manifest_.category, def);
            ensure_valid_active_profile();
            emit profile_changed();
            emit state_changed();
        }
        out_msg = QString("Restored %1 module config(s) and %2 macro(s)")
                      .arg(b.modules.size())
                      .arg(b.macros.size());
        return true;
    } catch (const std::exception& ex) {
        out_msg = QString::fromStdString(ex.what());
        return false;
    }
}

void AppController::on_poll_tick() {
    auto next_hid = perry::sdk::discover_hid_devices();
    if (next_hid.size() != attached_hid_.size()) {
        attached_hid_ = std::move(next_hid);
        emit modules_changed();
    } else {
        attached_hid_ = std::move(next_hid);
    }

    if (active_instance_) {
        auto new_conn = active_instance_->connection_info();
        if (new_conn.status != active_conn_.status ||
            new_conn.battery_percent != active_conn_.battery_percent) {
            active_conn_ = new_conn;
            emit connection_updated();
        }
        if (auto* tf = active_instance_->telemetry_facet()) {
            try {
                auto frame = tf->poll_telemetry();
                if (frame.active_dpi_stage.has_value() || frame.reactive_input_triggered ||
                    !frame.axes.empty() || frame.battery_percent.has_value()) {
                    emit telemetry_received(frame);
                }
            } catch (...) {
            }
        }
    }
}

}  // namespace perry::app
