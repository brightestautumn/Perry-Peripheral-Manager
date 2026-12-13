#include <QApplication>
#include <QPushButton>
#include <QThread>
#include <cstdlib>
#include <string>
#include <string_view>

#include "main_window.hpp"
#include "phantom_air/constants.hpp"
#include "phantom_air/storage.hpp"
#include "theme.hpp"

int main(int argc, char** argv) {
    bool simulate = false;
    bool disconnected_demo = false;
    std::string snapshot_path;
    std::string popup_snapshot_path;
    std::string light_demo;
    std::string finish_demo;
    std::string theme_demo;
    int snapshot_tab = -1;
    int snapshot_btn = -1;
    int win_w = -1;
    int win_h = -1;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--simulate") {
            simulate = true;
        } else if (arg == "--disconnected") {
            disconnected_demo = true;
        } else if (arg == "--snapshot" && i + 1 < argc) {
            snapshot_path = argv[++i];
        } else if (arg == "--popup-snapshot" && i + 1 < argc) {
            popup_snapshot_path = argv[++i];
        } else if (arg == "--light-demo" && i + 1 < argc) {
            light_demo = argv[++i];
        } else if (arg == "--finish" && i + 1 < argc) {
            finish_demo = argv[++i];
        } else if (arg == "--theme" && i + 1 < argc) {
            theme_demo = argv[++i];
        } else if (arg == "--tab" && i + 1 < argc) {
            snapshot_tab = std::atoi(argv[++i]);
        } else if (arg == "--btn" && i + 1 < argc) {
            snapshot_btn = std::atoi(argv[++i]);
        } else if (arg == "--width" && i + 1 < argc) {
            win_w = std::atoi(argv[++i]);
        } else if (arg == "--height" && i + 1 < argc) {
            win_h = std::atoi(argv[++i]);
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(phantom_air::kAppName.data(),
                                             static_cast<int>(phantom_air::kAppName.size())));
    app.setApplicationVersion(QString::fromUtf8(phantom_air::kAppVersion.data(),
                                                static_cast<int>(phantom_air::kAppVersion.size())));

    auto init_finish = phantom_air::gui::MouseFinish::White;
    auto init_theme = phantom_air::gui::AppTheme::MidnightBlue;
    try {
        auto cfg = phantom_air::load_configuration();
        init_finish = phantom_air::gui::mouse_finish_from_string(cfg.mouse_finish);
        init_theme = phantom_air::gui::app_theme_from_string(cfg.app_theme);
    } catch (...) {
    }
    if (!finish_demo.empty()) {
        init_finish = phantom_air::gui::mouse_finish_from_string(finish_demo);
    }
    if (!theme_demo.empty()) {
        init_theme = phantom_air::gui::app_theme_from_string(theme_demo);
    }
    phantom_air::gui::apply_material3_theme(app, init_theme);

    phantom_air::gui::MainWindow window(simulate);
    if (!finish_demo.empty()) {
        window.set_mouse_finish(init_finish, false);
    }
    if (!theme_demo.empty()) {
        window.set_app_theme(init_theme, false);
    }
    if (win_w > 0 && win_h > 0) {
        window.resize(win_w, win_h);
    }
    if (disconnected_demo) {
        window.set_force_offline_demo();
    }
    if (!light_demo.empty()) {
        window.set_preview_lighting_demo(light_demo);
    }
    if (snapshot_tab >= 0) {
        window.select_nav_tab(snapshot_tab);
    }
    window.show();
    if (snapshot_btn >= 0) {
        window.select_button(snapshot_btn, snapshot_tab < 0, false);
    }

    if (!snapshot_path.empty() || !popup_snapshot_path.empty()) {
        app.processEvents();
        QThread::msleep(55);
        app.processEvents();
        if (!snapshot_path.empty()) {
            window.grab().save(QString::fromStdString(snapshot_path));
        }
        if (!popup_snapshot_path.empty()) {
            if (auto* remap_popup = app.activePopupWidget()) {
                remap_popup->grab().save(QString::fromStdString(popup_snapshot_path));
            } else if (auto* trig = window.findChild<QPushButton*>("DropdownTrigger")) {
                trig->click();
                app.processEvents();
                QThread::msleep(30);
                app.processEvents();
                if (auto* popup = app.activePopupWidget()) {
                    popup->grab().save(QString::fromStdString(popup_snapshot_path));
                }
            }
        }
        return 0;
    }

    return app.exec();
}
