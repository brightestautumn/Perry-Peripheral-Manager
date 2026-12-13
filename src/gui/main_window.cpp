#include "main_window.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QBoxLayout>
#include <QCoreApplication>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <chrono>
#include <sstream>

#include "icons.hpp"
#include "lighting_engine.hpp"
#include "phantom_air/input_codes.hpp"
#include "phantom_air/input_service.hpp"
#include "phantom_air/protocol.hpp"
#include "phantom_air/storage.hpp"

namespace phantom_air::gui {

namespace {

bool mode_is_dpi_sync(LightingMode mode) {
    return mode == LightingMode::DpiStatic || mode == LightingMode::DpiBreathing;
}

QString mode_description(LightingMode mode) {
    switch (mode) {
        case LightingMode::Off: return "All LEDs turned off.";
        case LightingMode::DpiStatic: return "Static two-bulb glow matching your active DPI stage.";
        case LightingMode::DpiBreathing: return "Breathing fade across enabled DPI stage colors.";
        case LightingMode::SingleStatic: return "Static solid glow in your chosen 4-bit hardware color.";
        case LightingMode::SingleBreathing: return "Single-color breathing fade in hardware memory.";
        case LightingMode::MonoWater: return "Alternating left/right pulse cycling your enabled 7-slot palette.";
        case LightingMode::CycleBreathing: return "Breathing fade stepping through your enabled palette slots.";
        case LightingMode::FlowingWater: return "Left/right flowing transition through your enabled palette slots.";
        case LightingMode::Comet: return "Directional heartbeat streak cycling your enabled palette slots.";
        case LightingMode::Neon: return "Continuous factory spectrum morph across both bulbs.";
        case LightingMode::Ambilight: return "Dual-zone trailing spectrum wave across left and right zones.";
        case LightingMode::Flicker: return "Rapid alternating left and right factory palette flashes.";
        case LightingMode::StarTrek: return "Static factory blue (left) and cyan (right).";
        case LightingMode::Ripple: return "Alternating left/right pulse wave in factory hues.";
        case LightingMode::Enraptured: return "Stepped dual-color spectrum gradient across left and right.";
        case LightingMode::Reactive:
            return "Stays off when idle and flashes whenever selected buttons are pressed.";
        case LightingMode::CycleColor: return "Cycles palette colors with a smooth multi-second fade.";
    }
    return "";
}

std::string qt_key_to_linux_name(int key) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return std::string(1, static_cast<char>('a' + (key - Qt::Key_A)));
    }
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        return std::string(1, static_cast<char>('0' + (key - Qt::Key_0)));
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24) {
        return "f" + std::to_string(1 + (key - Qt::Key_F1));
    }
    switch (key) {
        case Qt::Key_Control: return "ctrl";
        case Qt::Key_Shift: return "shift";
        case Qt::Key_Alt:
        case Qt::Key_AltGr: return "alt";
        case Qt::Key_Meta:
        case Qt::Key_Super_L:
        case Qt::Key_Super_R: return "super";
        case Qt::Key_Return:
        case Qt::Key_Enter: return "enter";
        case Qt::Key_Escape: return "escape";
        case Qt::Key_Backspace: return "backspace";
        case Qt::Key_Delete: return "delete";
        case Qt::Key_Insert: return "insert";
        case Qt::Key_Home: return "home";
        case Qt::Key_End: return "end";
        case Qt::Key_PageUp: return "pageup";
        case Qt::Key_PageDown: return "pagedown";
        case Qt::Key_CapsLock: return "capslock";
        case Qt::Key_NumLock: return "numlock";
        case Qt::Key_ScrollLock: return "scrolllock";
        case Qt::Key_Print:
        case Qt::Key_SysReq: return "print";
        case Qt::Key_Pause: return "pause";
        case Qt::Key_Menu: return "menu";
        case Qt::Key_Tab:
        case Qt::Key_Backtab: return "tab";
        case Qt::Key_Space: return "space";
        case Qt::Key_Up: return "up";
        case Qt::Key_Down: return "down";
        case Qt::Key_Left: return "left";
        case Qt::Key_Right: return "right";
        case Qt::Key_Minus:
        case Qt::Key_Underscore: return "minus";
        case Qt::Key_Equal:
        case Qt::Key_Plus: return "equal";
        case Qt::Key_BracketLeft:
        case Qt::Key_BraceLeft: return "leftbrace";
        case Qt::Key_BracketRight:
        case Qt::Key_BraceRight: return "rightbrace";
        case Qt::Key_Backslash:
        case Qt::Key_Bar: return "backslash";
        case Qt::Key_Semicolon:
        case Qt::Key_Colon: return "semicolon";
        case Qt::Key_Apostrophe:
        case Qt::Key_QuoteDbl: return "apostrophe";
        case Qt::Key_QuoteLeft:
        case Qt::Key_AsciiTilde: return "grave";
        case Qt::Key_Comma:
        case Qt::Key_Less: return "comma";
        case Qt::Key_Period:
        case Qt::Key_Greater: return "dot";
        case Qt::Key_Slash:
        case Qt::Key_Question: return "slash";
        case Qt::Key_Exclam: return "1";
        case Qt::Key_At: return "2";
        case Qt::Key_NumberSign: return "3";
        case Qt::Key_Dollar: return "4";
        case Qt::Key_Percent: return "5";
        case Qt::Key_AsciiCircum: return "6";
        case Qt::Key_Ampersand: return "7";
        case Qt::Key_Asterisk: return "8";
        case Qt::Key_ParenLeft: return "9";
        case Qt::Key_ParenRight: return "0";
        default: return "";
    }
}

std::string qt_mouse_btn_to_linux_name(Qt::MouseButton btn) {
    switch (btn) {
        case Qt::LeftButton: return "BTN_LEFT";
        case Qt::RightButton: return "BTN_RIGHT";
        case Qt::MiddleButton: return "BTN_MIDDLE";
        case Qt::BackButton: return "BTN_SIDE";
        case Qt::ForwardButton: return "BTN_EXTRA";
        default: return "";
    }
}

QFrame* make_m3_sheet(const char* obj_name = "M3Sheet") {
    auto* frame = new QFrame();
    frame->setObjectName(obj_name);
    return frame;
}

QIcon make_color_dot_icon(const QColor& col, bool enabled, int size = 14) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QColor c = enabled ? col : QColor("#4A5060");
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(QRectF(1.0, 1.0, size - 2.0, size - 2.0));
    return QIcon(pm);
}

bool profile_matches_preset(const Profile& a, const Profile& b) {
    return a.buttons == b.buttons &&
           a.dpi_stages == b.dpi_stages &&
           a.polling_rate == b.polling_rate &&
           a.scroll_speed == b.scroll_speed &&
           a.double_click_ms == b.double_click_ms &&
           a.fire_interval_ms == b.fire_interval_ms;
}

QString preset_short_label(PresetKind kind) {
    switch (kind) {
        case PresetKind::Desktop: return "Default";
        case PresetKind::Fps: return "FPS";
        case PresetKind::Moba: return "MOBA";
        case PresetKind::Work: return "Work";
        case PresetKind::HighDpi: return "High-DPI";
        case PresetKind::OfficialBaseline: return "Baseline";
    }
    return "Preset";
}

IconKind preset_icon(PresetKind kind) {
    switch (kind) {
        case PresetKind::Desktop: return IconKind::PresetDesktop;
        case PresetKind::Fps: return IconKind::PresetFps;
        case PresetKind::Moba: return IconKind::PresetMoba;
        case PresetKind::Work: return IconKind::PresetWork;
        case PresetKind::HighDpi: return IconKind::PresetHighDpi;
        case PresetKind::OfficialBaseline: return IconKind::PresetBaseline;
    }
    return IconKind::PresetDesktop;
}

constexpr std::array<const char*, 5> kPageTitles = {
    "Controls", "Lighting", "Performance", "Macros", "Device",
};

}  // namespace

MainWindow::MainWindow(bool simulate, QWidget* parent)
    : QMainWindow(parent),
      simulate_(simulate),
      lighting_anim_start_(std::chrono::steady_clock::now() - std::chrono::milliseconds(1450)) {
    try {
        config_ = load_configuration();
    } catch (const std::exception& ex) {
        config_ = Configuration();
        connection_error_ = QStringLiteral("Config reset to defaults: ") + QString::fromUtf8(ex.what());
    }
    // Migrate legacy software-emulated custom sequence flag to genuine hardware lighting modes.
    for (auto& prof : config_.profiles) {
        if (prof.custom_color_active) {
            prof.custom_color_active = false;
            if (prof.lighting.mode != LightingMode::CycleBreathing &&
                prof.lighting.mode != LightingMode::FlowingWater &&
                prof.lighting.mode != LightingMode::MonoWater &&
                prof.lighting.mode != LightingMode::Comet) {
                prof.lighting.mode = LightingMode::FlowingWater;
            }
        }
    }

    select_active_driver(config_.device_id);
    mouse_finish_ = mouse_finish_from_string(config_.mouse_finish);
    app_theme_ = app_theme_from_string(config_.app_theme);
    focused_dpi_stage_ = std::clamp(active_profile().active_dpi_stage, 0,
                                    static_cast<int>(kDpiStageCount) - 1);
    if (active_profile().lighting.mode != LightingMode::Off) {
        last_active_lighting_mode_ = active_profile().lighting.mode;
    }

    setWindowIcon(QIcon(":/assets/app_icon.svg"));
    setWindowTitle(QString("%1 — %2")
                       .arg(QString::fromUtf8(kAppName.data(), static_cast<int>(kAppName.size())))
                       .arg(QString::fromUtf8(kAppVersion.data(), static_cast<int>(kAppVersion.size()))));
    resize(1220, 800);
    setMinimumSize(520, 520);

    setup_worker();

    live_light_sync_timer_ = new QTimer(this);
    live_light_sync_timer_->setSingleShot(true);
    connect(live_light_sync_timer_, &QTimer::timeout, this, &MainWindow::flush_live_lighting_sync);

    live_dpi_sync_timer_ = new QTimer(this);
    live_dpi_sync_timer_->setSingleShot(true);
    connect(live_dpi_sync_timer_, &QTimer::timeout, this, &MainWindow::flush_live_dpi_sync);

    snackbar_timer_ = new QTimer(this);
    snackbar_timer_->setSingleShot(true);
    connect(snackbar_timer_, &QTimer::timeout, this, [this]() {
        if (snackbar_pill_) snackbar_pill_->setVisible(false);
    });

    lighting_anim_timer_ = new QTimer(this);
    connect(lighting_anim_timer_, &QTimer::timeout, this, [this]() {
        if (workspace_stack_ && workspace_stack_->currentIndex() == 1) {
            const auto now = std::chrono::steady_clock::now();
            const double elapsed = std::chrono::duration<double>(now - lighting_anim_start_).count();
            for (auto* card : lighting_cards_) {
                card->advance_frame(elapsed);
            }
        }
    });
    lighting_anim_timer_->start(28);

    build_ui();
    sync_ui_from_config();
    {
        const double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - lighting_anim_start_)
                .count();
        for (auto* card : lighting_cards_) {
            card->advance_frame(elapsed);
        }
    }
    update_responsive_layout();
    update_apply_button_state();
    connect_device();

    poll_timer_ = new QTimer(this);
    connect(poll_timer_, &QTimer::timeout, this, &MainWindow::poll_device);
    poll_timer_->start(480);

    qApp->installEventFilter(this);
    QTimer::singleShot(0, this, [this]() { position_floating_overlay(); });
}

MainWindow::~MainWindow() {
    probe_running_.store(false);
    if (probe_thread_.joinable()) probe_thread_.join();
    if (hid_worker_) {
        QMetaObject::invokeMethod(hid_worker_, "do_shutdown", Qt::BlockingQueuedConnection);
    }
    if (hid_thread_) {
        hid_thread_->quit();
        hid_thread_->wait();
    }
}

void configure_color_picker(HardwareColorPicker* picker, const LightingCapability& cap) {
    if (!picker) return;
    picker->set_depth(cap.color_depth);
    QVector<QColor> swatches;
    swatches.reserve(static_cast<qsizetype>(cap.palette_swatches.size()));
    for (const auto& hex : cap.palette_swatches) {
        QColor c(QString::fromStdString(hex));
        if (c.isValid()) swatches.push_back(c);
    }
    if (!swatches.isEmpty()) {
        picker->set_swatches(swatches);
    }
    picker->set_free_rgb_enabled(cap.supports_free_rgb_sliders);
}

void record_color_selection(HardwareColorPicker* picker,
                            const Profile& prof,
                            const char* target,
                            int slot,
                            const QColor& col) {
    try {
        std::string raw_hex = col.name(QColor::HexRgb).toStdString();
        std::string hw_hex = quantize_to_4bit_hex(raw_hex);
        auto [r, g, b] = parse_hex_color(hw_hex);
        int rn = r / 16;
        int gn = g / 16;
        int bn = b / 16;
        int safe_slot = std::clamp(slot, 0, static_cast<int>(kDpiStageCount) - 1);
        std::string pkt14 = format_packet(encode_color(safe_slot, hw_hex));
        std::string pkt13 = format_packet(encode_lighting(prof.lighting));
        std::ostringstream oss;
        oss << "target=" << target
            << " mode=" << lighting_label(prof.lighting.mode)
            << " slot=" << (safe_slot + 1)
            << " hex=" << hw_hex
            << " nib=(R=" << rn << ",G=" << gn << ",B=" << bn << ")"
            << " pkt14=[" << pkt14 << "]"
            << " pkt13=[" << pkt13 << "]";
        append_color_probe_log(oss.str());
        if (picker) {
            picker->set_recorded_summary(
                QString("Recorded %1 (R%2 G%3 B%4 · %5) → color-probe.log")
                    .arg(QString::fromStdString(hw_hex).toUpper())
                    .arg(rn)
                    .arg(gn)
                    .arg(bn)
                    .arg(QString::fromStdString(pkt14)));
        }
    } catch (...) {
    }
}

void MainWindow::select_active_driver(const std::string& driver_id) {
    const auto& registry = DeviceRegistry::builtin();
    active_driver_ = registry.find_driver(driver_id);
    if (!active_driver_ && !registry.drivers().empty()) {
        active_driver_ = registry.drivers().front().get();
    }
    if (active_driver_) {
        active_spec_ = active_driver_->spec();
        config_.device_id = active_spec_.id;
        configure_color_picker(lighting_color_picker_, active_spec_.lighting);
        configure_color_picker(dpi_color_picker_, active_spec_.lighting);
    }
}

const LightingModeCapability* MainWindow::find_mode_capability(LightingMode mode) const {
    for (const auto& cap : active_spec_.lighting.modes) {
        if (cap.mode == mode) {
            return &cap;
        }
    }
    // Map legacy CycleColor / SingleBreathing to CycleBreathing capability.
    if (mode == LightingMode::CycleColor || mode == LightingMode::SingleBreathing) {
        for (const auto& cap : active_spec_.lighting.modes) {
            if (cap.mode == LightingMode::CycleBreathing) {
                return &cap;
            }
        }
    }
    return nullptr;
}

