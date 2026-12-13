#pragma once

#include <QMainWindow>
#include <QStringList>

#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "flow_layout.hpp"
#include "hardware_color_picker.hpp"
#include "hid_worker.hpp"
#include "key_remap_popup.hpp"
#include "lighting_card.hpp"
#include "material_widgets.hpp"
#include "mouse_widget.hpp"
#include "phantom_air/constants.hpp"
#include "phantom_air/device.hpp"
#include "phantom_air/device_driver.hpp"
#include "phantom_air/device_spec.hpp"
#include "phantom_air/models.hpp"
#include "theme.hpp"

class QBoxLayout;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTextEdit;
class QTimer;
class QVBoxLayout;

namespace phantom_air::gui {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(bool simulate = false, QWidget* parent = nullptr);
    ~MainWindow() override;

    void select_nav_tab(int index);
    void select_button(int button_index, bool focus_controls_tab = true, bool animate = true);
    void set_preview_lighting_demo(const std::string& kind);
    void set_mouse_finish(MouseFinish finish, bool persist = true);
    void set_app_theme(AppTheme theme, bool persist = true);
    void set_force_offline_demo();

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void connect_device();
    void poll_device();
    void refresh_hardware_state();
    void on_apply_changes();
    void on_dry_run();
    void on_pull_from_device();
    void on_start_button_check();
    void on_repair_buttons();
    void on_force_full_sync();
    void on_baseline_reset();
    void on_toggle_record_macro();
    void flush_live_lighting_sync();
    void flush_live_dpi_sync();

private:
    Profile& active_profile();
    const Profile& active_profile() const;
    std::vector<int> active_dpi_steps() const;
    int clamp_dpi_to_sensor(int dpi) const;
    const LightingModeCapability* find_mode_capability(LightingMode mode) const;
    void select_active_driver(const std::string& driver_id);

    void setup_worker();
    void build_ui();
    QWidget* build_nav_dock();
    QWidget* build_top_header();
    QWidget* build_controls_page();
    QWidget* build_lighting_page();
    QWidget* build_dpi_page();
    QWidget* build_macros_page();
    QWidget* build_device_page();

    void update_responsive_layout();
    void reflow_lighting_grid(int available_width);
    void position_floating_overlay();
    void mark_dirty(bool dirty = true);
    void update_apply_button_state();
    void move_mouse_stage_to(QWidget* host_container);

    void sync_ui_from_config();
    void refresh_theme_dropdown();
    void refresh_preset_pills();
    void refresh_lighting_page();
    void refresh_palette_strip();
    void refresh_dpi_page();
    void refresh_macros_page();
    void refresh_macro_events_table();
    void refresh_device_registry_view();
    void update_connection_ui();

    void apply_preset(PresetKind kind);
    void save_silently();
    void schedule_live_lighting_sync();
    void schedule_live_dpi_sync();
    void schedule_input_service_sync();
    void show_status(const std::string& message, bool is_error = false);

    Configuration config_;
    const IDeviceDriver* active_driver_ = nullptr;
    DeviceSpec active_spec_;
    MouseFinish mouse_finish_ = MouseFinish::White;
    AppTheme app_theme_ = AppTheme::MidnightBlue;
    bool simulate_ = false;
    bool force_offline_ = false;
    bool sim_wireless_ = false;
    SensorModel active_sensor_ = SensorModel::InstantA825Wired;
    DeviceInfo current_device_;
    bool dirty_ = false;
    bool explicit_stage_change_ = false;
    bool refreshing_ui_ = false;
    bool hid_connected_ = false;
    bool hid_simulated_ = false;
    QString connection_error_;
    int selected_button_ = -1;
    int selected_macro_ = -1;
    int focused_dpi_stage_ = 1;
    int selected_palette_slot_ = 0;
    LightingMode last_active_lighting_mode_ = LightingMode::CycleBreathing;

