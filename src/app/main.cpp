#include <QApplication>
#include <QThread>
#include <cstdlib>
#include <string>
#include <string_view>

#include "app_controller.hpp"
#include "main_window.hpp"
#include "perry_sdk/log.hpp"
#include "perry_sdk/types.hpp"
#include "perry_ui/theme.hpp"

namespace {

void qt_log_handler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    perry::sdk::LogLevel lvl = perry::sdk::LogLevel::Info;
    if (type == QtDebugMsg) lvl = perry::sdk::LogLevel::Debug;
    else if (type == QtWarningMsg) lvl = perry::sdk::LogLevel::Warning;
    else if (type == QtCriticalMsg || type == QtFatalMsg) lvl = perry::sdk::LogLevel::Error;
    perry::sdk::LogStore::instance().append(lvl, "qt", msg.toStdString());
}

}  // namespace

int main(int argc, char** argv) {
    qInstallMessageHandler(qt_log_handler);

    bool simulate = false;
    std::string modules_dir;
    std::string open_module;
    std::string snapshot_path;
    std::string ws_tab;
    int shell_tab = -1;
    int win_w = -1;
    int win_h = -1;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--simulate") {
            simulate = true;
        } else if (arg == "--modules-dir" && i + 1 < argc) {
            modules_dir = argv[++i];
        } else if (arg == "--open" && i + 1 < argc) {
            open_module = argv[++i];
        } else if (arg == "--snapshot" && i + 1 < argc) {
            snapshot_path = argv[++i];
        } else if (arg == "--shell-tab" && i + 1 < argc) {
            shell_tab = std::atoi(argv[++i]);
        } else if (arg == "--tab" && i + 1 < argc) {
            ws_tab = argv[++i];
        } else if (arg == "--width" && i + 1 < argc) {
            win_w = std::atoi(argv[++i]);
        } else if (arg == "--height" && i + 1 < argc) {
            win_h = std::atoi(argv[++i]);
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(perry::sdk::kAppName.data()));
    app.setApplicationVersion(QString::fromUtf8(perry::sdk::kAppVersion.data()));

    std::vector<std::string> mod_dirs;
    if (!modules_dir.empty()) mod_dirs.push_back(modules_dir);
    perry::app::AppController controller(simulate, std::move(mod_dirs));

    const auto& prefs = controller.preferences();
    perry::ui::apply_material3_theme(
        app, perry::ui::app_theme_from_string(prefs.theme),
        prefs.density == "compact" ? perry::ui::UiDensity::Compact
                                   : perry::ui::UiDensity::Comfortable);

    perry::app::PerryMainWindow window(&controller);
    if (win_w > 0 && win_h > 0) {
        if (!snapshot_path.empty()) window.setFixedSize(win_w, win_h);
        else window.resize(win_w, win_h);
    }
    if (!open_module.empty()) {
        controller.open_module_workspace(open_module, simulate);
        if (!ws_tab.empty()) {
            window.select_workspace_tab_by_id(QString::fromStdString(ws_tab));
        }
    } else if (shell_tab >= 0) {
        window.select_shell_tab(shell_tab);
    }

    window.show();

    if (!snapshot_path.empty()) {
        app.processEvents();
        QThread::msleep(65);
        app.processEvents();
        window.grab().save(QString::fromStdString(snapshot_path));
        return 0;
    }

    return app.exec();
}