void MainWindow::setup_worker() {
    hid_thread_ = new QThread(this);
    hid_worker_ = new HidWorker();
    hid_worker_->moveToThread(hid_thread_);
    connect(hid_thread_, &QThread::finished, hid_worker_, &QObject::deleteLater);

    connect(hid_worker_, &HidWorker::connection_changed, this,
            [this](bool connected, const DeviceInfo& info, const QString& error) {
                if (force_offline_) return;
                hid_connected_ = connected;
                current_device_ = info;
                hid_simulated_ = info.simulated;
                connection_error_ = error;
                if (connected) {
                    if (const auto* drv = DeviceRegistry::builtin().find_driver_for(info)) {
                        if (drv != active_driver_) {
                            select_active_driver(drv->spec().id);
                            if (mouse_widget_) mouse_widget_->set_device_spec(active_spec_);
                        }
                    }
                    active_sensor_ = info.simulated
                                         ? (sim_wireless_ ? SensorModel::InstantS203Wireless
                                                          : SensorModel::InstantA825Wired)
                                         : detect_sensor_model(info);
                }
                if (mouse_widget_) mouse_widget_->set_connected(connected);
                refresh_lighting_page();
                update_connection_ui();
                update_apply_button_state();
                refresh_dpi_page();
                refresh_device_registry_view();
                if (connected) {
                    refresh_hardware_state();
                    flush_live_lighting_sync();
                }
            });

    connect(hid_worker_, &HidWorker::reactive_click_detected, this, [this]() {
        if (active_profile().lighting.mode == LightingMode::Reactive &&
            active_profile().lighting.brightness > 0 && mouse_widget_) {
            mouse_widget_->trigger_reactive_flash();
        }
    });

    connect(hid_worker_, &HidWorker::live_stage_changed, this, [this](int hw_stage) {
        if (hw_stage < 0 || hw_stage >= static_cast<int>(kDpiStageCount)) return;
        if (live_dpi_sync_timer_ && live_dpi_sync_timer_->isActive()) return;
        auto& prof = active_profile();
        if (prof.active_dpi_stage != hw_stage) {
            prof.active_dpi_stage = hw_stage;
            focused_dpi_stage_ = hw_stage;
            save_silently();
            if (mouse_widget_) mouse_widget_->set_profile(prof);
            refresh_dpi_page();
            refresh_lighting_page();
        }
    });

    connect(hid_worker_, &HidWorker::hardware_diff_ready, this, [this](const QString& summary) {
        if (dev_divergence_label_) dev_divergence_label_->setText(summary);
    });

    connect(hid_worker_, &HidWorker::apply_finished, this,
            [this](bool ok, bool silent_auto, const QString& msg, const QString& log) {
                if (packet_log_edit_ && !log.isEmpty()) packet_log_edit_->setPlainText(log);
                if (ok) {
                    explicit_stage_change_ = false;
                    mark_dirty(false);
                    if (!silent_auto) show_status(msg.toStdString());
                } else {
                    show_status(msg.toStdString(), true);
                }
            });

    connect(hid_worker_, &HidWorker::dry_run_finished, this,
            [this](bool ok, const QString& log_or_err) {
                if (!ok) {
                    show_status(log_or_err.toStdString(), true);
                    return;
                }
                if (packet_log_edit_) packet_log_edit_->setPlainText(log_or_err);
                show_status("Dry-run ready — inspect HID Packet Log in Device tab");
            });

    connect(hid_worker_, &HidWorker::pull_finished, this,
            [this](bool ok, const QString& err, const OwnedState& state, const QStringList& div) {
                if (!ok) {
                    show_status(err.toStdString(), true);
                    return;
                }
                auto pulled = apply_state_to_profile(state, active_profile());
                save_silently();
                explicit_stage_change_ = false;
                mark_dirty(false);
                sync_ui_from_config();

                std::ostringstream log;
                log << "Pulled hardware EEPROM state:\n";
                for (const auto& [k, v, src] : pulled.changes) {
                    log << "  " << k << " -> " << v << " (" << src << ")\n";
                }
                for (const auto& w : pulled.warnings) log << "  [Note] " << w << "\n";
                if (!div.isEmpty()) log << "Local UI lighting/macros preserved.\n";
                if (packet_log_edit_) packet_log_edit_->setPlainText(QString::fromStdString(log.str()));
                show_status("Synced local configuration from device");
            });

    connect(hid_worker_, &HidWorker::baseline_finished, this, [this](bool ok, const QString& msg) {
        show_status(msg.toStdString(), !ok);
    });

    hid_thread_->start();
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    update_responsive_layout();
    position_floating_overlay();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    position_floating_overlay();
}

void MainWindow::set_mouse_finish(MouseFinish finish, bool persist) {
    mouse_finish_ = finish;
    config_.mouse_finish = std::string(to_string(finish));
    if (persist) save_silently();

    if (mouse_widget_) mouse_widget_->set_mouse_finish(finish);

    for (const auto& [fin, btn] : finish_pills_) {
        if (btn) btn->setChecked(fin == finish);
    }
    refresh_lighting_page();
    refresh_dpi_page();
}

void MainWindow::set_app_theme(AppTheme theme, bool persist) {
    app_theme_ = theme;
    config_.app_theme = std::string(to_string(theme));
    if (persist) save_silently();

    apply_material3_theme(*qApp, theme);
    refresh_theme_dropdown();
    update_connection_ui();
    refresh_preset_pills();
    refresh_lighting_page();
    refresh_dpi_page();
    refresh_macros_page();
    if (mouse_widget_) mouse_widget_->update();
    if (lighting_color_picker_) lighting_color_picker_->update();
    if (dpi_color_picker_) dpi_color_picker_->update();
    if (nav_pill_frame_) nav_pill_frame_->update();
    for (auto* b : nav_buttons_) {
        if (b) b->update();
    }
    position_floating_overlay();
}

void MainWindow::set_preview_lighting_demo(const std::string& kind) {
    auto& prof = active_profile();
    prof.custom_color_active = false;
    if (kind == "single" || kind == "static" || kind == "single_static") {
        prof.lighting.mode = LightingMode::SingleStatic;
        prof.lighting.color = "#0077ff";
        prof.lighting.brightness = 6;
    } else if (kind == "reactive") {
        prof.lighting.mode = LightingMode::Reactive;
        prof.lighting.color = "#0077ff";
        prof.lighting.brightness = 6;
        prof.lighting.react_button_mask = 0x1F;  // 5 buttons active, DPI excluded for clear preview
    } else if (kind == "dpistatic") {
        prof.lighting.mode = LightingMode::DpiStatic;
        prof.lighting.brightness = 6;
    } else if (kind == "custom") {
        prof.lighting.mode = LightingMode::FlowingWater;
        prof.lighting.user_colors = {
            "#ff0077", "#ff5500", "#ffee00", "#00ffaa", "#0077ff", "#7700ff", "#ff0000"};
        prof.lighting.user_color_mask = 0x3F;  // 6 active slots
        prof.lighting.direction = 1;           // Counter-CW
        prof.lighting.symmetry = false;
        prof.lighting.speed = 3;
        prof.lighting.brightness = 6;
    } else if (kind == "neon") {
        prof.lighting.mode = LightingMode::Neon;
        prof.lighting.brightness = 6;
    } else if (kind == "off") {
        prof.lighting.mode = LightingMode::Off;
    }
    sync_ui_from_config();
}

void MainWindow::set_force_offline_demo() {
    force_offline_ = true;
    simulate_ = false;
    if (poll_timer_) poll_timer_->stop();
    hid_connected_ = false;
    hid_simulated_ = false;
    connection_error_.clear();
    if (mouse_widget_) mouse_widget_->set_connected(false);
    sync_ui_from_config();
    update_connection_ui();
}