    // Recorder & background probe state
    bool recording_macro_ = false;
    std::chrono::steady_clock::time_point last_record_time_;
    std::atomic<bool> probe_running_{false};
    std::thread probe_thread_;

    QThread* hid_thread_ = nullptr;
    HidWorker* hid_worker_ = nullptr;
    QTimer* poll_timer_ = nullptr;
    QTimer* lighting_anim_timer_ = nullptr;
    QTimer* live_light_sync_timer_ = nullptr;
    QTimer* live_dpi_sync_timer_ = nullptr;
    QTimer* snackbar_timer_ = nullptr;
    std::chrono::steady_clock::time_point lighting_anim_start_;

    // Outer Shell: Centered Floating Pill Sidebar / Bottom Navbar (<720px) + Floating Bottom-Right FAB
    QGridLayout* shell_grid_ = nullptr;
    QWidget* nav_dock_host_ = nullptr;
    QBoxLayout* nav_host_box_ = nullptr;
    NavPillFrame* nav_pill_frame_ = nullptr;
    QWidget* right_host_ = nullptr;
    std::array<NavRailButton*, 5> nav_buttons_{};

    QLabel* page_title_label_ = nullptr;
    QGridLayout* header_grid_ = nullptr;
    QWidget* header_left_ = nullptr;
    QWidget* header_right_ = nullptr;
    MaterialDropdown* theme_dropdown_ = nullptr;
    QLabel* conn_pill_ = nullptr;
    QStackedWidget* workspace_stack_ = nullptr;

    // Bottom-right floating Extended FAB (disabled when !dirty_) + Snackbar
    QPushButton* apply_fab_ = nullptr;
    QFrame* snackbar_pill_ = nullptr;
    QLabel* snackbar_label_ = nullptr;

    // Shared Interactive Device Stage (moves between Controls [static] & Lighting [live])
    QFrame* mouse_stage_ = nullptr;
    QHBoxLayout* finish_bar_layout_ = nullptr;
    QLabel* stage_device_badge_ = nullptr;
    std::vector<std::pair<MouseFinish, QPushButton*>> finish_pills_;
    MouseInteractiveWidget* mouse_widget_ = nullptr;

    // Page 0: Controls (Static Device Preview + Tap-to-Popup Remapping + Presets Strip)
    QWidget* controls_mouse_host_ = nullptr;
    std::vector<std::pair<PresetKind, QPushButton*>> preset_pills_;
    KeyRemapPopup* key_remap_popup_ = nullptr;

    // Page 1: Lighting (Left Live Mouse Preview / Button Response Toggles | Right Modes & Controls)
    QGridLayout* lighting_split_grid_ = nullptr;
    QWidget* lighting_mouse_host_ = nullptr;
    QWidget* lighting_right_pane_ = nullptr;
    QLabel* light_header_title_ = nullptr;
    QLabel* light_header_desc_ = nullptr;
    MaterialSwitch* light_master_switch_ = nullptr;
    QFrame* light_customize_card_ = nullptr;
    QWidget* dpi_stage_colors_section_ = nullptr;
    std::array<QPushButton*, kDpiStageCount> light_dpi_stage_btns_{};
    QWidget* custom_pattern_section_ = nullptr;
    std::array<std::pair<LightingMode, QPushButton*>, 4> custom_pattern_pills_{};
    QWidget* palette_section_ = nullptr;
    std::array<QPushButton*, kUserColorCount> palette_swatch_btns_{};
    std::array<QPushButton*, kUserColorCount> palette_enable_btns_{};
    QWidget* reactive_section_ = nullptr;
    QLabel* reactive_summary_label_ = nullptr;
    QWidget* color_picker_section_ = nullptr;
    HardwareColorPicker* lighting_color_picker_ = nullptr;
    QWidget* lighting_sliders_col_ = nullptr;
    QWidget* brightness_section_ = nullptr;
    TapSeekSlider* brightness_slider_ = nullptr;
    QLabel* brightness_val_label_ = nullptr;
    QWidget* speed_section_ = nullptr;
    TapSeekSlider* light_speed_slider_ = nullptr;
    QLabel* light_speed_val_label_ = nullptr;
    QWidget* direction_section_ = nullptr;
    std::array<QPushButton*, 4> direction_pills_{};
    QWidget* symmetry_section_ = nullptr;
    MaterialSwitch* symmetry_switch_ = nullptr;
    QWidget* lighting_cards_host_ = nullptr;
    QGridLayout* lighting_cards_grid_ = nullptr;
    std::vector<LightingPreviewCard*> lighting_cards_;
    int current_card_cols_ = 3;

