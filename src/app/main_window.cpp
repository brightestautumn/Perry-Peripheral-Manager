#include "main_window.hpp"

#include <QApplication>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QResizeEvent>

#include "perry_sdk/log.hpp"
#include "perry_ui/icons.hpp"
#include "perry_ui/theme.hpp"

namespace perry::app {

PerryMainWindow::PerryMainWindow(AppController* controller, QWidget* parent)
    : QMainWindow(parent), ctrl_(controller) {
    setWindowTitle(QString("%1 — Peripheral Studio")
                       .arg(QString::fromUtf8(perry::sdk::kAppName.data())));
    resize(1180, 780);
    setMinimumSize(540, 520);

    build_ui();

    connect(ctrl_, &AppController::modules_changed, this, &PerryMainWindow::refresh_top_bar);
    connect(ctrl_, &AppController::workspace_opened, this, [this](const QString&) {
        mode_stack_->setCurrentIndex(1);
        rebuild_nav_buttons();
        refresh_top_bar();
        refresh_workspace_pages();
        select_workspace_tab_by_id(last_workspace_tab_id_);
    });
    connect(ctrl_, &AppController::workspace_closed, this, [this]() {
        mode_stack_->setCurrentIndex(0);
        rebuild_nav_buttons();
        refresh_top_bar();
        select_shell_tab(0);
    });
    connect(ctrl_, &AppController::profile_changed, this, [this]() {
        refresh_top_bar();
        // Preserve selected workspace tab when switching compatible profiles
        select_workspace_tab_by_id(last_workspace_tab_id_);
    });
    connect(ctrl_, &AppController::state_changed, this, &PerryMainWindow::refresh_top_bar);
    connect(ctrl_, &AppController::connection_updated, this, &PerryMainWindow::refresh_top_bar);
    connect(ctrl_, &AppController::status_toast, this, &PerryMainWindow::show_toast);
    connect(ctrl_, &AppController::preferences_changed, this,
            [this](const perry::sdk::AppPreferences& prefs) {
                auto theme = perry::ui::app_theme_from_string(prefs.theme);
                auto density = prefs.density == "compact" ? perry::ui::UiDensity::Compact
                                                          : perry::ui::UiDensity::Comfortable;
                perry::ui::apply_material3_theme(*qApp, theme, density);
                nav_pill_->update();
                for (auto* b : nav_buttons_) b->update();
            });

    rebuild_nav_buttons();
    refresh_top_bar();
    select_shell_tab(0);
    update_responsive_layout();

    qApp->installEventFilter(this);
}

void PerryMainWindow::build_ui() {
    auto* central = new QWidget(this);
    shell_grid_ = new QGridLayout(central);
    shell_grid_->setContentsMargins(0, 0, 0, 0);
    shell_grid_->setSpacing(0);

    shell_grid_->addWidget(build_nav_dock(), 0, 0);

    right_host_ = new QWidget();
    auto* rl = new QVBoxLayout(right_host_);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);

    rl->addWidget(build_top_bar());

    mode_stack_ = new QStackedWidget();

    // 0: 3-Tab Default Shell (Home, Extensions, Settings)
    shell_stack_ = new QStackedWidget();
    home_page_ = new HomePage(ctrl_);
    ext_page_ = new ExtensionsPage(ctrl_);
    settings_page_ = new AppSettingsPage(ctrl_);
    shell_stack_->addWidget(home_page_);
    shell_stack_->addWidget(ext_page_);
    shell_stack_->addWidget(settings_page_);
    mode_stack_->addWidget(shell_stack_);

    // 1: 5-Tab Capability-Driven Device Workspace
    ws_stack_ = new QStackedWidget();
    controls_tab_ = new ControlsTab(ctrl_);
    lighting_tab_ = new LightingTab(ctrl_);
    perf_tab_ = new PerformanceTab(ctrl_);
    macros_tab_ = new MacrosTab(ctrl_);
    device_tab_ = new DeviceTab(ctrl_);
    ws_stack_->addWidget(controls_tab_);
    ws_stack_->addWidget(lighting_tab_);
    ws_stack_->addWidget(perf_tab_);
    ws_stack_->addWidget(macros_tab_);
    ws_stack_->addWidget(device_tab_);
    mode_stack_->addWidget(ws_stack_);