bool MainWindow::eventFilter(QObject* obj, QEvent* event) {
    if (recording_macro_ && selected_macro_ >= 0 &&
        selected_macro_ < static_cast<int>(config_.macros.size())) {
        // Qt6 delivers input events to top-level QWidgetWindow before target QWidgets; ignore
        // non-widget targets so Stop Recording clicks reach record_btn_ and events fire once.
        if (!obj->isWidgetType()) {
            return QMainWindow::eventFilter(obj, event);
        }
        auto over_record_button = [&](const QMouseEvent* me) {
            if (obj == record_btn_) return true;
            if (!record_btn_) return false;
            const QPoint local = record_btn_->mapFromGlobal(me->globalPosition().toPoint());
            return record_btn_->rect().contains(local);
        };
        if ((event->type() == QEvent::MouseButtonPress ||
             event->type() == QEvent::MouseButtonRelease ||
             event->type() == QEvent::MouseButtonDblClick) &&
            over_record_button(static_cast<QMouseEvent*>(event))) {
            return QMainWindow::eventFilter(obj, event);
        }

        auto append_ev = [&](const std::string& kind, const std::string& val) {
            auto now = std::chrono::steady_clock::now();
            int elapsed = static_cast<int>(
                std::chrono::duration_cast<std::chrono::milliseconds>(now - last_record_time_).count());
            last_record_time_ = now;
            elapsed = std::clamp(elapsed, 0, 60000);
            auto& macro = config_.macros[static_cast<std::size_t>(selected_macro_)];
            auto& events = macro.events;
            if (!events.empty()) events.back().delay_ms = elapsed;
            events.push_back(MacroEvent{kind, val, 20});
            save_silently();
            mark_dirty(true);
            refresh_macro_events_table();
            if (macro_list_ && selected_macro_ < macro_list_->count()) {
                macro_list_->item(selected_macro_)
                    ->setText(QString("%1 (%2 events)")
                                  .arg(QString::fromStdString(macro.name))
                                  .arg(events.size()));
            }
        };

        if (event->type() == QEvent::ShortcutOverride) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (!qt_key_to_linux_name(ke->key()).empty()) {
                ke->accept();
                return true;
            }
        } else if (event->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (!ke->isAutoRepeat()) {
                std::string name = qt_key_to_linux_name(ke->key());
                if (!name.empty()) {
                    append_ev("key_down", name);
                    return true;
                }
            }
        } else if (event->type() == QEvent::KeyRelease) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (!ke->isAutoRepeat()) {
                std::string name = qt_key_to_linux_name(ke->key());
                if (!name.empty()) {
                    append_ev("key_up", name);
                    return true;
                }
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            std::string name = qt_mouse_btn_to_linux_name(me->button());
            if (!name.empty()) {
                append_ev("mouse_down", name);
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto* me = static_cast<QMouseEvent*>(event);
            std::string name = qt_mouse_btn_to_linux_name(me->button());
            if (!name.empty()) {
                append_ev("mouse_up", name);
                return true;
            }
        } else if (event->type() == QEvent::Wheel) {
            auto* we = static_cast<QWheelEvent*>(event);
            int delta = we->angleDelta().y() > 0 ? 1 : (we->angleDelta().y() < 0 ? -1 : 0);
            if (delta != 0) {
                append_ev("wheel", std::to_string(delta));
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

Profile& MainWindow::active_profile() {
    return config_.profiles[static_cast<std::size_t>(config_.active_profile)];
}

const Profile& MainWindow::active_profile() const {
    return config_.profiles[static_cast<std::size_t>(config_.active_profile)];
}

std::vector<int> MainWindow::active_dpi_steps() const {
    if (active_driver_) {
        return active_driver_->supported_dpi(current_device_.path.empty()
                                                 ? std::optional<DeviceInfo>{}
                                                 : std::optional<DeviceInfo>{current_device_});
    }
    return supported_dpi_for_sensor(active_sensor_);
}

int MainWindow::clamp_dpi_to_sensor(int dpi) const {
    auto steps = active_dpi_steps();
    if (steps.empty()) return dpi;
    int best = steps.front();
    int best_dist = std::abs(dpi - best);
    for (int s : steps) {
        int d = std::abs(dpi - s);
        if (d < best_dist) {
            best = s;
            best_dist = d;
        }
    }
    return best;
}

void MainWindow::mark_dirty(bool dirty) {
    dirty_ = dirty;
    update_apply_button_state();
}

void MainWindow::update_apply_button_state() {
    if (!apply_fab_) return;
    apply_fab_->setEnabled(hid_connected_ && dirty_);
    apply_fab_->setToolTip(
        !hid_connected_ ? "Connect device to apply changes"
                        : (dirty_ ? "Write pending changes to device hardware"
                                  : "Device settings are up to date"));
}

void MainWindow::move_mouse_stage_to(QWidget* host_container) {
    if (!mouse_stage_ || !host_container || !host_container->layout()) return;
    if (mouse_stage_->parentWidget() == host_container) return;
    if (QWidget* prev_parent = mouse_stage_->parentWidget()) {
        if (auto* prev_layout = prev_parent->layout()) {
            prev_layout->removeWidget(mouse_stage_);
        }
    }
    host_container->layout()->addWidget(mouse_stage_);
    mouse_stage_->show();
}

void MainWindow::build_ui() {
    auto* central = new QWidget(this);
    shell_grid_ = new QGridLayout(central);
    shell_grid_->setContentsMargins(0, 0, 0, 0);
    shell_grid_->setSpacing(0);

    shell_grid_->addWidget(build_nav_dock(), 0, 0);

    right_host_ = new QWidget();
    auto* rl = new QVBoxLayout(right_host_);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);

    rl->addWidget(build_top_header());

    // Build shared interactive device preview stage (starts static, unselected)
    mouse_stage_ = make_m3_sheet("M3MouseStage");
    auto* msl = new QVBoxLayout(mouse_stage_);
    msl->setContentsMargins(16, 12, 16, 12);
    msl->setSpacing(8);

    finish_bar_layout_ = new QHBoxLayout();
    finish_bar_layout_->setSpacing(6);
    stage_device_badge_ = new QLabel(
        QString("%1 %2")
            .arg(QString::fromStdString(active_spec_.vendor_name))
            .arg(QString::fromStdString(active_spec_.model_name)));
    stage_device_badge_->setObjectName("Caption");
    finish_bar_layout_->addWidget(stage_device_badge_);
    finish_bar_layout_->addStretch(1);

    constexpr std::array<std::pair<const char*, MouseFinish>, 3> kFinishes = {{
        {"White", MouseFinish::White},
        {"Red", MouseFinish::Red},
        {"Black", MouseFinish::Black},
    }};
    for (const auto& [label, fin] : kFinishes) {
        auto* fb = new QPushButton(label);
        fb->setObjectName("PillBtn");
        fb->setCheckable(true);
        fb->setCursor(Qt::PointingHandCursor);
        fb->setChecked(fin == mouse_finish_);
        finish_pills_.emplace_back(fin, fb);
        finish_bar_layout_->addWidget(fb);
        connect(fb, &QPushButton::clicked, this, [this, fin]() { set_mouse_finish(fin, true); });
    }
    msl->addLayout(finish_bar_layout_);

    mouse_widget_ = new MouseInteractiveWidget();
    mouse_widget_->set_device_spec(active_spec_);
    mouse_widget_->set_mouse_finish(mouse_finish_);
    mouse_widget_->set_live_rgb_preview(false);
    mouse_widget_->set_selected_button(-1, false);
    mouse_widget_->setMinimumHeight(260);
    msl->addWidget(mouse_widget_, 1);

    key_remap_popup_ = new KeyRemapPopup(this);
    connect(key_remap_popup_, &KeyRemapPopup::binding_chosen, this,
            [this](int ctrl_idx, const ButtonBinding& binding) {
                if (ctrl_idx < 0 || ctrl_idx >= static_cast<int>(kButtonCount)) return;
                active_profile().buttons[static_cast<std::size_t>(ctrl_idx)] = binding;
                selected_button_ = -1;
                if (mouse_widget_) {
                    mouse_widget_->set_selected_button(-1, true);
                    mouse_widget_->set_profile(active_profile());
                }
                save_silently();
                mark_dirty(true);
                refresh_preset_pills();
                refresh_dpi_page();
            });
    connect(key_remap_popup_, &KeyRemapPopup::closed, this, [this]() {
        selected_button_ = -1;
        if (mouse_widget_) mouse_widget_->set_selected_button(-1, true);
    });

    connect(mouse_widget_, &MouseInteractiveWidget::button_selected, this, [this](int idx) {
        if (idx < 0 || idx >= static_cast<int>(active_spec_.controls.size())) return;
        selected_button_ = idx;
        key_remap_popup_->open_for_control(
            mouse_widget_->callout_global_rect(idx),
            active_spec_.controls[static_cast<std::size_t>(idx)],
            active_profile().buttons[static_cast<std::size_t>(idx)],
            config_.macros);
    });
    connect(mouse_widget_, &MouseInteractiveWidget::background_clicked, this, [this]() {
        selected_button_ = -1;
        if (key_remap_popup_ && key_remap_popup_->isVisible()) {
            key_remap_popup_->hide();
        }
    });
    connect(mouse_widget_, &MouseInteractiveWidget::button_reactive_toggled, this, [this](int idx) {
        if (idx < 0 || idx >= static_cast<int>(kButtonCount)) return;
        auto& mask = active_profile().lighting.react_button_mask;
        const std::uint8_t bit = static_cast<std::uint8_t>(1U << idx);
        const std::uint8_t next = static_cast<std::uint8_t>(mask ^ bit);
        if (next == 0) {
            show_status("Keep at least one button active in Button Response mode", true);
            return;
        }
        mask = next;
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        refresh_lighting_page();
        schedule_live_lighting_sync();
    });

    workspace_stack_ = new QStackedWidget();
    workspace_stack_->addWidget(build_controls_page());
    workspace_stack_->addWidget(build_lighting_page());
    workspace_stack_->addWidget(build_dpi_page());
    workspace_stack_->addWidget(build_macros_page());
    workspace_stack_->addWidget(build_device_page());
    rl->addWidget(workspace_stack_, 1);

    shell_grid_->addWidget(right_host_, 0, 1);
    shell_grid_->setColumnStretch(1, 1);

    snackbar_pill_ = new QFrame(central);
    snackbar_pill_->setObjectName("SnackbarPill");
    snackbar_pill_->setVisible(false);
    auto* snl = new QHBoxLayout(snackbar_pill_);
    snl->setContentsMargins(16, 10, 16, 10);
    snackbar_label_ = new QLabel();
    snackbar_label_->setStyleSheet("font-size: 13px; font-weight: 600;");
    snl->addWidget(snackbar_label_);

    apply_fab_ = new QPushButton("Apply", central);
    apply_fab_->setObjectName("FabBtn");
    apply_fab_->setIcon(make_icon(IconKind::Apply, QColor("#062E6F"), 18));
    apply_fab_->setIconSize(QSize(18, 18));
    apply_fab_->setCursor(Qt::PointingHandCursor);
    auto* fab_shadow = new QGraphicsDropShadowEffect(apply_fab_);
    fab_shadow->setBlurRadius(22);
    fab_shadow->setOffset(0, 6);
    fab_shadow->setColor(QColor(0, 0, 0, 115));
    apply_fab_->setGraphicsEffect(fab_shadow);
    connect(apply_fab_, &QPushButton::clicked, this, &MainWindow::on_apply_changes);

    setCentralWidget(central);

    selected_button_ = -1;
    select_nav_tab(0);
}

void MainWindow::position_floating_overlay() {
    auto* cw = centralWidget();
    if (!cw || !apply_fab_) return;
    const auto& pal = current_dynamic_palette();
    apply_fab_->setIcon(make_icon(IconKind::Apply, dirty_ ? pal.on_primary : pal.text_muted, 18));
    apply_fab_->adjustSize();

    const int margin = 20;
    const int bottom_inset = (width() < 720 && nav_dock_host_) ? (nav_dock_host_->height() + 6) : 0;
    const int fab_x = cw->width() - apply_fab_->width() - margin;
    const int fab_y = cw->height() - apply_fab_->height() - margin - bottom_inset;
    apply_fab_->move(std::max(12, fab_x), std::max(12, fab_y));
    apply_fab_->raise();

    if (snackbar_pill_) {
        snackbar_pill_->adjustSize();
        int max_w = std::max(180, fab_x - margin - 14);
        int sw = std::min(snackbar_pill_->width(), max_w);
        int sy = fab_y + (apply_fab_->height() - snackbar_pill_->height()) / 2;
        snackbar_pill_->resize(sw, snackbar_pill_->height());
        snackbar_pill_->move(std::max(16, fab_x - sw - 12), sy);
        snackbar_pill_->raise();
    }
}

QWidget* MainWindow::build_nav_dock() {
    nav_dock_host_ = new QWidget();
    nav_host_box_ = new QVBoxLayout(nav_dock_host_);
    nav_host_box_->setContentsMargins(14, 12, 4, 12);
    nav_host_box_->setSpacing(0);

    nav_pill_frame_ = new NavPillFrame();
    nav_pill_frame_->setObjectName("NavPill");
    auto* pill_shadow = new QGraphicsDropShadowEffect(nav_pill_frame_);
    pill_shadow->setBlurRadius(24);
    pill_shadow->setOffset(0, 4);
    pill_shadow->setColor(QColor(0, 0, 0, 90));
    nav_pill_frame_->setGraphicsEffect(pill_shadow);

    struct RailSpec {
        const char* label;
        IconKind icon;
    };
    constexpr std::array<RailSpec, 5> kItems = {{
        {"Controls", IconKind::Mouse},
        {"Lighting", IconKind::Lighting},
        {"Perf", IconKind::Dpi},
        {"Macros", IconKind::Macro},
        {"Device", IconKind::Device},
    }};

    QVector<NavRailButton*> nav_vec;
    nav_vec.reserve(5);
    for (std::size_t i = 0; i < kItems.size(); ++i) {
        auto* btn = new NavRailButton(kItems[i].icon, kItems[i].label);
        nav_buttons_[i] = btn;
        nav_vec.push_back(btn);
        connect(btn, &QAbstractButton::clicked, this, [this, i]() {
            select_nav_tab(static_cast<int>(i));
        });
    }
    nav_pill_frame_->set_buttons(nav_vec);

    nav_host_box_->addWidget(nav_pill_frame_, 0, Qt::AlignCenter);
    return nav_dock_host_;
}

QWidget* MainWindow::build_top_header() {
    auto* wrap = new QWidget();
    header_grid_ = new QGridLayout(wrap);
    header_grid_->setContentsMargins(20, 16, 24, 8);
    header_grid_->setSpacing(10);

    header_left_ = new QWidget();
    auto* hl = new QHBoxLayout(header_left_);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(12);
    page_title_label_ = new QLabel("Controls");
    page_title_label_->setObjectName("PageTitle");
    hl->addWidget(page_title_label_);

    header_right_ = new QWidget();
    auto* hr = new QHBoxLayout(header_right_);
    hr->setContentsMargins(0, 0, 0, 0);
    hr->setSpacing(8);

    theme_dropdown_ = new MaterialDropdown();
    theme_dropdown_->setMinimumWidth(148);
    theme_dropdown_->setMaximumWidth(200);
    theme_dropdown_->setSearchPlaceholder("Search theme...");
    for (AppTheme t : all_app_themes()) {
        theme_dropdown_->addItem(app_theme_label(t), static_cast<int>(t));
    }
    hr->addWidget(theme_dropdown_);

    conn_pill_ = new QLabel("Connecting");
    conn_pill_->setObjectName("StatusPill");
    conn_pill_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    hr->addWidget(conn_pill_);

    header_grid_->addWidget(header_left_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    header_grid_->addWidget(header_right_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
    header_grid_->setColumnStretch(0, 1);

    connect(theme_dropdown_, &MaterialDropdown::currentIndexChanged,
            this, [this](int idx) {
                if (refreshing_ui_ || idx < 0) return;
                const auto& themes = all_app_themes();
                if (static_cast<std::size_t>(idx) >= themes.size()) return;
                set_app_theme(themes[static_cast<std::size_t>(idx)], true);
            });

    return wrap;
}

QWidget* MainWindow::build_controls_page() {
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* container = new QWidget();
    auto* root = new QVBoxLayout(container);
    root->setContentsMargins(20, 10, 24, 90);
    root->setSpacing(14);

    // Compact Profile Presets & Gesture Hint Strip
    auto* preset_sheet = make_m3_sheet("M3Sheet");
    auto* psl = new QVBoxLayout(preset_sheet);
    psl->setContentsMargins(18, 12, 18, 12);
    psl->setSpacing(8);

    auto* p_head = new QHBoxLayout();
    auto* p_title = new QLabel("Profile Presets");
    p_title->setObjectName("SectionTitle");
    auto* tap_hint = new QLabel("Tap any control on the device to remap · Tap outside to close");
    tap_hint->setObjectName("Caption");
    p_head->addWidget(p_title);
    p_head->addStretch(1);
    p_head->addWidget(tap_hint);
    psl->addLayout(p_head);

    auto* p_wrap = new QWidget();
    auto* p_flow = new FlowLayout(p_wrap, 0, 8, 8);
    constexpr std::array<PresetKind, 6> kPresets = {
        PresetKind::Desktop, PresetKind::Fps, PresetKind::Moba,
        PresetKind::Work, PresetKind::HighDpi, PresetKind::OfficialBaseline,
    };
    preset_pills_.clear();
    for (PresetKind pk : kPresets) {
        auto* pb = new QPushButton(preset_short_label(pk));
        pb->setObjectName("PillBtn");
        pb->setIcon(make_icon(preset_icon(pk), QColor("#C4C9D6"), 14));
        pb->setCheckable(true);
        pb->setCursor(Qt::PointingHandCursor);
        p_flow->addWidget(pb);
        preset_pills_.emplace_back(pk, pb);
        connect(pb, &QPushButton::clicked, this, [this, pk]() { apply_preset(pk); });
    }
    psl->addWidget(p_wrap);
    root->addWidget(preset_sheet);

    controls_mouse_host_ = new QWidget();
    auto* cmhl = new QVBoxLayout(controls_mouse_host_);
    cmhl->setContentsMargins(0, 0, 0, 0);
    cmhl->addWidget(mouse_stage_);
    root->addWidget(controls_mouse_host_, 1);

    scroll->setWidget(container);
    return scroll;
}

QWidget* MainWindow::build_lighting_page() {
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* container = new QWidget();
    lighting_split_grid_ = new QGridLayout(container);
    lighting_split_grid_->setContentsMargins(16, 10, 18, 90);
    lighting_split_grid_->setSpacing(14);

    // Left Column: Live Animated Device Preview & Button Response Callout Toggles
    lighting_mouse_host_ = new QWidget();
    auto* lmhl = new QVBoxLayout(lighting_mouse_host_);
    lmhl->setContentsMargins(0, 0, 0, 0);

    // Right Column: Header, Contextual Customizer, Mode Grid
    lighting_right_pane_ = new QWidget();
    auto* root = new QVBoxLayout(lighting_right_pane_);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    // 1. Header + Master Switch
    auto* top_strip = make_m3_sheet("M3Sheet");
    auto* thl = new QHBoxLayout(top_strip);
    thl->setContentsMargins(18, 12, 18, 12);
    thl->setSpacing(12);
    auto* htxt = new QVBoxLayout();
    htxt->setSpacing(2);
    light_header_title_ = new QLabel("Cycle Breathing");
    light_header_title_->setObjectName("SectionTitle");
    light_header_desc_ = new QLabel();
    light_header_desc_->setObjectName("Caption");
    light_header_desc_->setWordWrap(true);
    htxt->addWidget(light_header_title_);
    htxt->addWidget(light_header_desc_);
    thl->addLayout(htxt, 1);

    light_master_switch_ = new MaterialSwitch("Lighting");
    thl->addWidget(light_master_switch_);
    root->addWidget(top_strip);

    // 2. Contextual Customize Card
    light_customize_card_ = make_m3_sheet("M3Sheet");
    auto* cl = new QVBoxLayout(light_customize_card_);
    cl->setContentsMargins(18, 14, 18, 14);
    cl->setSpacing(12);

    // 2a. DPI Stage Selector (shown for DpiStatic / DpiBreathing)
    dpi_stage_colors_section_ = new QWidget();
    auto* dsl = new QHBoxLayout(dpi_stage_colors_section_);
    dsl->setContentsMargins(0, 0, 0, 0);
    dsl->setSpacing(8);
    auto* ds_cap = new QLabel("Edit DPI Stage:");
    ds_cap->setObjectName("Caption");
    dsl->addWidget(ds_cap);
    for (std::size_t s = 0; s < kDpiStageCount; ++s) {
        auto* sb = new QPushButton(QString("S%1").arg(s + 1));
        sb->setObjectName("PillBtn");
        sb->setCheckable(true);
        sb->setCursor(Qt::PointingHandCursor);
        light_dpi_stage_btns_[s] = sb;
        dsl->addWidget(sb);
        connect(sb, &QPushButton::clicked, this, [this, s]() {
            if (refreshing_ui_) return;
            active_profile().active_dpi_stage = static_cast<int>(s);
            focused_dpi_stage_ = static_cast<int>(s);
            explicit_stage_change_ = true;
            save_silently();
            mark_dirty(true);
            sync_ui_from_config();
            schedule_live_dpi_sync();
        });
    }
    dsl->addStretch(1);
    cl->addWidget(dpi_stage_colors_section_);

    // 2b. Custom Effect Sub-Pattern Selector + 7-Slot Hardware Palette
    custom_pattern_section_ = make_m3_sheet("M3SubSheet");
    auto* cpl = new QVBoxLayout(custom_pattern_section_);
    cpl->setContentsMargins(14, 12, 14, 12);
    cpl->setSpacing(10);

    auto* pat_row = new QWidget();
    auto* pat_flow = new FlowLayout(pat_row, 0, 8, 6);
    auto* pat_lbl = new QLabel("Palette Effect:");
    pat_lbl->setObjectName("Caption");
    pat_flow->addWidget(pat_lbl);

    constexpr std::array<std::pair<LightingMode, const char*>, 4> kCustomPatterns = {{
        {LightingMode::CycleBreathing, "Cycle Breathing"},
        {LightingMode::FlowingWater, "Flowing Water"},
        {LightingMode::MonoWater, "Mono Water"},
        {LightingMode::Comet, "Comet Streak"},
    }};
    for (std::size_t i = 0; i < kCustomPatterns.size(); ++i) {
        LightingMode pm = kCustomPatterns[i].first;
        auto* pb = new QPushButton(kCustomPatterns[i].second);
        pb->setObjectName("PillBtn");
        pb->setCheckable(true);
        pb->setCursor(Qt::PointingHandCursor);
        custom_pattern_pills_[i] = {pm, pb};
        pat_flow->addWidget(pb);
        connect(pb, &QPushButton::clicked, this, [this, pm]() {
            if (refreshing_ui_) return;
            auto& prof = active_profile();
            prof.lighting.mode = pm;
            if (const auto* cap = find_mode_capability(pm)) {
                if (cap->direction_mask == 0 ||
                    ((cap->direction_mask & (1U << prof.lighting.direction)) == 0)) {
                    prof.lighting.direction = 0;
                }
                if (!cap->supports_symmetry) prof.lighting.symmetry = false;
            }
            save_silently();
            sync_ui_from_config();
            schedule_live_lighting_sync();
        });
    }
    cpl->addWidget(pat_row);

    palette_section_ = new QWidget();
    auto* psl_pal = new QVBoxLayout(palette_section_);
    psl_pal->setContentsMargins(0, 0, 0, 0);
    psl_pal->setSpacing(8);

    auto* pal_top = new QHBoxLayout();
    auto* pal_cap = new QLabel("Hardware Palette (Slots 1–7 · Check to include in effect)");
    pal_cap->setObjectName("Caption");
    auto* pal_all_btn = new QPushButton("Enable All");
    pal_all_btn->setObjectName("GhostBtn");
    pal_all_btn->setCursor(Qt::PointingHandCursor);
    auto* pal_dpi_btn = new QPushButton("Copy to DPI");
    pal_dpi_btn->setObjectName("GhostBtn");
    pal_dpi_btn->setCursor(Qt::PointingHandCursor);
    pal_top->addWidget(pal_cap, 1);
    pal_top->addWidget(pal_all_btn);
    pal_top->addWidget(pal_dpi_btn);
    psl_pal->addLayout(pal_top);

    auto* pal_slots_host = new QWidget();
    auto* pal_slots_flow = new FlowLayout(pal_slots_host, 0, 8, 8);
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        auto* slot_box = new QWidget();
        auto* sl = new QHBoxLayout(slot_box);
        sl->setContentsMargins(0, 0, 0, 0);
        sl->setSpacing(4);

        auto* en_btn = new QPushButton("✓");
        en_btn->setFixedSize(26, 28);
        en_btn->setCheckable(true);
        en_btn->setCursor(Qt::PointingHandCursor);
        en_btn->setToolTip(QString("Include palette slot %1 in active cycle").arg(i + 1));
        palette_enable_btns_[i] = en_btn;

        auto* sw_btn = new QPushButton(QString::number(i + 1));
        sw_btn->setFixedSize(40, 28);
        sw_btn->setCursor(Qt::PointingHandCursor);
        sw_btn->setToolTip(QString("Edit palette slot %1 color").arg(i + 1));
        palette_swatch_btns_[i] = sw_btn;

        sl->addWidget(en_btn);
        sl->addWidget(sw_btn);
        pal_slots_flow->addWidget(slot_box);

        connect(sw_btn, &QPushButton::clicked, this, [this, i]() {
            selected_palette_slot_ = static_cast<int>(i);
            refresh_lighting_page();
        });
        connect(en_btn, &QPushButton::clicked, this, [this, i]() {
            if (refreshing_ui_) return;
            auto& mask = active_profile().lighting.user_color_mask;
            const std::uint8_t next = static_cast<std::uint8_t>(mask ^ (1U << i));
            if ((next & 0x7FU) == 0) {
                show_status("Keep at least one palette color slot enabled", true);
                refresh_palette_strip();
                return;
            }
            mask = next;
            save_silently();
            sync_ui_from_config();
            schedule_live_lighting_sync();
        });
    }
    psl_pal->addWidget(pal_slots_host);
    cpl->addWidget(palette_section_);
    cl->addWidget(custom_pattern_section_);

    connect(pal_all_btn, &QPushButton::clicked, this, [this]() {
        active_profile().lighting.user_color_mask = 0x7F;
        save_silently();
        sync_ui_from_config();
        schedule_live_lighting_sync();
    });
    connect(pal_dpi_btn, &QPushButton::clicked, this, [this]() {
        auto& prof = active_profile();
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            prof.dpi_stages[i].color = prof.lighting.user_colors[i % kUserColorCount];
        }
        save_silently();
        mark_dirty(true);
        sync_ui_from_config();
        show_status("Copied palette slots 1–6 to DPI stages — tap Apply to save");
    });

    // 2c. Contextual Button Response Helper Controls (when mode == Reactive)
    reactive_section_ = make_m3_sheet("M3SubSheet");
    auto* rxl = new QVBoxLayout(reactive_section_);
    rxl->setContentsMargins(14, 12, 14, 12);
    rxl->setSpacing(8);
    auto* rx_row = new QHBoxLayout();
    reactive_summary_label_ = new QLabel();
    reactive_summary_label_->setObjectName("SubTitle");
    reactive_summary_label_->setWordWrap(true);
    auto* rx_all_btn = new QPushButton("All 6 Buttons");
    rx_all_btn->setObjectName("PillBtn");
    rx_all_btn->setCursor(Qt::PointingHandCursor);
    auto* rx_pri_btn = new QPushButton("Primary 3");
    rx_pri_btn->setObjectName("PillBtn");
    rx_pri_btn->setCursor(Qt::PointingHandCursor);
    rx_row->addWidget(reactive_summary_label_, 1);
    rx_row->addWidget(rx_pri_btn);
    rx_row->addWidget(rx_all_btn);
    rxl->addLayout(rx_row);
    cl->addWidget(reactive_section_);

    connect(rx_all_btn, &QPushButton::clicked, this, [this]() {
        active_profile().lighting.react_button_mask = 0x3F;
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        refresh_lighting_page();
        schedule_live_lighting_sync();
    });
    connect(rx_pri_btn, &QPushButton::clicked, this, [this]() {
        active_profile().lighting.react_button_mask = 0x07;  // Left, Right, Middle
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        refresh_lighting_page();
        schedule_live_lighting_sync();
    });

    // 2d. Discrete Hardware Color Picker (shown for Static Color, Palette Slots, or DPI Sync)
    color_picker_section_ = new QWidget();
    auto* cpl_pick = new QVBoxLayout(color_picker_section_);
    cpl_pick->setContentsMargins(0, 0, 0, 0);
    lighting_color_picker_ = new HardwareColorPicker(active_spec_.lighting.color_depth);
    configure_color_picker(lighting_color_picker_, active_spec_.lighting);
    cpl_pick->addWidget(lighting_color_picker_);
    cl->addWidget(color_picker_section_);

    // 2e. Brightness / Speed / Direction / Symmetry
    lighting_sliders_col_ = new QWidget();
    auto* sl_flow = new FlowLayout(lighting_sliders_col_, 0, 18, 10);

    brightness_section_ = new QWidget();
    brightness_section_->setMinimumWidth(210);
    auto* bl = new QHBoxLayout(brightness_section_);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(10);
    bl->addWidget(new QLabel("Brightness:"));
    brightness_slider_ = new TapSeekSlider(Qt::Horizontal);
    brightness_slider_->setRange(0, 7);
    brightness_val_label_ = new QLabel("6");
    brightness_val_label_->setMinimumWidth(18);
    bl->addWidget(brightness_slider_, 1);
    bl->addWidget(brightness_val_label_);
    sl_flow->addWidget(brightness_section_);

    speed_section_ = new QWidget();
    speed_section_->setMinimumWidth(210);
    auto* spl = new QHBoxLayout(speed_section_);
    spl->setContentsMargins(0, 0, 0, 0);
    spl->setSpacing(10);
    spl->addWidget(new QLabel("Speed:"));
    light_speed_slider_ = new TapSeekSlider(Qt::Horizontal);
    light_speed_slider_->setRange(0, 5);
    light_speed_val_label_ = new QLabel("3");
    light_speed_val_label_->setMinimumWidth(18);
    spl->addWidget(light_speed_slider_, 1);
    spl->addWidget(light_speed_val_label_);
    sl_flow->addWidget(speed_section_);

    direction_section_ = new QWidget();
    auto* dl = new QHBoxLayout(direction_section_);
    dl->setContentsMargins(0, 0, 0, 0);
    dl->setSpacing(6);
    auto* dir_lbl = new QLabel("Direction:");
    dir_lbl->setObjectName("Caption");
    dl->addWidget(dir_lbl);
    constexpr std::array<const char*, 4> kDirLabels = {
        "Clockwise", "Counter-CW", "Two-way", "Overwrite",
    };
    for (int d = 0; d < 4; ++d) {
        auto* db = new QPushButton(kDirLabels[static_cast<std::size_t>(d)]);
        db->setObjectName("PillBtn");
        db->setCheckable(true);
        db->setCursor(Qt::PointingHandCursor);
        direction_pills_[static_cast<std::size_t>(d)] = db;
        dl->addWidget(db);
        connect(db, &QPushButton::clicked, this, [this, d]() {
            if (refreshing_ui_) return;
            active_profile().lighting.direction = d;
            save_silently();
            sync_ui_from_config();
            schedule_live_lighting_sync();
        });
    }
    sl_flow->addWidget(direction_section_);

    symmetry_section_ = new QWidget();
    auto* syml = new QHBoxLayout(symmetry_section_);
    syml->setContentsMargins(0, 0, 0, 0);
    symmetry_switch_ = new MaterialSwitch("Symmetry");
    syml->addWidget(symmetry_switch_);
    sl_flow->addWidget(symmetry_section_);

    cl->addWidget(lighting_sliders_col_);
    root->addWidget(light_customize_card_);

    // 3. Hardware-Matched Lighting Mode Cards Grid (generated from active DeviceSpec)
    auto* cards_sheet = make_m3_sheet("M3Sheet");
    auto* csl = new QVBoxLayout(cards_sheet);
    csl->setContentsMargins(18, 16, 18, 18);
    csl->setSpacing(12);

    auto* c_head = new QHBoxLayout();
    auto* c_title = new QLabel("Lighting Effects");
    c_title->setObjectName("SectionTitle");
    auto* c_sub = new QLabel("Hardware EEPROM presets");
    c_sub->setObjectName("Caption");
    c_head->addWidget(c_title);
    c_head->addStretch(1);
    c_head->addWidget(c_sub);
    csl->addLayout(c_head);

    lighting_cards_host_ = new QWidget();
    lighting_cards_grid_ = new QGridLayout(lighting_cards_host_);
    lighting_cards_grid_->setContentsMargins(0, 0, 0, 0);
    lighting_cards_grid_->setSpacing(10);

    lighting_cards_.clear();
    for (const auto& mcap : active_spec_.lighting.modes) {
        if (mcap.mode == LightingMode::Off) continue;
        LightingMode mode = mcap.mode;
        auto* card = new LightingPreviewCard(mode, false);
        lighting_cards_.push_back(card);
        connect(card, &QPushButton::clicked, this, [this, mode, mcap]() {
            if (refreshing_ui_) return;
            auto& prof = active_profile();
            prof.custom_color_active = false;
            prof.lighting.mode = mode;
            if (mcap.direction_mask == 0 ||
                ((mcap.direction_mask & (1U << prof.lighting.direction)) == 0)) {
                prof.lighting.direction = 0;
            }
            if (!mcap.supports_symmetry) {
                prof.lighting.symmetry = false;
            }
            last_active_lighting_mode_ = mode;
            if (prof.lighting.brightness == 0) {
                prof.lighting.brightness = 5;
            }
            save_silently();
            sync_ui_from_config();
            schedule_live_lighting_sync();
        });
    }
    reflow_lighting_grid(540);
    csl->addWidget(lighting_cards_host_);
    root->addWidget(cards_sheet);
    root->addStretch(1);

    lighting_split_grid_->addWidget(lighting_mouse_host_, 0, 0);
    lighting_split_grid_->addWidget(lighting_right_pane_, 0, 1);
    scroll->setWidget(container);

    connect(light_master_switch_, &QAbstractButton::toggled, this, [this](bool on) {
        if (refreshing_ui_) return;
        auto& prof = active_profile();
        if (!on) {
            if (prof.lighting.mode != LightingMode::Off) {
                last_active_lighting_mode_ = prof.lighting.mode;
            }
            prof.lighting.mode = LightingMode::Off;
        } else {
            if (prof.lighting.mode == LightingMode::Off) {
                prof.lighting.mode = (last_active_lighting_mode_ == LightingMode::Off)
                                         ? LightingMode::CycleBreathing
                                         : last_active_lighting_mode_;
            }
            if (prof.lighting.brightness == 0) prof.lighting.brightness = 5;
        }
        save_silently();
        sync_ui_from_config();
        schedule_live_lighting_sync();
    });

    auto handle_color_pick = [this](const QColor& col, bool commit) {
        if (refreshing_ui_ || !col.isValid()) return;
        std::string hex = quantize_to_4bit_hex(col.name(QColor::HexRgb).toStdString());
        auto& prof = active_profile();
        int hw_slot = 0;
        const char* target_kind = "lighting";
        if (mode_is_dpi_sync(prof.lighting.mode)) {
            hw_slot = prof.active_dpi_stage;
            target_kind = "dpi_stage_from_lighting";
            prof.dpi_stages[static_cast<std::size_t>(prof.active_dpi_stage)].color = hex;
            if (commit) mark_dirty(true);
            refresh_dpi_page();
        } else if (const auto* cap = find_mode_capability(prof.lighting.mode);
                   cap && cap->supports_user_palette) {
            std::size_t slot = static_cast<std::size_t>(
                std::clamp(selected_palette_slot_, 0, static_cast<int>(kUserColorCount) - 1));
            hw_slot = static_cast<int>(std::min<std::size_t>(slot, kDpiStageCount - 1));
            target_kind = "palette_slot";
            prof.lighting.user_colors[slot] = hex;
            prof.lighting.user_color_mask |= static_cast<std::uint8_t>(1U << slot);
            refresh_palette_strip();
        } else {
            prof.lighting.color = hex;
        }
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(prof);
        for (auto* card : lighting_cards_) {
            card->set_context(prof, card->mode() == prof.lighting.mode, mouse_finish_, hid_connected_);
        }
        if (commit) {
            record_color_selection(lighting_color_picker_, prof, target_kind, hw_slot,
                                   QColor(QString::fromStdString(hex)));
        }
        schedule_live_lighting_sync();
    };
    connect(lighting_color_picker_, &HardwareColorPicker::color_changing,
            this, [handle_color_pick](const QColor& c) { handle_color_pick(c, false); });
    connect(lighting_color_picker_, &HardwareColorPicker::color_committed,
            this, [handle_color_pick](const QColor& c) { handle_color_pick(c, true); });

    connect(brightness_slider_, &QSlider::valueChanged, this, [this](int val) {
        brightness_val_label_->setText(QString::number(val));
        if (refreshing_ui_) return;
        active_profile().lighting.brightness = val;
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        for (auto* card : lighting_cards_) {
            card->set_context(active_profile(), card->mode() == active_profile().lighting.mode,
                              mouse_finish_, hid_connected_);
        }
        schedule_live_lighting_sync();
    });

    connect(light_speed_slider_, &QSlider::valueChanged, this, [this](int val) {
        light_speed_val_label_->setText(QString::number(val));
        if (refreshing_ui_) return;
        active_profile().lighting.speed = val;
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        for (auto* card : lighting_cards_) {
            card->set_context(active_profile(), card->mode() == active_profile().lighting.mode,
                              mouse_finish_, hid_connected_);
        }
        schedule_live_lighting_sync();
    });

    connect(symmetry_switch_, &QAbstractButton::toggled, this, [this](bool checked) {
        if (refreshing_ui_) return;
        active_profile().lighting.symmetry = checked;
        save_silently();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        for (auto* card : lighting_cards_) {
            card->set_context(active_profile(), card->mode() == active_profile().lighting.mode,
                              mouse_finish_, hid_connected_);
        }
        schedule_live_lighting_sync();
    });

    return scroll;
}

void MainWindow::reflow_lighting_grid(int available_width) {
    if (!lighting_cards_grid_ || lighting_cards_.empty()) return;
    int cols = 3;
    if (available_width < 410) cols = 2;
    else if (available_width > 740) cols = 4;

    if (cols == current_card_cols_ &&
        lighting_cards_grid_->count() == static_cast<int>(lighting_cards_.size())) {
        return;
    }
    current_card_cols_ = cols;

    for (auto* card : lighting_cards_) {
        lighting_cards_grid_->removeWidget(card);
    }
    for (int c = 0; c < 4; ++c) {
        lighting_cards_grid_->setColumnStretch(c, c < cols ? 1 : 0);
    }
    for (std::size_t i = 0; i < lighting_cards_.size(); ++i) {
        lighting_cards_grid_->addWidget(lighting_cards_[i],
                                        static_cast<int>(i / static_cast<std::size_t>(cols)),
                                        static_cast<int>(i % static_cast<std::size_t>(cols)));
    }
}

QWidget* MainWindow::build_dpi_page() {
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* container = new QWidget();
    auto* root = new QVBoxLayout(container);
    root->setContentsMargins(20, 10, 24, 90);
    root->setSpacing(16);

    // 1. Sensor Model Strip
    auto* sensor_sheet = make_m3_sheet("M3Sheet");
    auto* sh_l = new QHBoxLayout(sensor_sheet);
    sh_l->setContentsMargins(18, 12, 18, 12);
    sh_l->setSpacing(12);
    dpi_sensor_label_ = new QLabel("Wired · Instant A825 (600–12,800 DPI)");
    dpi_sensor_label_->setStyleSheet("font-size: 14px; font-weight: 700;");
    sh_l->addWidget(dpi_sensor_label_, 1);

    sim_sensor_toggle_wrap_ = new QWidget();
    auto* sim_l = new QHBoxLayout(sim_sensor_toggle_wrap_);
    sim_l->setContentsMargins(0, 0, 0, 0);
    sim_l->setSpacing(6);
    sim_a825_btn_ = new QPushButton("Wired A825");
    sim_a825_btn_->setObjectName("PillBtn");
    sim_a825_btn_->setCheckable(true);
    sim_s203_btn_ = new QPushButton("Wireless S203");
    sim_s203_btn_->setObjectName("PillBtn");
    sim_s203_btn_->setCheckable(true);
    sim_l->addWidget(sim_a825_btn_);
    sim_l->addWidget(sim_s203_btn_);
    sh_l->addWidget(sim_sensor_toggle_wrap_);
    root->addWidget(sensor_sheet);

    // 2. Main DPI Split: Vertical Stage Selector (Left) | Value + Discrete Color Picker (Right)
    dpi_split_grid_ = new QGridLayout();
    dpi_split_grid_->setContentsMargins(0, 0, 0, 0);
    dpi_split_grid_->setSpacing(16);

    dpi_stages_col_ = make_m3_sheet("M3Sheet");
    auto* vsl = new QVBoxLayout(dpi_stages_col_);
    vsl->setContentsMargins(14, 16, 14, 16);
    vsl->setSpacing(8);
    auto* vs_title = new QLabel("DPI Stages");
    vs_title->setObjectName("SectionTitle");
    vsl->addWidget(vs_title);

    for (std::size_t s = 0; s < kDpiStageCount; ++s) {
        auto* row_btn = new QPushButton();
        row_btn->setObjectName("StageRowBtn");
        row_btn->setCheckable(true);
        row_btn->setCursor(Qt::PointingHandCursor);
        row_btn->setMinimumHeight(46);
        dpi_stage_rows_[s] = row_btn;
        vsl->addWidget(row_btn);
        connect(row_btn, &QPushButton::clicked, this, [this, s]() {
            if (refreshing_ui_) return;
            focused_dpi_stage_ = static_cast<int>(s);
            auto& prof = active_profile();
            if (prof.dpi_stages[s].enabled && prof.active_dpi_stage != static_cast<int>(s)) {
                prof.active_dpi_stage = static_cast<int>(s);
                explicit_stage_change_ = true;
                save_silently();
                schedule_live_dpi_sync();
                if (mouse_widget_) mouse_widget_->set_profile(prof);
                refresh_lighting_page();
            }
            refresh_dpi_page();
        });
    }
    vsl->addStretch(1);

    dpi_editor_col_ = make_m3_sheet("M3Sheet");
    auto* edl = new QVBoxLayout(dpi_editor_col_);
    edl->setContentsMargins(20, 18, 20, 20);
    edl->setSpacing(14);

    auto* ed_top = new QHBoxLayout();
    auto* ed_head = new QVBoxLayout();
    dpi_stage_title_ = new QLabel("Stage 2");
    dpi_stage_title_->setObjectName("SectionTitle");
    dpi_stage_value_big_ = new QLabel("1200 DPI");
    dpi_stage_value_big_->setObjectName("BigStat");
    ed_head->addWidget(dpi_stage_title_);
    ed_head->addWidget(dpi_stage_value_big_);
    ed_top->addLayout(ed_head);
    ed_top->addStretch(1);

    dpi_activate_btn_ = new QPushButton("Set Active on Mouse");
    dpi_activate_btn_->setObjectName("TonalBtn");
    dpi_activate_btn_->setCursor(Qt::PointingHandCursor);
    ed_top->addWidget(dpi_activate_btn_);

    dpi_stage_enabled_switch_ = new MaterialSwitch("Enabled");
    ed_top->addWidget(dpi_stage_enabled_switch_);
    edl->addLayout(ed_top);

    auto* sl_row = new QHBoxLayout();
    sl_row->setSpacing(12);
    dpi_stage_slider_ = new TapSeekSlider(Qt::Horizontal);
    dpi_stage_dropdown_ = new MaterialDropdown();
    dpi_stage_dropdown_->setMinimumWidth(134);
    dpi_stage_dropdown_->setSearchPlaceholder("Search DPI...");
    sl_row->addWidget(dpi_stage_slider_, 1);
    sl_row->addWidget(dpi_stage_dropdown_);
    edl->addLayout(sl_row);

    auto* col_sep_lbl = new QLabel("Stage Indicator Color");
    col_sep_lbl->setObjectName("Caption");
    edl->addWidget(col_sep_lbl);

    dpi_color_picker_ = new HardwareColorPicker(active_spec_.lighting.color_depth);
    configure_color_picker(dpi_color_picker_, active_spec_.lighting);
    edl->addWidget(dpi_color_picker_);

    dpi_stage_led_hint_ = new QLabel();
    dpi_stage_led_hint_->setObjectName("Caption");
    dpi_stage_led_hint_->setWordWrap(true);
    edl->addWidget(dpi_stage_led_hint_);
    edl->addStretch(1);

    dpi_split_grid_->addWidget(dpi_stages_col_, 0, 0);
    dpi_split_grid_->addWidget(dpi_editor_col_, 0, 1);
    root->addLayout(dpi_split_grid_);

    // 3. Real Performance Controls: Polling Rate, Double-Click Hardware Timer, Rapid-Fire, Wheel Scroll
    auto* timing_sheet = make_m3_sheet("M3Sheet");
    auto* tml = new QVBoxLayout(timing_sheet);
    tml->setContentsMargins(20, 16, 20, 18);
    tml->setSpacing(14);
    auto* tm_title = new QLabel("Polling Rate & Timing");
    tm_title->setObjectName("SectionTitle");
    tml->addWidget(tm_title);

    auto* rate_row = new QHBoxLayout();
    rate_row->setSpacing(8);
    auto* rate_cap = new QLabel("USB Report Rate:");
    rate_cap->setObjectName("Caption");
    rate_row->addWidget(rate_cap);
    for (std::size_t k = 0; k < kPollingRates.size(); ++k) {
        auto* pb = new QPushButton(QString("%1 Hz").arg(kPollingRates[k]));
        pb->setObjectName("PillBtn");
        pb->setCheckable(true);
        pb->setCursor(Qt::PointingHandCursor);
        polling_pills_[k] = pb;
        rate_row->addWidget(pb);
        int rate = kPollingRates[k];
        connect(pb, &QPushButton::clicked, this, [this, rate]() {
            if (refreshing_ui_) return;
            active_profile().polling_rate = rate;
            save_silently();
            mark_dirty(true);
            refresh_dpi_page();
            schedule_live_dpi_sync();
        });
    }
    rate_row->addStretch(1);
    tml->addLayout(rate_row);

    auto* tm_grid = new QGridLayout();
    tm_grid->setHorizontalSpacing(14);
    tm_grid->setVerticalSpacing(10);

    auto make_timing_row = [&](int row_idx, const QString& title, TapSeekSlider*& slider,
                               QSpinBox*& spin, int lo, int hi, const QString& suf) {
        auto* lbl = new QLabel(title);
        lbl->setObjectName("Caption");
        slider = new TapSeekSlider(Qt::Horizontal);
        slider->setRange(lo, hi);
        spin = new QSpinBox();
        spin->setRange(lo, hi);
        spin->setSuffix(suf);
        spin->setMinimumWidth(98);
        tm_grid->addWidget(lbl, row_idx, 0);
        tm_grid->addWidget(slider, row_idx, 1);
        tm_grid->addWidget(spin, row_idx, 2);
    };

    make_timing_row(0, "Double-Click Timer (0x001A):", double_click_slider_, double_click_spin_,
                    kDoubleClickMinMs, kDoubleClickMaxMs, " ms");
    make_timing_row(1, "Rapid-Fire Repeat (0x07 0x17):", fire_interval_slider_, fire_interval_spin_,
                    10, 1000, " ms");
    make_timing_row(2, "Wheel Scroll Multiplier (Host):", scroll_slider_, scroll_spin_,
                    1, 10, " lines");
    tm_grid->setColumnStretch(1, 1);
    tml->addLayout(tm_grid);

    root->addWidget(timing_sheet);
    root->addStretch(1);

    scroll->setWidget(container);

    connect(sim_a825_btn_, &QPushButton::clicked, this, [this]() {
        sim_wireless_ = false;
        active_sensor_ = SensorModel::InstantA825Wired;
        refresh_dpi_page();
        update_connection_ui();
    });
    connect(sim_s203_btn_, &QPushButton::clicked, this, [this]() {
        sim_wireless_ = true;
        active_sensor_ = SensorModel::InstantS203Wireless;
        refresh_dpi_page();
        update_connection_ui();
    });

    connect(dpi_activate_btn_, &QPushButton::clicked, this, [this]() {
        const std::size_t s = static_cast<std::size_t>(focused_dpi_stage_);
        const bool was_enabled = active_profile().dpi_stages[s].enabled;
        active_profile().dpi_stages[s].enabled = true;
        active_profile().active_dpi_stage = static_cast<int>(s);
        explicit_stage_change_ = true;
        save_silently();
        if (!was_enabled) {
            mark_dirty(true);
        }
        schedule_live_dpi_sync();
        sync_ui_from_config();
    });

    connect(dpi_stage_enabled_switch_, &QAbstractButton::toggled, this, [this](bool checked) {
        if (refreshing_ui_) return;
        const std::size_t s = static_cast<std::size_t>(focused_dpi_stage_);
        if (!checked) {
            int enabled_cnt = 0;
            for (const auto& st : active_profile().dpi_stages) {
                if (st.enabled) ++enabled_cnt;
            }
            if (enabled_cnt <= 1) {
                QSignalBlocker blk(dpi_stage_enabled_switch_);
                dpi_stage_enabled_switch_->setChecked(true);
                show_status("At least one DPI stage must remain enabled", true);
                return;
            }
        }
        active_profile().dpi_stages[s].enabled = checked;
        if (!checked && active_profile().active_dpi_stage == static_cast<int>(s)) {
            for (std::size_t j = 0; j < kDpiStageCount; ++j) {
                if (active_profile().dpi_stages[j].enabled) {
                    active_profile().active_dpi_stage = static_cast<int>(j);
                    explicit_stage_change_ = true;
                    break;
                }
            }
        }
        save_silently();
        mark_dirty(true);
        sync_ui_from_config();
        schedule_live_dpi_sync();
    });

    connect(dpi_stage_slider_, &QSlider::valueChanged, this, [this](int idx) {
        if (refreshing_ui_ || idx < 0) return;
        auto steps = active_dpi_steps();
        if (static_cast<std::size_t>(idx) >= steps.size()) return;
        const std::size_t s = static_cast<std::size_t>(focused_dpi_stage_);
        active_profile().dpi_stages[s].value = steps[static_cast<std::size_t>(idx)];
        save_silently();
        mark_dirty(true);
        refresh_dpi_page();
        schedule_live_dpi_sync();
    });

    connect(dpi_stage_dropdown_, &MaterialDropdown::currentIndexChanged,
            this, [this](int idx) {
                if (refreshing_ui_ || idx < 0) return;
                auto steps = active_dpi_steps();
                if (static_cast<std::size_t>(idx) >= steps.size()) return;
                const std::size_t s = static_cast<std::size_t>(focused_dpi_stage_);
                active_profile().dpi_stages[s].value = steps[static_cast<std::size_t>(idx)];
                save_silently();
                mark_dirty(true);
                refresh_dpi_page();
                schedule_live_dpi_sync();
            });

    auto on_stage_color = [this](const QColor& col, bool commit) {
        if (refreshing_ui_ || !col.isValid()) return;
        const std::size_t s = static_cast<std::size_t>(focused_dpi_stage_);
        const std::string hex = quantize_to_4bit_hex(col.name(QColor::HexRgb).toStdString());
        active_profile().dpi_stages[s].color = hex;
        save_silently();
        if (commit) {
            mark_dirty(true);
            record_color_selection(dpi_color_picker_, active_profile(), "dpi_stage",
                                   focused_dpi_stage_, QColor(QString::fromStdString(hex)));
            schedule_live_dpi_sync();
        }
        refresh_dpi_page();
        if (mouse_widget_) mouse_widget_->set_profile(active_profile());
        refresh_lighting_page();
        if (!commit && mode_is_dpi_sync(active_profile().lighting.mode) &&
            focused_dpi_stage_ == active_profile().active_dpi_stage) {
            schedule_live_lighting_sync();
        }
    };
    connect(dpi_color_picker_, &HardwareColorPicker::color_changing,
            this, [on_stage_color](const QColor& c) { on_stage_color(c, false); });
    connect(dpi_color_picker_, &HardwareColorPicker::color_committed,
            this, [on_stage_color](const QColor& c) { on_stage_color(c, true); });

    auto wire_timing_pair = [this](TapSeekSlider* slider, QSpinBox* spin, auto getter_setter) {
        connect(slider, &QSlider::valueChanged, this, [this, spin, getter_setter](int val) {
            if (refreshing_ui_) return;
            refreshing_ui_ = true;
            spin->setValue(val);
            refreshing_ui_ = false;
            getter_setter(val);
            save_silently();
            mark_dirty(true);
        });
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this,
                [this, slider, getter_setter](int val) {
                    if (refreshing_ui_) return;
                    refreshing_ui_ = true;
                    slider->setValue(val);
                    refreshing_ui_ = false;
                    getter_setter(val);
                    save_silently();
                    mark_dirty(true);
                });
    };
    wire_timing_pair(double_click_slider_, double_click_spin_, [this](int v) {
        active_profile().double_click_ms = v;
        schedule_live_dpi_sync();
    });
    wire_timing_pair(fire_interval_slider_, fire_interval_spin_, [this](int v) {
        active_profile().fire_interval_ms = v;
    });
    wire_timing_pair(scroll_slider_, scroll_spin_, [this](int v) {
        active_profile().scroll_speed = v;
        schedule_input_service_sync();
    });

    return scroll;
}

QWidget* MainWindow::build_macros_page() {
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* container = new QWidget();
    macros_grid_ = new QGridLayout(container);
    macros_grid_->setContentsMargins(20, 10, 24, 90);
    macros_grid_->setSpacing(18);

    macros_left_pane_ = make_m3_sheet("M3Sheet");
    auto* ml = new QVBoxLayout(macros_left_pane_);
    ml->setContentsMargins(18, 18, 18, 18);
    ml->setSpacing(12);
    auto* m_head = new QHBoxLayout();
    auto* m_title = new QLabel("Macros");
    m_title->setObjectName("SectionTitle");
    auto* add_btn = new QPushButton("New");
    add_btn->setObjectName("TonalBtn");
    add_btn->setIcon(make_icon(IconKind::Add, QColor("#D3E3FD"), 14));
    auto* del_btn = new QPushButton("Delete");
    del_btn->setObjectName("GhostBtn");
    m_head->addWidget(m_title);
    m_head->addStretch(1);
    m_head->addWidget(add_btn);
    m_head->addWidget(del_btn);
    ml->addLayout(m_head);

    macro_list_stack_ = new QStackedWidget();
    auto* empty_m = new QWidget();
    auto* eml = new QVBoxLayout(empty_m);
    eml->setContentsMargins(12, 28, 12, 28);
    auto* em_lbl = new QLabel("No saved macros yet.\nTap New to create one.");
    em_lbl->setObjectName("SubTitle");
    em_lbl->setAlignment(Qt::AlignCenter);
    em_lbl->setWordWrap(true);
    eml->addStretch(1);
    eml->addWidget(em_lbl);
    eml->addStretch(1);
    macro_list_stack_->addWidget(empty_m);

    macro_list_ = new QListWidget();
    macro_list_stack_->addWidget(macro_list_);
    ml->addWidget(macro_list_stack_, 1);

    macros_right_pane_ = make_m3_sheet("M3Sheet");
    auto* r_outer = new QVBoxLayout(macros_right_pane_);
    r_outer->setContentsMargins(20, 18, 20, 20);

    macro_editor_stack_ = new QStackedWidget();
    auto* no_sel = new QWidget();
    auto* nsl = new QVBoxLayout(no_sel);
    auto* nsl_lbl = new QLabel("Select or create a macro to record keystrokes, clicks, and timings.");
    nsl_lbl->setObjectName("SubTitle");
    nsl_lbl->setWordWrap(true);
    nsl_lbl->setAlignment(Qt::AlignCenter);
    nsl->addStretch(1);
    nsl->addWidget(nsl_lbl);
    nsl->addStretch(1);
    macro_editor_stack_->addWidget(no_sel);

    auto* editor_inner = new QWidget();
    auto* el = new QVBoxLayout(editor_inner);
    el->setContentsMargins(0, 0, 0, 0);
    el->setSpacing(12);

    auto* meta_wrap = new QWidget();
    auto* meta_flow = new FlowLayout(meta_wrap, 0, 8, 8);
    macro_name_edit_ = new QLineEdit();
    macro_name_edit_->setPlaceholderText("Macro name");
    macro_name_edit_->setMinimumWidth(160);
    macro_repeat_dropdown_ = new MaterialDropdown();
    macro_repeat_dropdown_->addItem("Once", "once");
    macro_repeat_dropdown_->addItem("Repeat N times", "count");
    macro_repeat_dropdown_->addItem("While held", "while_pressed");
    macro_repeat_dropdown_->addItem("Toggle on press", "toggle");
    macro_repeat_dropdown_->setMinimumWidth(145);
    macro_repeat_count_spin_ = new QSpinBox();
    macro_repeat_count_spin_->setRange(1, 255);
    record_btn_ = new QPushButton("Record Live Sequence");
    record_btn_->setObjectName("RecordBtn");
    record_btn_->setIcon(make_icon(IconKind::Record, QColor("#E6E8EE"), 14));
    record_btn_->setCheckable(true);
    meta_flow->addWidget(macro_name_edit_);
    meta_flow->addWidget(macro_repeat_dropdown_);
    meta_flow->addWidget(macro_repeat_count_spin_);
    meta_flow->addWidget(record_btn_);
    el->addWidget(meta_wrap);

    auto* ev_wrap = new QWidget();
    auto* ev_flow = new FlowLayout(ev_wrap, 0, 8, 8);
    event_kind_dropdown_ = new MaterialDropdown();
    event_kind_dropdown_->addItem("Key down", "key_down");
    event_kind_dropdown_->addItem("Key up", "key_up");
    event_kind_dropdown_->addItem("Mouse down", "mouse_down");
    event_kind_dropdown_->addItem("Mouse up", "mouse_up");
    event_kind_dropdown_->addItem("Wheel", "wheel");
    event_kind_dropdown_->setMinimumWidth(132);

    event_value_dropdown_ = new MaterialDropdown();
    event_value_dropdown_->setEditable(true);
    event_value_dropdown_->setSearchPlaceholder("Search or type KEY_...");
    event_value_dropdown_->addItems({"KEY_A", "KEY_C", "KEY_V", "KEY_W", "KEY_SPACE",
                                     "KEY_ENTER", "KEY_LEFTCTRL", "KEY_LEFTSHIFT",
                                     "BTN_LEFT", "BTN_RIGHT", "1", "-1"});
    event_value_dropdown_->setMinimumWidth(145);

    event_delay_spin_ = new QSpinBox();
    event_delay_spin_->setRange(0, 60000);
    event_delay_spin_->setValue(20);
    event_delay_spin_->setSuffix(" ms");
    auto* add_ev_btn = new QPushButton("Add Event");
    add_ev_btn->setObjectName("TonalBtn");
    auto* tap_key_btn = new QPushButton("+ Key Tap");
    ev_flow->addWidget(event_kind_dropdown_);
    ev_flow->addWidget(event_value_dropdown_);
    ev_flow->addWidget(event_delay_spin_);
    ev_flow->addWidget(add_ev_btn);
    ev_flow->addWidget(tap_key_btn);
    el->addWidget(ev_wrap);

    macro_events_table_ = new QTableWidget(0, 4);
    macro_events_table_->setHorizontalHeaderLabels({"#", "Kind", "Value", "Delay (ms)"});
    macro_events_table_->verticalHeader()->setVisible(false);
    macro_events_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    macro_events_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    macro_events_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    macro_events_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    macro_events_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    macro_events_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    macro_events_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    macro_events_table_->setMinimumHeight(240);
    el->addWidget(macro_events_table_, 1);

    auto* row_acts = new QHBoxLayout();
    auto* up_btn = new QPushButton("Move Up");
    auto* down_btn = new QPushButton("Move Down");
    auto* rem_ev_btn = new QPushButton("Remove");
    auto* clr_ev_btn = new QPushButton("Clear All");
    clr_ev_btn->setObjectName("GhostBtn");
    row_acts->addWidget(up_btn);
    row_acts->addWidget(down_btn);
    row_acts->addWidget(rem_ev_btn);
    row_acts->addStretch(1);
    row_acts->addWidget(clr_ev_btn);
    el->addLayout(row_acts);

    macro_editor_stack_->addWidget(editor_inner);
    r_outer->addWidget(macro_editor_stack_);

    macros_grid_->addWidget(macros_left_pane_, 0, 0);
    macros_grid_->addWidget(macros_right_pane_, 0, 1);
    scroll->setWidget(container);

    connect(macro_list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (refreshing_ui_) return;
        selected_macro_ = row;
        refresh_macro_events_table();
        macro_editor_stack_->setCurrentIndex(
            (selected_macro_ >= 0 && selected_macro_ < static_cast<int>(config_.macros.size())) ? 1 : 0);
    });
    connect(add_btn, &QPushButton::clicked, this, [this]() {
        if (config_.macros.size() >= kMacroLimit) {
            show_status("Maximum 12 macros allowed", true);
            return;
        }
        Macro m;
        m.name = "Macro " + std::to_string(config_.macros.size() + 1);
        config_.macros.push_back(std::move(m));
        selected_macro_ = static_cast<int>(config_.macros.size()) - 1;
        save_silently();
        mark_dirty(true);
        refresh_macros_page();
        refresh_macro_events_table();
    });
    connect(del_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        std::size_t idx = static_cast<std::size_t>(selected_macro_);
        config_.macros.erase(config_.macros.begin() + static_cast<std::ptrdiff_t>(idx));
        for (auto& prof : config_.profiles) {
            for (auto& b : prof.buttons) {
                if (b.kind != ActionKind::Macro) continue;
                std::size_t m_idx = static_cast<std::size_t>(std::stoul(b.action));
                if (m_idx == idx) b = ButtonBinding{ActionKind::Disabled, "disabled", "Disabled"};
                else if (m_idx > idx) b.action = std::to_string(m_idx - 1);
            }
        }
        selected_macro_ = config_.macros.empty() ? -1 : 0;
        save_silently();
        mark_dirty(true);
        sync_ui_from_config();
        schedule_input_service_sync();
    });
    connect(macro_name_edit_, &QLineEdit::textEdited, this, [this](const QString& text) {
        if (refreshing_ui_ || selected_macro_ < 0 ||
            selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        std::string nm = text.trimmed().toStdString();
        if (!nm.empty()) {
            auto& macro = config_.macros[static_cast<std::size_t>(selected_macro_)];
            macro.name = nm;
            save_silently();
            if (macro_list_ && selected_macro_ < macro_list_->count()) {
                macro_list_->item(selected_macro_)
                    ->setText(QString("%1 (%2 events)")
                                  .arg(QString::fromStdString(macro.name))
                                  .arg(macro.events.size()));
            }
        }
    });
    connect(macro_repeat_dropdown_, &MaterialDropdown::currentIndexChanged,
            this, [this](int idx) {
                if (refreshing_ui_ || idx < 0 || selected_macro_ < 0 ||
                    selected_macro_ >= static_cast<int>(config_.macros.size())) return;
                config_.macros[static_cast<std::size_t>(selected_macro_)].repeat =
                    macro_repeat_dropdown_->itemData(idx).toString().toStdString();
                save_silently();
                mark_dirty(true);
                schedule_input_service_sync();
            });
    connect(macro_repeat_count_spin_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int val) {
                if (refreshing_ui_ || selected_macro_ < 0 ||
                    selected_macro_ >= static_cast<int>(config_.macros.size())) return;
                config_.macros[static_cast<std::size_t>(selected_macro_)].repeat_count = val;
                save_silently();
                mark_dirty(true);
                schedule_input_service_sync();
            });
    connect(add_ev_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        MacroEvent ev;
        ev.kind = event_kind_dropdown_->currentData().toString().toStdString();
        ev.value = event_value_dropdown_->currentText().trimmed().toStdString();
        ev.delay_ms = event_delay_spin_->value();
        try {
            ev.validate();
        } catch (const std::exception& ex) {
            show_status(ex.what(), true);
            return;
        }
        config_.macros[static_cast<std::size_t>(selected_macro_)].events.push_back(std::move(ev));
        save_silently();
        mark_dirty(true);
        refresh_macro_events_table();
        refresh_macros_page();
        schedule_input_service_sync();
    });
    connect(tap_key_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        std::string val = event_value_dropdown_->currentText().trimmed().toStdString();
        int delay = event_delay_spin_->value();
        if (!resolve_input_code(val).has_value()) {
            show_status("Unknown key name: " + val, true);
            return;
        }
        auto& evs = config_.macros[static_cast<std::size_t>(selected_macro_)].events;
        evs.push_back({"key_down", val, delay});
        evs.push_back({"key_up", val, delay});
        save_silently();
        mark_dirty(true);
        refresh_macro_events_table();
        refresh_macros_page();
        schedule_input_service_sync();
    });
    connect(record_btn_, &QPushButton::toggled, this, &MainWindow::on_toggle_record_macro);
    connect(up_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        int row = macro_events_table_->currentRow();
        auto& evs = config_.macros[static_cast<std::size_t>(selected_macro_)].events;
        if (row > 0 && row < static_cast<int>(evs.size())) {
            std::swap(evs[static_cast<std::size_t>(row)], evs[static_cast<std::size_t>(row - 1)]);
            save_silently();
            mark_dirty(true);
            refresh_macro_events_table();
            macro_events_table_->selectRow(row - 1);
            schedule_input_service_sync();
        }
    });
    connect(down_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        int row = macro_events_table_->currentRow();
        auto& evs = config_.macros[static_cast<std::size_t>(selected_macro_)].events;
        if (row >= 0 && row + 1 < static_cast<int>(evs.size())) {
            std::swap(evs[static_cast<std::size_t>(row)], evs[static_cast<std::size_t>(row + 1)]);
            save_silently();
            mark_dirty(true);
            refresh_macro_events_table();
            macro_events_table_->selectRow(row + 1);
            schedule_input_service_sync();
        }
    });
    connect(rem_ev_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        int row = macro_events_table_->currentRow();
        auto& evs = config_.macros[static_cast<std::size_t>(selected_macro_)].events;
        if (row >= 0 && row < static_cast<int>(evs.size())) {
            evs.erase(evs.begin() + row);
            save_silently();
            mark_dirty(true);
            refresh_macro_events_table();
            refresh_macros_page();
            schedule_input_service_sync();
        }
    });
    connect(clr_ev_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) return;
        config_.macros[static_cast<std::size_t>(selected_macro_)].events.clear();
        save_silently();
        mark_dirty(true);
        refresh_macro_events_table();
        refresh_macros_page();
        schedule_input_service_sync();
    });

    return scroll;
}

