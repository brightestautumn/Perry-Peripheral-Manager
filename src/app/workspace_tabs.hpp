#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <vector>

#include "app_controller.hpp"
#include "perry_ui/color_wheel.hpp"
#include "perry_ui/device_canvas.hpp"
#include "perry_ui/widgets.hpp"

class QFormLayout;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTextEdit;
class QVBoxLayout;

namespace perry::app {

// Shared helper to access JSON state fields using flat keys or dotted paths (e.g. "lighting.speed").
const nlohmann::json* json_at_path(const nlohmann::json& root, const std::string& path);
void set_json_at_path(nlohmann::json& root, const std::string& path, const nlohmann::json& value);

class ControlsTab : public QWidget {
    Q_OBJECT
public:
    explicit ControlsTab(AppController* controller, QWidget* parent = nullptr);
    void refresh();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void rebuild_context_panel();
    void update_split_layout();

    AppController* ctrl_;
    QGridLayout* split_grid_ = nullptr;
    QWidget* stage_sheet_ = nullptr;
    QWidget* finish_row_ = nullptr;
    QHBoxLayout* finish_layout_ = nullptr;
    perry::ui::DeviceCanvasWidget* canvas_ = nullptr;
    QWidget* inspector_host_ = nullptr;
    QWidget* presets_sheet_ = nullptr;
    perry::ui::FlowLayout* presets_flow_ = nullptr;
    QWidget* inspector_sheet_ = nullptr;
    QVBoxLayout* inspector_layout_ = nullptr;
    std::string selected_control_id_;
};

class LightingTab : public QWidget {
    Q_OBJECT
public:
    explicit LightingTab(AppController* controller, QWidget* parent = nullptr);
    void refresh();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void update_split_layout();
    void apply_effect(const std::string& effect_id);
    void update_live_readout(const QColor& col);

    AppController* ctrl_;
    QGridLayout* split_grid_ = nullptr;
    QWidget* stage_sheet_ = nullptr;
    QWidget* right_wrap_ = nullptr;
    perry::ui::DeviceCanvasWidget* preview_canvas_ = nullptr;
    perry::ui::MaterialSwitch* enabled_switch_ = nullptr;
    QWidget* zone_bar_ = nullptr;
    QHBoxLayout* zone_bar_layout_ = nullptr;
    std::string active_zone_id_;

    QWidget* effects_wrap_ = nullptr;
    perry::ui::FlowLayout* effects_flow_ = nullptr;
    std::vector<perry::ui::EffectPreviewCard*> effect_cards_;

    perry::ui::PerryColorWheelPanel* wheel_panel_ = nullptr;
    QWidget* dir_row_ = nullptr;
    QPushButton* dir_fwd_btn_ = nullptr;
    QPushButton* dir_rev_btn_ = nullptr;
    perry::ui::MaterialSwitch* sym_switch_ = nullptr;

    QWidget* palette_wrap_ = nullptr;
    perry::ui::CustomPaletteWidget* custom_palette_ = nullptr;
    int active_palette_slot_ = 0;
    std::string active_preset_id_;

    QTimer* anim_timer_ = nullptr;
    QElapsedTimer anim_clock_;
    std::string last_active_effect_id_;
    bool syncing_ = false;
};

class PerformanceTab : public QWidget {
    Q_OBJECT
public:
    explicit PerformanceTab(AppController* controller, QWidget* parent = nullptr);
    void refresh();

public slots:
    void on_telemetry(const perry::sdk::TelemetryFrame& frame);

private:
    AppController* ctrl_;
    QVBoxLayout* sections_layout_ = nullptr;
    std::vector<perry::ui::GamepadDeadzoneWidget*> deadzone_widgets_;
};

class MacrosTab : public QWidget {
    Q_OBJECT
public:
    explicit MacrosTab(AppController* controller, QWidget* parent = nullptr);
    void refresh();
    bool handle_global_event(QObject* obj, QEvent* event);

private:
    void refresh_events_table();
    void toggle_record(bool checked);

    AppController* ctrl_;
    int selected_macro_ = -1;
    bool recording_ = false;
    bool syncing_ = false;
    QElapsedTimer record_timer_;

    QListWidget* macro_list_ = nullptr;
    QLineEdit* name_edit_ = nullptr;
    perry::ui::MaterialDropdown* repeat_dd_ = nullptr;
    QSpinBox* repeat_spin_ = nullptr;
    perry::ui::MaterialDropdown* backend_dd_ = nullptr;
    QPushButton* record_btn_ = nullptr;

    perry::ui::MaterialDropdown* ev_kind_dd_ = nullptr;
    perry::ui::MaterialDropdown* ev_val_dd_ = nullptr;
    QSpinBox* ev_delay_spin_ = nullptr;
    QTableWidget* events_table_ = nullptr;
    perry::ui::MaterialDropdown* assign_input_dd_ = nullptr;
};

class DeviceTab : public QWidget {
    Q_OBJECT
public:
    explicit DeviceTab(AppController* controller, QWidget* parent = nullptr);
    void refresh();

private:
    AppController* ctrl_;
    QLabel* hw_name_lbl_ = nullptr;
    QLabel* hw_vendor_lbl_ = nullptr;
    QLabel* hw_ids_lbl_ = nullptr;
    QLabel* hw_fw_lbl_ = nullptr;
    QLabel* hw_bus_lbl_ = nullptr;

    QLabel* conn_status_lbl_ = nullptr;
    QLabel* conn_transport_lbl_ = nullptr;
    QFormLayout* conn_form_ = nullptr;
    QLabel* conn_battery_lbl_ = nullptr;
    QWidget* conn_battery_row_ = nullptr;
    QLabel* diag_summary_lbl_ = nullptr;

    QLabel* onboard_mem_lbl_ = nullptr;
    QLabel* onboard_profiles_lbl_ = nullptr;
    QLabel* onboard_feats_lbl_ = nullptr;

    QWidget* maint_actions_wrap_ = nullptr;
    perry::ui::FlowLayout* maint_flow_ = nullptr;
    QTextEdit* packet_log_edit_ = nullptr;
};

}  // namespace perry::app