    rl->addWidget(mode_stack_, 1);
    shell_grid_->addWidget(right_host_, 0, 1);
    shell_grid_->setColumnStretch(1, 1);

    toast_pill_ = new QFrame(central);
    toast_pill_->setObjectName("SnackbarPill");
    toast_pill_->setVisible(false);
    auto* tl = new QHBoxLayout(toast_pill_);
    tl->setContentsMargins(14, 9, 14, 9);
    toast_label_ = new QLabel();
    tl->addWidget(toast_label_);

    // Floating signature Material 3 Apply pill in bottom-right corner on device workspace
    apply_btn_ = new QPushButton("Apply", central);
    apply_btn_->setObjectName("PrimaryBtn");
    apply_btn_->setIcon(perry::ui::make_icon(
        perry::ui::IconKind::Apply, perry::ui::current_dynamic_palette().on_primary, 15));
    apply_btn_->setCursor(Qt::PointingHandCursor);
    apply_btn_->setMinimumSize(106, 40);
    apply_btn_->setVisible(false);
    connect(apply_btn_, &QPushButton::clicked, this,
            [this]() { ctrl_->apply_active_profile_to_device(); });

    toast_timer_ = new QTimer(this);
    toast_timer_->setSingleShot(true);
    connect(toast_timer_, &QTimer::timeout, this, [this]() { toast_pill_->setVisible(false); });

    connect(home_page_, &HomePage::request_open_extensions, this,
            [this]() { select_shell_tab(1); });
    connect(home_page_, &HomePage::request_open_settings, this,
            [this]() { select_shell_tab(2); });

    setCentralWidget(central);
    reposition_overlays();
}

QWidget* PerryMainWindow::build_nav_dock() {
    nav_dock_host_ = new QWidget();
    nav_dock_host_->setFixedWidth(92);
    nav_host_box_ = new QVBoxLayout(nav_dock_host_);
    nav_host_box_->setContentsMargins(0, 0, 0, 0);
    nav_host_box_->setSpacing(0);
    nav_pill_ = new perry::ui::NavPillFrame();
    nav_pill_->setObjectName("NavPill");
    nav_pill_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    nav_host_box_->addWidget(nav_pill_, 1);
    return nav_dock_host_;
}