QWidget* MainWindow::build_device_page() {
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* page = new QWidget();
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 10, 24, 90);
    layout->setSpacing(18);

    auto* id_sheet = make_m3_sheet("M3Sheet");
    auto* idl = new QVBoxLayout(id_sheet);
    idl->setContentsMargins(20, 18, 20, 20);
    idl->setSpacing(14);
    auto* id_title = new QLabel("Device & Diagnostics");
    id_title->setObjectName("SectionTitle");
    idl->addWidget(id_title);

    auto* form = new QFormLayout();
    form->setSpacing(10);
    dev_model_label_ = new QLabel("Wired · Instant A825 (600–12,800 DPI)");
    dev_status_label_ = new QLabel("Checking...");
    dev_path_label_ = new QLabel("—");
    dev_daemon_label_ = new QLabel("Checking...");
    dev_divergence_label_ = new QLabel("Checking...");
    dev_divergence_label_->setWordWrap(true);
    form->addRow("Sensor / Driver:", dev_model_label_);
    form->addRow("Connection:", dev_status_label_);
    form->addRow("HID Interface:", dev_path_label_);
    form->addRow("Input Daemon:", dev_daemon_label_);
    form->addRow("EEPROM State:", dev_divergence_label_);
    idl->addLayout(form);

    auto* act_wrap = new QWidget();
    auto* act_flow = new FlowLayout(act_wrap, 0, 8, 8);
    auto* reconnect_btn = new QPushButton("Reconnect");
    auto* refresh_btn = new QPushButton("Refresh");
    auto* pull_btn = new QPushButton("Pull from Device");
    auto* dry_btn = new QPushButton("Dry Run Plan");
    auto* probe_btn = new QPushButton("Button Check (10s)");
    act_flow->addWidget(reconnect_btn);
    act_flow->addWidget(refresh_btn);
    act_flow->addWidget(pull_btn);
    act_flow->addWidget(dry_btn);
    act_flow->addWidget(probe_btn);
    idl->addWidget(act_wrap);

    probe_status_label_ = new QLabel();
    probe_status_label_->setStyleSheet("color: #A8C7FA; font-size: 13px;");
    probe_status_label_->setWordWrap(true);
    probe_status_label_->setVisible(false);
    idl->addWidget(probe_status_label_);
    layout->addWidget(id_sheet);

    // Multi-Device Architecture Registry Card
    auto* reg_sheet = make_m3_sheet("M3Sheet");
    auto* rgl = new QVBoxLayout(reg_sheet);
    rgl->setContentsMargins(20, 18, 20, 20);
    rgl->setSpacing(8);
    auto* rg_title = new QLabel("Peripheral Platform (Mice · Keyboards · Gamepads)");
    rg_title->setObjectName("SectionTitle");
    rgl->addWidget(rg_title);
    dev_registry_label_ = new QLabel();
    dev_registry_label_->setObjectName("Caption");
    dev_registry_label_->setWordWrap(true);
    rgl->addWidget(dev_registry_label_);
    layout->addWidget(reg_sheet);
    refresh_device_registry_view();

    auto* pref_sheet = make_m3_sheet("M3Sheet");
    auto* pfl = new QVBoxLayout(pref_sheet);
    pfl->setContentsMargins(20, 18, 20, 20);
    pfl->setSpacing(12);
    auto* pf_title = new QLabel("Runtime Options");
    pf_title->setObjectName("SectionTitle");
    pfl->addWidget(pf_title);

    simulate_switch_ = new MaterialSwitch("Simulator mode (offline preview without physical device)");
    simulate_switch_->setChecked(simulate_);
    packet_log_switch_ = new MaterialSwitch("Show HID packet log");
    packet_log_switch_->setChecked(false);
    pfl->addWidget(simulate_switch_);
    pfl->addWidget(packet_log_switch_);
    layout->addWidget(pref_sheet);

    auto* rec_sheet = make_m3_sheet("M3DangerSheet");
    auto* rl = new QVBoxLayout(rec_sheet);
    rl->setContentsMargins(20, 18, 20, 20);
    rl->setSpacing(12);
    auto* rec_title = new QLabel("Hardware Recovery");
    rec_title->setObjectName("SectionTitle");
    rl->addWidget(rec_title);

    auto* rec_wrap = new QWidget();
    auto* rec_flow = new FlowLayout(rec_wrap, 0, 8, 8);
    auto* repair_btn = new QPushButton("Repair Button Table (0x08)");
    repair_btn->setObjectName("DangerBtn");
    auto* sync_btn = new QPushButton("Force Full Sync");
    sync_btn->setObjectName("DangerBtn");
    auto* baseline_btn = new QPushButton("89-Tx Baseline Reset");
    baseline_btn->setObjectName("DangerBtn");
    rec_flow->addWidget(repair_btn);
    rec_flow->addWidget(sync_btn);
    rec_flow->addWidget(baseline_btn);
    rl->addWidget(rec_wrap);
    layout->addWidget(rec_sheet);

    packet_log_sheet_ = make_m3_sheet("M3Sheet");
    packet_log_sheet_->setVisible(false);
    auto* pll = new QVBoxLayout(packet_log_sheet_);
    pll->setContentsMargins(20, 18, 20, 20);
    pll->setSpacing(10);
    auto* log_title = new QLabel("HID Packet Log");
    log_title->setObjectName("SectionTitle");
    pll->addWidget(log_title);
    packet_log_edit_ = new QTextEdit();
    packet_log_edit_->setReadOnly(true);
    packet_log_edit_->setFontFamily("monospace");
    packet_log_edit_->setMinimumHeight(180);
    pll->addWidget(packet_log_edit_);
    layout->addWidget(packet_log_sheet_);
    layout->addStretch(1);

    connect(reconnect_btn, &QPushButton::clicked, this, &MainWindow::connect_device);
    connect(refresh_btn, &QPushButton::clicked, this, &MainWindow::refresh_hardware_state);
    connect(pull_btn, &QPushButton::clicked, this, &MainWindow::on_pull_from_device);
    connect(dry_btn, &QPushButton::clicked, this, &MainWindow::on_dry_run);
    connect(probe_btn, &QPushButton::clicked, this, &MainWindow::on_start_button_check);
    connect(repair_btn, &QPushButton::clicked, this, &MainWindow::on_repair_buttons);
    connect(sync_btn, &QPushButton::clicked, this, &MainWindow::on_force_full_sync);
    connect(baseline_btn, &QPushButton::clicked, this, &MainWindow::on_baseline_reset);

    connect(simulate_switch_, &QAbstractButton::toggled, this, [this](bool checked) {
        simulate_ = checked;
        connect_device();
        refresh_dpi_page();
    });
    connect(packet_log_switch_, &QAbstractButton::toggled, this, [this](bool shown) {
        packet_log_sheet_->setVisible(shown);
    });

    scroll->setWidget(page);
    return scroll;
}