    // Page 2: Performance & Sensor (DPI Stages + Discrete Color Picker + Polling & Timing Sliders)
    QLabel* dpi_sensor_label_ = nullptr;
    QWidget* sim_sensor_toggle_wrap_ = nullptr;
    QPushButton* sim_a825_btn_ = nullptr;
    QPushButton* sim_s203_btn_ = nullptr;
    QGridLayout* dpi_split_grid_ = nullptr;
    QWidget* dpi_stages_col_ = nullptr;
    QWidget* dpi_editor_col_ = nullptr;
    std::array<QPushButton*, kDpiStageCount> dpi_stage_rows_{};
    QLabel* dpi_stage_title_ = nullptr;
    QLabel* dpi_stage_value_big_ = nullptr;
    QPushButton* dpi_activate_btn_ = nullptr;
    MaterialSwitch* dpi_stage_enabled_switch_ = nullptr;
    TapSeekSlider* dpi_stage_slider_ = nullptr;
    MaterialDropdown* dpi_stage_dropdown_ = nullptr;
    HardwareColorPicker* dpi_color_picker_ = nullptr;
    QLabel* dpi_stage_led_hint_ = nullptr;
    std::array<QPushButton*, 4> polling_pills_{};
    TapSeekSlider* scroll_slider_ = nullptr;
    QSpinBox* scroll_spin_ = nullptr;
    TapSeekSlider* double_click_slider_ = nullptr;
    QSpinBox* double_click_spin_ = nullptr;
    TapSeekSlider* fire_interval_slider_ = nullptr;
    QSpinBox* fire_interval_spin_ = nullptr;

    // Page 3: Macros
    QGridLayout* macros_grid_ = nullptr;
    QWidget* macros_left_pane_ = nullptr;
    QWidget* macros_right_pane_ = nullptr;
    QStackedWidget* macro_list_stack_ = nullptr;
    QListWidget* macro_list_ = nullptr;
    QStackedWidget* macro_editor_stack_ = nullptr;
    QLineEdit* macro_name_edit_ = nullptr;
    MaterialDropdown* macro_repeat_dropdown_ = nullptr;
    QSpinBox* macro_repeat_count_spin_ = nullptr;
    MaterialDropdown* event_kind_dropdown_ = nullptr;
    MaterialDropdown* event_value_dropdown_ = nullptr;
    QSpinBox* event_delay_spin_ = nullptr;
    QPushButton* record_btn_ = nullptr;
    QTableWidget* macro_events_table_ = nullptr;

    // Page 4: Device & Multi-Device Platform
    QLabel* dev_model_label_ = nullptr;
    QLabel* dev_status_label_ = nullptr;
    QLabel* dev_path_label_ = nullptr;
    QLabel* dev_daemon_label_ = nullptr;
    QLabel* dev_divergence_label_ = nullptr;
    QLabel* dev_registry_label_ = nullptr;
    QLabel* probe_status_label_ = nullptr;
    MaterialSwitch* simulate_switch_ = nullptr;
    MaterialSwitch* packet_log_switch_ = nullptr;
    QFrame* packet_log_sheet_ = nullptr;
    QTextEdit* packet_log_edit_ = nullptr;
};

}  // namespace phantom_air::gui