QWidget* PerryMainWindow::build_top_bar() {
    top_bar_wrap_ = new QWidget();
    top_bar_grid_ = new QGridLayout(top_bar_wrap_);
    top_bar_grid_->setContentsMargins(20, 14, 20, 8);
    top_bar_grid_->setSpacing(8);

    top_left_wrap_ = new QWidget();
    auto* hl = new QHBoxLayout(top_left_wrap_);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(10);

    back_home_btn_ = new QPushButton("Home");
    back_home_btn_->setObjectName("GhostBtn");
    back_home_btn_->setIcon(perry::ui::make_icon(
        perry::ui::IconKind::ArrowLeft, perry::ui::current_dynamic_palette().text, 15));
    back_home_btn_->setCursor(Qt::PointingHandCursor);
    back_home_btn_->setVisible(false);

    title_label_ = new QLabel("Perry");
    title_label_->setObjectName("PageTitle");

    hl->addWidget(back_home_btn_);
    hl->addWidget(title_label_);
    hl->addStretch(1);

    // Persistent Top Bar controls for active device workspace
    ws_controls_wrap_ = new QWidget();
    ws_controls_wrap_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* wcl = new perry::ui::FlowLayout(ws_controls_wrap_, 0, 6, 6);
    ws_controls_wrap_->setLayout(wcl);

    device_dd_ = new perry::ui::MaterialDropdown();
    status_pill_ = new QLabel("Offline");
    status_pill_->setObjectName("StatusPill");

    profile_dd_ = new perry::ui::MaterialDropdown();

    profile_menu_btn_ = new QPushButton("Profiles");
    profile_menu_btn_->setObjectName("GhostBtn");
    profile_menu_btn_->setIcon(perry::ui::make_icon(
        perry::ui::IconKind::Tune, perry::ui::current_dynamic_palette().text, 15));
    profile_menu_btn_->setCursor(Qt::PointingHandCursor);

    wcl->addWidget(device_dd_);
    wcl->addWidget(status_pill_);
    wcl->addWidget(profile_dd_);
    wcl->addWidget(profile_menu_btn_);
    ws_controls_wrap_->setVisible(false);

    top_bar_grid_->addWidget(top_left_wrap_, 0, 0, Qt::AlignVCenter);
    top_bar_grid_->addWidget(ws_controls_wrap_, 0, 1, Qt::AlignVCenter);
    top_bar_grid_->setColumnStretch(0, 0);
    top_bar_grid_->setColumnStretch(1, 1);

    connect(back_home_btn_, &QPushButton::clicked, this, [this]() { ctrl_->close_workspace(); });

    connect(device_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this, [this](int idx) {
        if (refreshing_ || idx < 0) return;
        std::string target_id = device_dd_->itemData(idx).toString().toStdString();
        if (!target_id.empty() && target_id != ctrl_->active_module_id()) {
            ctrl_->open_module_workspace(target_id, false);
        }
    });

    connect(profile_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this, [this](int idx) {
        if (refreshing_ || idx < 0) return;
        std::string pid = profile_dd_->itemData(idx).toString().toStdString();
        if (!pid.empty()) ctrl_->select_profile(pid);
    });

    connect(profile_menu_btn_, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        menu.addAction("New Host Profile...", [this]() {
            bool ok = false;
            QString nm = QInputDialog::getText(this, "New Host Profile", "Profile name:",
                                               QLineEdit::Normal, "Gaming", &ok);
            if (ok && !nm.trimmed().isEmpty()) {
                ctrl_->create_profile(nm.trimmed().toStdString(),
                                      perry::sdk::ProfileStorageKind::HostSide);
            }
        });
        menu.addAction("Rename Active Profile...", [this]() {
            bool ok = false;
            QString cur = QString::fromStdString(ctrl_->active_profile().name);
            QString nm = QInputDialog::getText(this, "Rename Profile", "New name:",
                                               QLineEdit::Normal, cur, &ok);
            if (ok && !nm.trimmed().isEmpty()) {
                ctrl_->rename_active_profile(nm.trimmed().toStdString());
            }
        });
        menu.addAction("Duplicate Active Profile", [this]() { ctrl_->duplicate_active_profile(); });
        menu.addSeparator();
        menu.addAction("Import Profile JSON...", [this]() {
            QString p = QFileDialog::getOpenFileName(this, "Import Profile", "", "JSON (*.json)");
            if (!p.isEmpty()) ctrl_->import_profile(p.toStdString());
        });
        menu.addAction("Export Profile JSON...", [this]() {
            QString p = QFileDialog::getSaveFileName(
                this, "Export Profile",
                QString::fromStdString(ctrl_->active_profile().name + ".json"), "JSON (*.json)");
            if (!p.isEmpty()) ctrl_->export_active_profile(p.toStdString());
        });
        menu.addSeparator();
        menu.addAction("Delete Active Profile", [this]() { ctrl_->delete_active_profile(); });
        menu.exec(profile_menu_btn_->mapToGlobal(QPoint(0, profile_menu_btn_->height() + 4)));
    });

    return top_bar_wrap_;
}

void PerryMainWindow::rebuild_nav_buttons() {
    for (auto* b : nav_buttons_) b->deleteLater();
    nav_buttons_.clear();
    current_nav_ids_.clear();

    auto add_btn = [&](const QString& id, const QString& label, perry::ui::IconKind icon) {
        auto* btn = new perry::ui::NavRailButton(icon, label);
        const int idx = static_cast<int>(nav_buttons_.size());
        nav_buttons_.push_back(btn);
        current_nav_ids_.push_back(id);
        connect(btn, &QAbstractButton::clicked, this, [this, idx, id]() {
            if (!ctrl_->has_active_workspace()) {
                select_shell_tab(idx);
            } else {
                select_workspace_tab_by_id(id);
            }
        });
    };

    if (!ctrl_->has_active_workspace()) {
        // Default navbar: STRICTLY Home, Extensions, Settings only
        add_btn("home", "Home", perry::ui::IconKind::Home);
        add_btn("extensions", "Extensions", perry::ui::IconKind::Extensions);
        add_btn("settings", "Settings", perry::ui::IconKind::Settings);
    } else {
        // Capability-driven primary 5 tabs (no empty unsupported tabs; Device always present)
        const auto caps = ctrl_->active_capabilities();
        if (caps.controls) add_btn("controls", "Controls", perry::ui::IconKind::Controls);
        if (caps.lighting) add_btn("lighting", "Lighting", perry::ui::IconKind::Lighting);
        if (caps.performance) add_btn("perf", "Perf", perry::ui::IconKind::Performance);
        if (caps.macros) add_btn("macros", "Macros", perry::ui::IconKind::Macro);
        add_btn("device", "Device", perry::ui::IconKind::Device);
    }

    nav_pill_->set_buttons(nav_buttons_);
}