void MainWindow::update_responsive_layout() {
    const int w = width();

    // 1. Centered Floating Pill Sidebar (>= 720px Left Rail | < 720px Bottom Navbar)
    if (shell_grid_ && nav_dock_host_ && nav_host_box_ && nav_pill_frame_ && right_host_) {
        bool horiz = (w < 720);
        nav_host_box_->setDirection(horiz ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        shell_grid_->removeWidget(nav_dock_host_);
        shell_grid_->removeWidget(right_host_);
        if (horiz) {
            nav_dock_host_->setMinimumWidth(0);
            nav_dock_host_->setMaximumWidth(16777215);
            nav_dock_host_->setFixedHeight(68);
            nav_host_box_->setContentsMargins(12, 6, 12, 12);
            shell_grid_->addWidget(right_host_, 0, 0, 1, 2);
            shell_grid_->addWidget(nav_dock_host_, 1, 0, 1, 2);
            shell_grid_->setRowStretch(0, 1);
            shell_grid_->setRowStretch(1, 0);
            shell_grid_->setColumnStretch(0, 1);
            shell_grid_->setColumnStretch(1, 0);
        } else {
            nav_dock_host_->setMinimumHeight(0);
            nav_dock_host_->setMaximumHeight(16777215);
            nav_dock_host_->setFixedWidth(104);
            nav_host_box_->setContentsMargins(14, 12, 6, 12);
            shell_grid_->addWidget(nav_dock_host_, 0, 0);
            shell_grid_->addWidget(right_host_, 0, 1);
            shell_grid_->setColumnStretch(0, 0);
            shell_grid_->setColumnStretch(1, 1);
            shell_grid_->setRowStretch(0, 1);
            shell_grid_->setRowStretch(1, 0);
        }
        nav_pill_frame_->set_horizontal(horiz);
    }

    // 2. Top header responsive wrap
    if (header_grid_ && header_left_ && header_right_) {
        header_grid_->removeWidget(header_left_);
        header_grid_->removeWidget(header_right_);
        if (w < 680) {
            header_grid_->addWidget(header_left_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
            header_grid_->addWidget(header_right_, 1, 0, Qt::AlignLeft | Qt::AlignVCenter);
            header_grid_->setColumnStretch(0, 1);
            header_grid_->setColumnStretch(1, 0);
        } else {
            header_grid_->addWidget(header_left_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
            header_grid_->addWidget(header_right_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
            header_grid_->setColumnStretch(0, 1);
            header_grid_->setColumnStretch(1, 0);
        }
    }

    // 3. Lighting 2-pane (Live mouse stage left | Effects & controls right) <-> stack
    if (lighting_split_grid_ && lighting_mouse_host_ && lighting_right_pane_) {
        lighting_split_grid_->removeWidget(lighting_mouse_host_);
        lighting_split_grid_->removeWidget(lighting_right_pane_);
        if (w < 1040) {
            lighting_split_grid_->addWidget(lighting_mouse_host_, 0, 0);
            lighting_split_grid_->addWidget(lighting_right_pane_, 1, 0);
            lighting_split_grid_->setColumnStretch(0, 1);
            lighting_split_grid_->setColumnStretch(1, 0);
            lighting_mouse_host_->setMinimumWidth(0);
            lighting_mouse_host_->setMaximumWidth(16777215);
            reflow_lighting_grid(w - (w < 720 ? 72 : 170));
        } else {
            lighting_split_grid_->addWidget(lighting_mouse_host_, 0, 0, Qt::AlignTop);
            lighting_split_grid_->addWidget(lighting_right_pane_, 0, 1);
            lighting_split_grid_->setColumnStretch(0, 0);
            lighting_split_grid_->setColumnStretch(1, 1);
            lighting_mouse_host_->setFixedWidth(436);
            reflow_lighting_grid(w - 600);
        }
    }

    // 4. DPI split <-> stack
    if (dpi_split_grid_ && dpi_stages_col_ && dpi_editor_col_) {
        dpi_split_grid_->removeWidget(dpi_stages_col_);
        dpi_split_grid_->removeWidget(dpi_editor_col_);
        if (w < 860) {
            dpi_split_grid_->addWidget(dpi_stages_col_, 0, 0);
            dpi_split_grid_->addWidget(dpi_editor_col_, 1, 0);
            dpi_split_grid_->setColumnStretch(0, 1);
            dpi_split_grid_->setColumnStretch(1, 0);
            dpi_stages_col_->setMaximumWidth(16777215);
        } else {
            dpi_split_grid_->addWidget(dpi_stages_col_, 0, 0);
            dpi_split_grid_->addWidget(dpi_editor_col_, 0, 1);
            dpi_split_grid_->setColumnStretch(0, 0);
            dpi_split_grid_->setColumnStretch(1, 1);
            dpi_stages_col_->setFixedWidth(258);
        }
    }

    // 5. Macros 2-pane <-> stack
    if (macros_grid_ && macros_left_pane_ && macros_right_pane_) {
        macros_grid_->removeWidget(macros_left_pane_);
        macros_grid_->removeWidget(macros_right_pane_);
        if (w < 840) {
            macros_grid_->addWidget(macros_left_pane_, 0, 0);
            macros_grid_->addWidget(macros_right_pane_, 1, 0);
            macros_grid_->setColumnStretch(0, 1);
            macros_grid_->setColumnStretch(1, 0);
            macros_left_pane_->setMaximumHeight(200);
        } else {
            macros_grid_->addWidget(macros_left_pane_, 0, 0);
            macros_grid_->addWidget(macros_right_pane_, 0, 1);
            macros_grid_->setColumnStretch(0, 1);
            macros_grid_->setColumnStretch(1, 2);
            macros_left_pane_->setMaximumHeight(16777215);
        }
    }
}

void MainWindow::select_nav_tab(int index) {
    if (index < 0 || index >= static_cast<int>(nav_buttons_.size())) return;
    if (key_remap_popup_ && key_remap_popup_->isVisible()) {
        key_remap_popup_->hide();
    }
    selected_button_ = -1;

    workspace_stack_->setCurrentIndex(index);
    for (std::size_t i = 0; i < nav_buttons_.size(); ++i) {
        nav_buttons_[i]->setChecked(static_cast<int>(i) == index);
    }
    if (nav_pill_frame_) {
        nav_pill_frame_->set_active_index(index, true);
    }
    if (page_title_label_) {
        page_title_label_->setText(kPageTitles[static_cast<std::size_t>(index)]);
    }

    if (mouse_widget_) {
        if (index == 1) {
            move_mouse_stage_to(lighting_mouse_host_);
            mouse_widget_->set_selected_button(-1, false);
            mouse_widget_->set_live_rgb_preview(true);
            mouse_widget_->set_button_response_overlay(
                active_profile().lighting.mode == LightingMode::Reactive);
        } else {
            move_mouse_stage_to(controls_mouse_host_);
            mouse_widget_->set_live_rgb_preview(false);
            mouse_widget_->set_button_response_overlay(false);
            mouse_widget_->set_selected_button(-1, false);
        }
    }
}

void MainWindow::select_button(int button_index, bool focus_controls_tab, bool animate) {
    if (button_index < 0) {
        selected_button_ = -1;
        if (mouse_widget_) mouse_widget_->set_selected_button(-1, animate);
        if (key_remap_popup_ && key_remap_popup_->isVisible()) key_remap_popup_->hide();
        return;
    }
    if (button_index >= static_cast<int>(active_spec_.controls.size())) return;
    if (focus_controls_tab) select_nav_tab(0);
    selected_button_ = button_index;
    if (mouse_widget_) {
        mouse_widget_->set_selected_button(button_index, animate);
        if (key_remap_popup_) {
            key_remap_popup_->open_for_control(
                mouse_widget_->callout_global_rect(button_index),
                active_spec_.controls[static_cast<std::size_t>(button_index)],
                active_profile().buttons[static_cast<std::size_t>(button_index)],
                config_.macros);
        }
    }
}

void MainWindow::schedule_live_lighting_sync() {
    if (!live_light_sync_timer_->isActive()) {
        live_light_sync_timer_->start(55);
    }
}

void MainWindow::flush_live_lighting_sync() {
    if (!hid_worker_ || !hid_connected_) return;
    hid_worker_->enqueue_live_lighting(active_profile());
}

void MainWindow::schedule_live_dpi_sync() {
    if (!live_dpi_sync_timer_->isActive()) {
        live_dpi_sync_timer_->start(55);
    }
}

void MainWindow::flush_live_dpi_sync() {
    if (!hid_worker_ || !hid_connected_) return;
    hid_worker_->enqueue_live_dpi(active_profile());
}

void MainWindow::schedule_input_service_sync() {
    if (!hid_worker_ || !hid_connected_ || hid_simulated_) return;
    QMetaObject::invokeMethod(hid_worker_, "do_sync_input_service", Qt::QueuedConnection,
                              Q_ARG(phantom_air::Profile, active_profile()));
}

void MainWindow::connect_device() {
    if (hid_worker_) {
        QMetaObject::invokeMethod(hid_worker_, "do_connect", Qt::QueuedConnection,
                                  Q_ARG(bool, simulate_));
    }
    if (dev_daemon_label_) {
        dev_daemon_label_->setText(is_input_service_running() ? "Running (phantom-air-inputd)"
                                                              : "Stopped / Not required");
    }
}

void MainWindow::poll_device() {
    if (!hid_worker_ || probe_running_.load()) return;
    QMetaObject::invokeMethod(hid_worker_, "do_poll_presence", Qt::QueuedConnection,
                              Q_ARG(bool, simulate_));
    if (dev_daemon_label_) {
        dev_daemon_label_->setText(is_input_service_running() ? "Running (phantom-air-inputd)"
                                                              : "Stopped / Not required");
    }
}

void MainWindow::refresh_device_registry_view() {
    if (!dev_registry_label_) return;
    const auto& registry = DeviceRegistry::builtin();
    const auto discovered = registry.discover_all();
    std::ostringstream os;
    os << "Active Driver: " << active_spec_.vendor_name << " " << active_spec_.model_name
       << " (" << category_display_name(active_spec_.category) << ") · "
       << active_spec_.controls.size() << " controls · "
       << active_spec_.lighting.modes.size() << " lighting presets · "
       << (active_spec_.lighting.color_depth == ColorDepth::Nib4Bit ? "4-bit HW color" : "24-bit RGB")
       << "\nRegistered Categories: Mouse (" << registry.drivers_in(DeviceCategory::Mouse).size()
       << "), Keyboard (" << registry.drivers_in(DeviceCategory::Keyboard).size()
       << "), Gamepad (" << registry.drivers_in(DeviceCategory::Gamepad).size() << ")"
       << " · Live Detected Devices: " << discovered.size();
    dev_registry_label_->setText(QString::fromStdString(os.str()));
}

void MainWindow::update_connection_ui() {
    const auto& pal = current_dynamic_palette();
    const QString sensor_tag = (active_sensor_ == SensorModel::InstantS203Wireless)
                                   ? "Wireless · S203"
                                   : "Wired · A825";
    const QString full_sensor = QString::fromUtf8(sensor_display_name(active_sensor_).data(),
                                                  static_cast<int>(sensor_display_name(active_sensor_).size()));

    if (!hid_connected_) {
        bool perm = !connection_error_.isEmpty();
        conn_pill_->setText(perm ? "Permission" : "Offline");
        conn_pill_->setStyleSheet(QString(
            "background-color: %1; color: %2; border: none; border-radius: 14px; padding: 6px 12px;")
                                      .arg(perm ? pal.danger_bg.name() : pal.surface_high.name())
                                      .arg(perm ? pal.error_text.name() : pal.text_muted.name()));
        if (dev_model_label_) dev_model_label_->setText(full_sensor);
        if (dev_status_label_) dev_status_label_->setText(perm ? connection_error_ : "Disconnected");
        if (dev_path_label_) dev_path_label_->setText("—");
    } else if (hid_simulated_) {
        conn_pill_->setText(active_sensor_ == SensorModel::InstantS203Wireless ? "Sim · S203" : "Sim · A825");
        conn_pill_->setStyleSheet(
            "background-color: #292214; color: #FDD663; border: none; border-radius: 14px; padding: 6px 12px;");
        if (dev_model_label_) dev_model_label_->setText("Simulated " + full_sensor);
        if (dev_status_label_) dev_status_label_->setText("Simulator Mode");
        if (dev_path_label_) dev_path_label_->setText(QString::fromStdString(current_device_.path));
    } else {
        conn_pill_->setText(sensor_tag);
        conn_pill_->setStyleSheet(QString(
            "background-color: %1; color: %2; border: none; border-radius: 14px; padding: 6px 12px;")
                                      .arg(pal.primary_container.name())
                                      .arg(pal.on_primary_container.name()));
        if (dev_model_label_) dev_model_label_->setText(full_sensor);
        if (dev_status_label_) dev_status_label_->setText("Connected");
        if (dev_path_label_) dev_path_label_->setText(QString::fromStdString(current_device_.path));
    }
    conn_pill_->adjustSize();
    conn_pill_->updateGeometry();
    update_apply_button_state();
}

void MainWindow::refresh_hardware_state() {
    if (!hid_worker_) return;
    QMetaObject::invokeMethod(hid_worker_, "do_refresh_state", Qt::QueuedConnection,
                              Q_ARG(phantom_air::Profile, active_profile()));
}

void MainWindow::sync_ui_from_config() {
    if (mouse_widget_) {
        mouse_widget_->set_profile(active_profile());
        mouse_widget_->set_mouse_finish(mouse_finish_);
        mouse_widget_->set_connected(hid_connected_);
    }
    refresh_theme_dropdown();
    refresh_preset_pills();
    refresh_lighting_page();
    refresh_dpi_page();
    refresh_macros_page();
    refresh_macro_events_table();
}

void MainWindow::refresh_theme_dropdown() {
    if (!theme_dropdown_) return;
    refreshing_ui_ = true;
    const auto& themes = all_app_themes();
    int matched = 0;
    for (std::size_t i = 0; i < themes.size(); ++i) {
        if (themes[i] == app_theme_) {
            matched = static_cast<int>(i);
            break;
        }
    }
    theme_dropdown_->setCurrentIndex(matched);
    refreshing_ui_ = false;
}

void MainWindow::refresh_preset_pills() {
    const auto& pal = current_dynamic_palette();
    const auto& prof = active_profile();
    for (const auto& [kind, btn] : preset_pills_) {
        bool active = profile_matches_preset(prof, make_preset_profile(kind));
        btn->setChecked(active);
        btn->setIcon(make_icon(preset_icon(kind),
                               active ? pal.on_primary_container : pal.text_muted, 14));
    }
}

void MainWindow::refresh_palette_strip() {
    const auto& pal = current_dynamic_palette();
    const auto& l = active_profile().lighting;
    selected_palette_slot_ =
        std::clamp(selected_palette_slot_, 0, static_cast<int>(kUserColorCount) - 1);

    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        const bool enabled = (l.user_color_mask & (1U << i)) != 0;
        const bool focused = (static_cast<int>(i) == selected_palette_slot_);
        const std::string& hex = l.user_colors[i];
        QColor c(QString::fromStdString(hex));
        const double lum = (0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue()) / 255.0;
        QString fg = lum > 0.56 ? "#0B0D12" : "#F4F8FF";

        if (auto* eb = palette_enable_btns_[i]) {
            QSignalBlocker blk_e(eb);
            eb->setChecked(enabled);
            eb->setText(enabled ? "✓" : "");
            eb->setStyleSheet(QString(
                "QPushButton { background-color: %1; color: %2; border-radius: 14px; "
                "padding: 0px; font-size: 12px; font-weight: 700; border: %3; }")
                                  .arg(enabled ? pal.primary.name() : pal.surface_low.name())
                                  .arg(enabled ? pal.on_primary.name() : pal.text_muted.name())
                                  .arg(enabled ? "none" : QString("1.5px solid %1").arg(pal.text_muted.name())));
        }
        if (auto* sb = palette_swatch_btns_[i]) {
            sb->setStyleSheet(QString(
                "QPushButton { background-color: %1; color: %2; padding: 0px; border-radius: 14px; "
                "font-weight: 700; border: %3; }")
                                  .arg(QString::fromStdString(hex))
                                  .arg(fg)
                                  .arg(focused ? QString("2.5px solid %1").arg(pal.text.name())
                                               : (enabled ? "1px solid rgba(255,255,255,0.18)"
                                                          : "1px dashed rgba(255,255,255,0.22)")));
        }
    }
}

void MainWindow::refresh_lighting_page() {
    refreshing_ui_ = true;
    const auto& prof = active_profile();
    const auto& l = prof.lighting;
    const bool is_on = (l.mode != LightingMode::Off);
    const LightingModeCapability* cap = find_mode_capability(l.mode);

    {
        QSignalBlocker blk_m(light_master_switch_);
        light_master_switch_->setChecked(is_on);
    }
    const auto lbl = lighting_label(l.mode);
    light_header_title_->setText(QString::fromUtf8(lbl.data(), static_cast<int>(lbl.size())));
    light_header_desc_->setText(mode_description(l.mode));

    if (mouse_widget_) {
        const bool on_lighting_tab = (workspace_stack_ && workspace_stack_->currentIndex() == 1);
        mouse_widget_->set_button_response_overlay(on_lighting_tab && is_on &&
                                                   l.mode == LightingMode::Reactive);
    }

    for (auto* card : lighting_cards_) {
        const bool active = (card->mode() == l.mode) ||
                            (l.mode == LightingMode::CycleColor &&
                             card->mode() == LightingMode::CycleBreathing);
        card->set_context(prof, active, mouse_finish_, hid_connected_);
    }

    light_customize_card_->setVisible(is_on);
    if (is_on) {
        const bool is_dpi = mode_is_dpi_sync(l.mode);
        const bool show_palette = cap && cap->supports_user_palette;
        const bool show_primary = cap && cap->supports_primary_color;
        const bool show_reactive = (l.mode == LightingMode::Reactive);
        const bool show_picker = show_primary || show_palette || is_dpi;

        dpi_stage_colors_section_->setVisible(is_dpi);
        if (is_dpi) {
            for (std::size_t s = 0; s < kDpiStageCount; ++s) {
                if (auto* sb = light_dpi_stage_btns_[s]) {
                    sb->setChecked(static_cast<int>(s) == prof.active_dpi_stage);
                }
            }
        }

        custom_pattern_section_->setVisible(show_palette);
        if (show_palette) {
            for (const auto& [pm, pb] : custom_pattern_pills_) {
                if (pb) {
                    QSignalBlocker blk_p(pb);
                    pb->setChecked(pm == l.mode ||
                                   (l.mode == LightingMode::CycleColor &&
                                    pm == LightingMode::CycleBreathing));
                }
            }
            refresh_palette_strip();
        }

        reactive_section_->setVisible(show_reactive);
        if (show_reactive && reactive_summary_label_) {
            QStringList active_names;
            for (std::size_t i = 0; i < active_spec_.controls.size() && i < kButtonCount; ++i) {
                if ((l.react_button_mask & (1U << i)) != 0) {
                    active_names << QString::fromStdString(active_spec_.controls[i].short_label);
                }
            }
            reactive_summary_label_->setText(
                QString("Active Flash Buttons (%1/%2): %3 — tap buttons on mouse preview to toggle")
                    .arg(active_names.size())
                    .arg(std::min<int>(static_cast<int>(active_spec_.controls.size()), 6))
                    .arg(active_names.join(", ")));
        }

        color_picker_section_->setVisible(show_picker);
        if (show_picker) {
            if (is_dpi) {
                lighting_color_picker_->set_hardware_slot(prof.active_dpi_stage);
                lighting_color_picker_->set_color(QColor(QString::fromStdString(
                    prof.dpi_stages[static_cast<std::size_t>(prof.active_dpi_stage)].color)));
            } else if (show_palette) {
                std::size_t slot = static_cast<std::size_t>(
                    std::clamp(selected_palette_slot_, 0, static_cast<int>(kUserColorCount) - 1));
                lighting_color_picker_->set_hardware_slot(
                    static_cast<int>(std::min<std::size_t>(slot, kDpiStageCount - 1)));
                lighting_color_picker_->set_color(
                    QColor(QString::fromStdString(l.user_colors[slot])));
            } else {
                lighting_color_picker_->set_hardware_slot(0);
                lighting_color_picker_->set_color(QColor(QString::fromStdString(l.color)));
            }
        }

        const bool show_bright = !cap || cap->supports_brightness;
        const bool show_speed = cap && cap->supports_speed;
        const std::uint8_t dir_mask = cap ? cap->direction_mask : 0;
        const bool show_sym = cap && cap->supports_symmetry;

        brightness_section_->setVisible(show_bright);
        speed_section_->setVisible(show_speed);
        direction_section_->setVisible(dir_mask != 0);
        for (int d = 0; d < 4; ++d) {
            if (auto* pb = direction_pills_[static_cast<std::size_t>(d)]) {
                pb->setVisible((dir_mask & (1U << d)) != 0);
                QSignalBlocker blk_p(pb);
                pb->setChecked(l.direction == d);
            }
        }
        symmetry_section_->setVisible(show_sym);

        brightness_slider_->setValue(l.brightness);
        brightness_val_label_->setText(QString::number(l.brightness));
        light_speed_slider_->setValue(l.speed);
        light_speed_val_label_->setText(QString::number(l.speed));
        {
            QSignalBlocker blk_s(symmetry_switch_);
            symmetry_switch_->setChecked(l.symmetry);
        }
    }

    refreshing_ui_ = false;
}

void MainWindow::refresh_dpi_page() {
    refreshing_ui_ = true;
    const auto& pal = current_dynamic_palette();
    const auto& vis = finish_visuals_for(mouse_finish_);
    const auto& prof = active_profile();
    focused_dpi_stage_ = std::clamp(focused_dpi_stage_, 0, static_cast<int>(kDpiStageCount) - 1);

    const auto full_sensor = QString::fromUtf8(sensor_display_name(active_sensor_).data(),
                                               static_cast<int>(sensor_display_name(active_sensor_).size()));
    dpi_sensor_label_->setText(full_sensor);
    sim_sensor_toggle_wrap_->setVisible(simulate_ || !hid_connected_);
    sim_a825_btn_->setChecked(active_sensor_ == SensorModel::InstantA825Wired);
    sim_s203_btn_->setChecked(active_sensor_ == SensorModel::InstantS203Wireless);

    const auto steps = active_dpi_steps();

    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        const auto& st = prof.dpi_stages[i];
        int shown_dpi = clamp_dpi_to_sensor(st.value);
        auto* row = dpi_stage_rows_[i];
        bool is_sel = (static_cast<int>(i) == focused_dpi_stage_);
        bool is_hw_active = (static_cast<int>(i) == prof.active_dpi_stage);
        row->setChecked(is_sel);

        QString badge = is_hw_active ? " · Active" : (st.enabled ? "" : " · Off");
        row->setIcon(make_color_dot_icon(QColor(QString::fromStdString(st.color)), st.enabled, 14));
        row->setIconSize(QSize(14, 14));
        row->setText(QString(" Stage %1    %2 DPI%3").arg(i + 1).arg(shown_dpi).arg(badge));
        QString bg = is_sel ? pal.primary_container.name() : pal.surface_high.name();
        QString fg = is_sel ? pal.on_primary_container.name() : vis.label_palette[i].name();
        row->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: %2; border: none; "
            "border-radius: 16px; padding: 11px 14px; font-size: 13px; font-weight: %3; text-align: left; }"
            "QPushButton:hover { background-color: %4; }")
                               .arg(bg)
                               .arg(fg)
                               .arg(is_sel ? "700" : "600")
                               .arg(is_sel ? pal.primary_container.name() : pal.dropdown_bg.name()));
    }

    const auto& fstage = prof.dpi_stages[static_cast<std::size_t>(focused_dpi_stage_)];
    const int shown_val = clamp_dpi_to_sensor(fstage.value);
    const bool is_active_stage = (focused_dpi_stage_ == prof.active_dpi_stage);
    dpi_stage_title_->setText(
        QString("Stage %1 %2").arg(focused_dpi_stage_ + 1).arg(is_active_stage ? "(Active on Mouse)" : ""));
    dpi_stage_value_big_->setText(QString("%1 DPI").arg(shown_val));
    dpi_activate_btn_->setText(fstage.enabled ? "Set Active on Mouse" : "Enable & Switch");
    dpi_activate_btn_->setVisible(!is_active_stage);
    {
        QSignalBlocker blk_s(dpi_stage_enabled_switch_);
        dpi_stage_enabled_switch_->setChecked(fstage.enabled);
    }

    dpi_stage_dropdown_->clear();
    int matched_idx = 0;
    for (std::size_t k = 0; k < steps.size(); ++k) {
        dpi_stage_dropdown_->addItem(QString("%1 DPI").arg(steps[k]), steps[k]);
        if (steps[k] == shown_val) matched_idx = static_cast<int>(k);
    }
    dpi_stage_slider_->setRange(0, std::max(0, static_cast<int>(steps.size()) - 1));
    dpi_stage_slider_->setValue(matched_idx);
    dpi_stage_dropdown_->setCurrentIndex(matched_idx);

    dpi_color_picker_->set_hardware_slot(focused_dpi_stage_);
    dpi_color_picker_->set_color(QColor(QString::fromStdString(fstage.color)));
    dpi_stage_led_hint_->setText(
        mode_is_dpi_sync(prof.lighting.mode)
            ? "Stage LEDs currently drive the mouse top chambers in real time."
            : "Switch Lighting to DPI Static or DPI Breathing to show stage colors on the mouse.");

    for (std::size_t k = 0; k < kPollingRates.size(); ++k) {
        polling_pills_[k]->setChecked(kPollingRates[k] == prof.polling_rate);
    }
    scroll_slider_->setValue(prof.scroll_speed);
    scroll_spin_->setValue(prof.scroll_speed);
    double_click_slider_->setValue(prof.double_click_ms);
    double_click_spin_->setValue(prof.double_click_ms);
    fire_interval_slider_->setValue(prof.fire_interval_ms);
    fire_interval_spin_->setValue(prof.fire_interval_ms);

    refreshing_ui_ = false;
}

