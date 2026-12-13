#pragma once

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <vector>

#include "app_controller.hpp"
#include "perry_ui/widgets.hpp"
#include "shell_pages.hpp"
#include "workspace_tabs.hpp"

namespace perry::app {

class PerryMainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit PerryMainWindow(AppController* controller, QWidget* parent = nullptr);

    void select_shell_tab(int index);
    void select_workspace_tab_by_id(const QString& tab_id);

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void build_ui();
    QWidget* build_nav_dock();
    QWidget* build_top_bar();

    void rebuild_nav_buttons();
    void refresh_top_bar();
    void refresh_workspace_pages();
    void reposition_overlays();
    void show_toast(const QString& msg, bool is_error);
    void update_responsive_layout();

    AppController* ctrl_;

    QGridLayout* shell_grid_ = nullptr;
    QWidget* nav_dock_host_ = nullptr;
    QVBoxLayout* nav_host_box_ = nullptr;
    perry::ui::NavPillFrame* nav_pill_ = nullptr;
    QVector<perry::ui::NavRailButton*> nav_buttons_;
    std::vector<QString> current_nav_ids_;
    QString last_workspace_tab_id_ = "controls";

    QWidget* right_host_ = nullptr;
    QWidget* top_bar_wrap_ = nullptr;
    QGridLayout* top_bar_grid_ = nullptr;
    QWidget* top_left_wrap_ = nullptr;
    QPushButton* back_home_btn_ = nullptr;
    QLabel* title_label_ = nullptr;
    QWidget* ws_controls_wrap_ = nullptr;
    perry::ui::MaterialDropdown* device_dd_ = nullptr;
    QLabel* status_pill_ = nullptr;
    perry::ui::MaterialDropdown* profile_dd_ = nullptr;
    QPushButton* profile_menu_btn_ = nullptr;
    QPushButton* apply_btn_ = nullptr;

    QStackedWidget* mode_stack_ = nullptr;  // 0 = Shell (Home/Extensions/Settings), 1 = Device Workspace
    QStackedWidget* shell_stack_ = nullptr;
    HomePage* home_page_ = nullptr;
    ExtensionsPage* ext_page_ = nullptr;
    AppSettingsPage* settings_page_ = nullptr;

    QStackedWidget* ws_stack_ = nullptr;
    ControlsTab* controls_tab_ = nullptr;
    LightingTab* lighting_tab_ = nullptr;
    PerformanceTab* perf_tab_ = nullptr;
    MacrosTab* macros_tab_ = nullptr;
    DeviceTab* device_tab_ = nullptr;

    QFrame* toast_pill_ = nullptr;
    QLabel* toast_label_ = nullptr;
    QTimer* toast_timer_ = nullptr;
    bool refreshing_ = false;
};

}  // namespace perry::app