void PerryMainWindow::select_shell_tab(int index) {
    if (ctrl_->has_active_workspace() || index < 0 || index >= shell_stack_->count()) return;
    shell_stack_->setCurrentIndex(index);
    for (int i = 0; i < nav_buttons_.size(); ++i) {
        nav_buttons_[i]->setChecked(i == index);
    }
    nav_pill_->set_active_index(index, ctrl_->preferences().animations);
    static constexpr const char* kTitles[] = {"Perry · Home", "Perry · Extensions", "Perry · Settings"};
    title_label_->setText(kTitles[index]);
}

void PerryMainWindow::select_workspace_tab_by_id(const QString& tab_id) {
    if (!ctrl_->has_active_workspace() || current_nav_ids_.empty()) return;

    int nav_idx = -1;
    for (int i = 0; i < static_cast<int>(current_nav_ids_.size()); ++i) {
        if (current_nav_ids_[static_cast<std::size_t>(i)] == tab_id) {
            nav_idx = i;
            break;
        }
    }
    if (nav_idx < 0) nav_idx = 0;
    const QString resolved_id = current_nav_ids_[static_cast<std::size_t>(nav_idx)];
    last_workspace_tab_id_ = resolved_id;

    int stack_idx = 4;
    if (resolved_id == "controls") {
        stack_idx = 0;
        title_label_->setText("Controls");
    } else if (resolved_id == "lighting") {
        stack_idx = 1;
        title_label_->setText("Lighting");
    } else if (resolved_id == "perf") {
        stack_idx = 2;
        title_label_->setText("Performance");
    } else if (resolved_id == "macros") {
        stack_idx = 3;
        title_label_->setText("Macros");
    } else {
        stack_idx = 4;
        title_label_->setText("Device");
    }

    ws_stack_->setCurrentIndex(stack_idx);
    for (int i = 0; i < nav_buttons_.size(); ++i) {
        nav_buttons_[i]->setChecked(i == nav_idx);
    }
    nav_pill_->set_active_index(nav_idx, ctrl_->preferences().animations);
}

void PerryMainWindow::refresh_top_bar() {
    refreshing_ = true;
    const bool in_ws = ctrl_->has_active_workspace();
    back_home_btn_->setVisible(in_ws);
    ws_controls_wrap_->setVisible(in_ws);
    if (apply_btn_) apply_btn_->setVisible(in_ws);

    if (in_ws) {
        device_dd_->clear();
        const auto cards = ctrl_->module_cards();
        int cur_dev_idx = -1;
        for (int i = 0; i < static_cast<int>(cards.size()); ++i) {
            const auto& m = cards[static_cast<std::size_t>(i)].manifest;
            device_dd_->addItem(QString::fromStdString(m.name), QString::fromStdString(m.id));
            if (m.id == ctrl_->active_module_id()) cur_dev_idx = i;
        }
        if (cur_dev_idx >= 0) device_dd_->setCurrentIndex(cur_dev_idx);

        const auto& ci = ctrl_->active_connection();
        QString st = QString::fromUtf8(perry::sdk::connection_status_label(ci.status).data());
        if (ci.battery_percent) st += QString(" · %1%").arg(*ci.battery_percent);
        status_pill_->setText(st);

        profile_dd_->clear();
        const auto& data = ctrl_->active_module_data();
        int cur_prof_idx = -1;
        for (int i = 0; i < static_cast<int>(data.profiles.size()); ++i) {
            const auto& p = data.profiles[static_cast<std::size_t>(i)];
            QString tag = p.storage_kind == perry::sdk::ProfileStorageKind::OnboardFirmware
                              ? "[Onboard] "
                              : "[Host] ";
            profile_dd_->addItem(tag + QString::fromStdString(p.name), QString::fromStdString(p.id));
            if (p.id == data.active_profile_id) cur_prof_idx = i;
        }
        if (cur_prof_idx >= 0) profile_dd_->setCurrentIndex(cur_prof_idx);

        apply_btn_->setEnabled(ctrl_->is_dirty());
        apply_btn_->setText(ctrl_->is_dirty() ? "Apply *" : "Apply");
        const auto& pal = perry::ui::current_dynamic_palette();
        apply_btn_->setIcon(perry::ui::make_icon(
            perry::ui::IconKind::Apply,
            ctrl_->is_dirty() ? pal.on_primary : pal.text_muted, 15));
    }
    refreshing_ = false;
    reposition_overlays();
}