void MainWindow::refresh_macros_page() {
    refreshing_ui_ = true;
    macro_list_->clear();
    for (const auto& m : config_.macros) {
        macro_list_->addItem(QString("%1 (%2 events)").arg(QString::fromStdString(m.name))
                                                      .arg(m.events.size()));
    }
    if (config_.macros.empty()) {
        selected_macro_ = -1;
        macro_list_stack_->setCurrentIndex(0);
        macro_editor_stack_->setCurrentIndex(0);
    } else {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) {
            selected_macro_ = 0;
        }
        macro_list_->setCurrentRow(selected_macro_);
        macro_list_stack_->setCurrentIndex(1);
        macro_editor_stack_->setCurrentIndex(1);
    }
    refreshing_ui_ = false;
}

void MainWindow::refresh_macro_events_table() {
    refreshing_ui_ = true;
    macro_events_table_->setRowCount(0);
    if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) {
        macro_name_edit_->clear();
        refreshing_ui_ = false;
        return;
    }
    const auto& macro = config_.macros[static_cast<std::size_t>(selected_macro_)];
    macro_name_edit_->setText(QString::fromStdString(macro.name));
    for (int i = 0; i < macro_repeat_dropdown_->count(); ++i) {
        if (macro_repeat_dropdown_->itemData(i).toString().toStdString() == macro.repeat) {
            macro_repeat_dropdown_->setCurrentIndex(i);
            break;
        }
    }
    macro_repeat_count_spin_->setValue(macro.repeat_count);
    macro_events_table_->setRowCount(static_cast<int>(macro.events.size()));
    for (std::size_t i = 0; i < macro.events.size(); ++i) {
        const auto& ev = macro.events[i];
        macro_events_table_->setItem(static_cast<int>(i), 0, new QTableWidgetItem(QString::number(i + 1)));
        macro_events_table_->setItem(static_cast<int>(i), 1, new QTableWidgetItem(QString::fromStdString(ev.kind)));
        macro_events_table_->setItem(static_cast<int>(i), 2, new QTableWidgetItem(QString::fromStdString(ev.value)));
        macro_events_table_->setItem(static_cast<int>(i), 3, new QTableWidgetItem(QString::number(ev.delay_ms)));
    }
    refreshing_ui_ = false;
}

