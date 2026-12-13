#pragma once

#include <QWidget>
#include <vector>

#include "app_controller.hpp"
#include "perry_ui/widgets.hpp"

class QBoxLayout;
class QFrame;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QPushButton;
class QResizeEvent;
class QStackedWidget;
class QTextEdit;
class QVBoxLayout;

namespace perry::app {

/// Home tab: Shows active/downloaded module cards (name, status, illustration or vacant bay),
/// Add Modules & App Settings shortcuts, and empty onboarding when zero modules are installed.
class HomePage : public QWidget {
    Q_OBJECT
public:
    explicit HomePage(AppController* controller, QWidget* parent = nullptr);
    void refresh();

signals:
    void request_open_extensions();
    void request_open_settings();

private:
    AppController* ctrl_;
    QWidget* grid_host_ = nullptr;
    perry::ui::FlowLayout* cards_flow_ = nullptr;
    QWidget* empty_state_ = nullptr;
};

/// Extensions tab: Offline local module import, module lifecycle management, udev sync,
/// and online Perry-Modules catalog search (requires internet only for search/download).
class ExtensionsPage : public QWidget {
    Q_OBJECT
public:
    explicit ExtensionsPage(AppController* controller, QWidget* parent = nullptr);
    void refresh();

private slots:
    void on_install_local();
    void on_search_catalog();
    void on_sync_udev();

private:
    void populate_catalog(const nlohmann::json& arr);

    AppController* ctrl_;
    QLineEdit* search_edit_ = nullptr;
    perry::ui::MaterialDropdown* cat_filter_ = nullptr;
    QLabel* catalog_status_lbl_ = nullptr;
    QVBoxLayout* installed_list_layout_ = nullptr;
    QVBoxLayout* catalog_list_layout_ = nullptr;
    QNetworkAccessManager* net_ = nullptr;
};

/// Settings tab: Appearance, Startup & Runtime Log Viewer, Offline Backup & Restore,
/// GitHub links, and manual Check for Updates.
class AppSettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit AppSettingsPage(AppController* controller, QWidget* parent = nullptr);
    ~AppSettingsPage() override;
    void sync_from_prefs();
    void refresh_logs();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void select_category(int index);
    void update_menu_layout();
    void refresh_theme_icons();
    void on_export_backup();
    void on_restore_backup();
    void on_check_updates();

    AppController* ctrl_;
    QBoxLayout* menu_split_ = nullptr;
    QFrame* nav_menu_card_ = nullptr;
    QBoxLayout* nav_menu_layout_ = nullptr;
    QStackedWidget* cat_stack_ = nullptr;
    std::vector<std::pair<QPushButton*, perry::ui::IconKind>> cat_buttons_;
    std::vector<std::pair<QLabel*, perry::ui::IconKind>> tile_icons_;

    perry::ui::MaterialDropdown* theme_dd_ = nullptr;
    perry::ui::MaterialDropdown* density_dd_ = nullptr;
    perry::ui::MaterialSwitch* anim_switch_ = nullptr;
    QLineEdit* catalog_url_edit_ = nullptr;

    perry::ui::MaterialDropdown* log_level_dd_ = nullptr;
    QLineEdit* log_search_edit_ = nullptr;
    QTextEdit* log_view_ = nullptr;
    QLabel* update_status_lbl_ = nullptr;
    QNetworkAccessManager* net_ = nullptr;
    int log_sub_id_ = -1;
};

}  // namespace perry::app