void PerryMainWindow::refresh_workspace_pages() {
    controls_tab_->refresh();
    lighting_tab_->refresh();
    perf_tab_->refresh();
    macros_tab_->refresh();
    device_tab_->refresh();
}

void PerryMainWindow::reposition_overlays() {
    if (apply_btn_) {
        apply_btn_->adjustSize();
        const int aw = std::max(106, apply_btn_->width());
        const int ah = 40;
        apply_btn_->setGeometry(std::max(16, width() - aw - 22),
                                std::max(16, height() - ah - 22), aw, ah);
        apply_btn_->raise();
    }
    if (toast_pill_ && toast_pill_->isVisible()) {
        toast_pill_->adjustSize();
        const int ty_base = (apply_btn_ && apply_btn_->isVisible())
                                ? (apply_btn_->y() - toast_pill_->height() - 10)
                                : (height() - toast_pill_->height() - 24);
        toast_pill_->move(std::max(16, width() - toast_pill_->width() - 22),
                          std::max(16, ty_base));
        toast_pill_->raise();
    }
}

void PerryMainWindow::show_toast(const QString& msg, bool is_error) {
    if (!toast_pill_ || !toast_label_) return;
    toast_label_->setText(msg);
    const auto& pal = perry::ui::current_dynamic_palette();
    toast_label_->setStyleSheet(
        QString("color: %1; font-weight: 600;")
            .arg(is_error ? pal.error_text.name() : pal.text.name()));
    toast_pill_->setVisible(true);
    reposition_overlays();
    toast_timer_->start(3200);
}

void PerryMainWindow::update_responsive_layout() {
    const int w = width();
    shell_grid_->removeWidget(nav_dock_host_);
    shell_grid_->removeWidget(right_host_);

    if (top_bar_grid_ && top_left_wrap_ && ws_controls_wrap_) {
        top_bar_grid_->removeWidget(top_left_wrap_);
        top_bar_grid_->removeWidget(ws_controls_wrap_);
        if (w < 860) {
            top_bar_grid_->addWidget(top_left_wrap_, 0, 0);
            top_bar_grid_->addWidget(ws_controls_wrap_, 1, 0);
            top_bar_grid_->setColumnStretch(0, 1);
            top_bar_grid_->setColumnStretch(1, 0);
        } else {
            top_bar_grid_->addWidget(top_left_wrap_, 0, 0, Qt::AlignVCenter);
            top_bar_grid_->addWidget(ws_controls_wrap_, 0, 1, Qt::AlignVCenter);
            top_bar_grid_->setColumnStretch(0, 0);
            top_bar_grid_->setColumnStretch(1, 1);
        }
    }

    // Persistent fixed-width Metrolist Navigation Rail on left (never shrinks below 92px)
    nav_dock_host_->setFixedWidth(92);
    nav_dock_host_->setMinimumHeight(0);
    nav_dock_host_->setMaximumHeight(16777215);
    nav_host_box_->setContentsMargins(0, 0, 0, 0);
    shell_grid_->addWidget(nav_dock_host_, 0, 0);
    shell_grid_->addWidget(right_host_, 0, 1);
    shell_grid_->setColumnStretch(0, 0);
    shell_grid_->setColumnStretch(1, 1);
    shell_grid_->setRowStretch(0, 1);
    shell_grid_->setRowStretch(1, 0);
    nav_pill_->set_horizontal(false);
}

void PerryMainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    update_responsive_layout();
    reposition_overlays();
}

bool PerryMainWindow::eventFilter(QObject* obj, QEvent* event) {
    if (macros_tab_ && macros_tab_->handle_global_event(obj, event)) {
        return true;
    }
    return QMainWindow::eventFilter(obj, event);
}

}  // namespace perry::app