void MainWindow::apply_preset(PresetKind kind) {
    int kept_stage = active_profile().active_dpi_stage;
    Profile next = make_preset_profile(kind);
    next.name = active_profile().name;
    next.custom_color_active = false;
    if (kept_stage >= 0 && kept_stage < static_cast<int>(kDpiStageCount) &&
        next.dpi_stages[static_cast<std::size_t>(kept_stage)].enabled) {
        next.active_dpi_stage = kept_stage;
    }
    active_profile() = std::move(next);
    focused_dpi_stage_ = active_profile().active_dpi_stage;
    save_silently();
    mark_dirty(true);
    sync_ui_from_config();
    schedule_live_lighting_sync();
    show_status("Preset staged — tap Apply to write buttons & DPI to device");
}

void MainWindow::save_silently() {
    try {
        save_configuration(config_);
    } catch (...) {
    }
}

void MainWindow::show_status(const std::string& message, bool is_error) {
    if (!snackbar_pill_ || !snackbar_label_) return;
    const auto& pal = current_dynamic_palette();
    snackbar_label_->setText(QString::fromStdString(message));
    snackbar_pill_->setStyleSheet(
        is_error ? QString("QFrame#SnackbarPill { background-color: %1; border: none; border-radius: 16px; } "
                           "QLabel { color: %2; }")
                       .arg(pal.danger_btn.name(), pal.error_text.name())
                 : QString("QFrame#SnackbarPill { background-color: %1; border: none; border-radius: 16px; } "
                           "QLabel { color: %2; }")
                       .arg(pal.dropdown_bg.name(), pal.text.name()));
    snackbar_pill_->setVisible(true);
    position_floating_overlay();
    if (snackbar_timer_) snackbar_timer_->start(4200);
}

void MainWindow::on_apply_changes() {
    if (live_light_sync_timer_) live_light_sync_timer_->stop();
    if (live_dpi_sync_timer_) live_dpi_sync_timer_->stop();
    if (!hid_worker_ || !hid_connected_) {
        show_status(connection_error_.isEmpty() ? std::string("Device is disconnected")
                                                : connection_error_.toStdString(),
                    true);
        return;
    }
    try {
        active_profile().validate();
        save_configuration(config_);
        const bool preserve_hw = !explicit_stage_change_;
        QMetaObject::invokeMethod(hid_worker_, "do_apply_profile", Qt::QueuedConnection,
                                  Q_ARG(phantom_air::Profile, active_profile()),
                                  Q_ARG(std::vector<std::string>, std::vector<std::string>{}),
                                  Q_ARG(bool, preserve_hw),
                                  Q_ARG(bool, false));
    } catch (const std::exception& ex) {
        show_status(ex.what(), true);
    }
}

void MainWindow::on_dry_run() {
    if (!hid_worker_ || !hid_connected_) {
        show_status("Device is disconnected", true);
        return;
    }
    try {
        active_profile().validate();
        QMetaObject::invokeMethod(hid_worker_, "do_dry_run", Qt::QueuedConnection,
                                  Q_ARG(phantom_air::Profile, active_profile()));
    } catch (const std::exception& ex) {
        show_status(ex.what(), true);
    }
}

void MainWindow::on_pull_from_device() {
    if (!hid_worker_ || !hid_connected_) {
        show_status("Device is disconnected", true);
        return;
    }
    QMetaObject::invokeMethod(hid_worker_, "do_pull_from_device", Qt::QueuedConnection,
                              Q_ARG(phantom_air::Profile, active_profile()));
}

void MainWindow::on_start_button_check() {
    if (probe_running_.load()) return;
    if (!hid_connected_ || hid_simulated_) {
        show_status("Button check requires a physical connected device", true);
        return;
    }
    if (probe_thread_.joinable()) probe_thread_.join();
    probe_running_.store(true);
    probe_status_label_->setVisible(true);
    probe_status_label_->setText("Listening for physical clicks for 10 seconds...");
    show_status("Button test running for 10s...");

    probe_thread_ = std::thread([this]() {
        std::string verdict;
        try {
            auto result = probe_physical_buttons(10.0);
            if (result.presses.empty()) {
                verdict = "No physical button events received in 10s.";
            } else {
                verdict = "Captured " + std::to_string(result.presses.size()) + " press(es): ";
                std::size_t shown = std::min<std::size_t>(result.presses.size(), 8);
                for (std::size_t i = 0; i < shown; ++i) {
                    if (i > 0) verdict += ", ";
                    verdict += result.presses[i];
                }
                if (result.presses.size() > shown) verdict += " ...";
            }
        } catch (const std::exception& ex) {
            verdict = std::string("Check failed: ") + ex.what();
        }
        probe_running_.store(false);
        QMetaObject::invokeMethod(this, [this, verdict]() {
            probe_status_label_->setVisible(true);
            probe_status_label_->setText(QString::fromStdString(verdict));
        }, Qt::QueuedConnection);
    });
}

void MainWindow::on_repair_buttons() {
    if (!hid_worker_ || !hid_connected_) {
        show_status("Device is disconnected", true);
        return;
    }
    if (QMessageBox::warning(
            this, "Repair Button Table",
            "Force-rewrite controller button block (0x08)?\n"
            "Unplug the mouse for ~10s afterwards to reload persistent memory.",
            QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    QMetaObject::invokeMethod(hid_worker_, "do_apply_profile", Qt::QueuedConnection,
                              Q_ARG(phantom_air::Profile, active_profile()),
                              Q_ARG(std::vector<std::string>, {std::string(kDomainButtons)}),
                              Q_ARG(bool, true),
                              Q_ARG(bool, false));
}

void MainWindow::on_force_full_sync() {
    if (!hid_worker_ || !hid_connected_) {
        show_status("Device is disconnected", true);
        return;
    }
    if (QMessageBox::warning(
            this, "Force Full Sync",
            "Rewrite all memory domains even if unchanged?",
            QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    QMetaObject::invokeMethod(hid_worker_, "do_apply_profile", Qt::QueuedConnection,
                              Q_ARG(phantom_air::Profile, active_profile()),
                              Q_ARG(std::vector<std::string>, all_considered_domains()),
                              Q_ARG(bool, !explicit_stage_change_),
                              Q_ARG(bool, false));
}

void MainWindow::on_baseline_reset() {
    if (!hid_worker_ || !hid_connected_ || hid_simulated_) {
        show_status("Baseline reset requires a physical connected device", true);
        return;
    }
    if (QMessageBox::warning(
            this, "89-Tx Baseline Reset",
            "Replay the official 89-transaction factory baseline?\n"
            "Unplug the mouse for ~10s afterwards and reconnect.",
            QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    QMetaObject::invokeMethod(hid_worker_, "do_baseline_reset", Qt::QueuedConnection);
}

void MainWindow::on_toggle_record_macro() {
    if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(config_.macros.size())) {
        record_btn_->setChecked(false);
        show_status("Create and select a macro first", true);
        return;
    }
    recording_macro_ = record_btn_->isChecked();
    if (recording_macro_) {
        last_record_time_ = std::chrono::steady_clock::now();
        record_btn_->setText("Stop Recording");
        setFocus(Qt::OtherFocusReason);
        show_status("Recording keystrokes and clicks...");
    } else {
        record_btn_->setText("Record Live Sequence");
        schedule_input_service_sync();
        show_status("Stopped macro recording");
    }
}

}  // namespace phantom_air::gui
