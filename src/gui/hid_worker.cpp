#include "hid_worker.hpp"

#include <QMetaObject>
#include <QSocketNotifier>
#include <QTimer>

#include <fcntl.h>
#include <linux/input.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "phantom_air/input_service.hpp"
#include "phantom_air/protocol.hpp"
#include "phantom_air/storage.hpp"
#include "phantom_air/vendor_capture.hpp"

namespace phantom_air::gui {

HidWorker::HidWorker(QObject* parent) : QObject(parent) {
    qRegisterMetaType<phantom_air::Profile>();
    qRegisterMetaType<phantom_air::OwnedState>();
    qRegisterMetaType<phantom_air::DeviceInfo>();
    qRegisterMetaType<std::vector<std::string>>();

    reactive_fade_timer_ = new QTimer(this);
    reactive_fade_timer_->setInterval(40);
    connect(reactive_fade_timer_, &QTimer::timeout, this, &HidWorker::step_reactive_fade);
}

HidWorker::~HidWorker() {
    do_shutdown();
}

void HidWorker::do_shutdown() {
    reactive_enabled_ = false;
    setup_reactive_monitors(false);
    if (reactive_fade_timer_) reactive_fade_timer_->stop();
    if (backend_) {
        backend_->close();
        backend_.reset();
    }
}

void HidWorker::do_connect(bool simulate) {
    do_shutdown();
    last_error_.clear();
    last_known_hw_stage_ = -1;

    if (simulate) {
        backend_ = std::make_unique<SimulatorDevice>();
        emit connection_changed(true, backend_->info(), "");
        emit hardware_diff_ready("Simulator mode active");
        return;
    }

    auto devices = discover_devices();
    if (!devices.empty()) {
        try {
            backend_ = std::make_unique<HidrawDevice>(devices.front());
        } catch (const std::exception& ex) {
            last_error_ = ex.what();
        }
    }

    if (!backend_) {
        emit connection_changed(false, DeviceInfo{}, QString::fromStdString(last_error_));
        emit hardware_diff_ready(last_error_.empty() ? "Hardware disconnected"
                                                   : QString::fromStdString(last_error_));
        return;
    }

    emit connection_changed(true, backend_->info(), "");
    try {
        if (auto stage = backend_->read_live_dpi_stage(); stage.has_value()) {
            last_known_hw_stage_ = *stage;
            last_stage_poll_ = std::chrono::steady_clock::now();
            emit live_stage_changed(*stage);
        }
    } catch (...) {
    }
}

void HidWorker::do_poll_presence(bool simulate) {
    if (simulate) return;
    auto devices = discover_devices();
    std::string current_path =
        (backend_ && !backend_->info().simulated) ? backend_->info().path : std::string();

    if (!current_path.empty()) {
        bool still_present = std::any_of(devices.begin(), devices.end(), [&](const DeviceInfo& d) {
            return d.path == current_path;
        });
        if (!still_present) {
            do_shutdown();
            last_error_.clear();
            emit connection_changed(false, DeviceInfo{}, "");
            emit hardware_diff_ready("Hardware disconnected");
            return;
        }
        // Detect physical mouse DPI button presses instantaneously via HID IN activity
        // or periodic safe 1-byte check of 0x0018.
        bool activity = backend_->poll_input_activity();
        auto now = std::chrono::steady_clock::now();
        bool due = (now - last_stage_poll_) >= std::chrono::milliseconds(900);
        if (activity || due) {
            last_stage_poll_ = now;
            try {
                if (auto st = backend_->read_live_dpi_stage(); st.has_value()) {
                    if (*st != last_known_hw_stage_) {
                        last_known_hw_stage_ = *st;
                        emit live_stage_changed(*st);
                    }
                }
            } catch (...) {
            }
        }
    } else if (!devices.empty()) {
        do_connect(false);
    }
}

void HidWorker::enqueue_live_lighting(const Profile& profile) {
    {
        std::lock_guard<std::mutex> lk(pending_mutex_);
        pending_profile_ = profile;
        has_pending_light_ = true;
    }
    bool expected = false;
    if (light_flush_scheduled_.compare_exchange_strong(expected, true)) {
        QMetaObject::invokeMethod(this, &HidWorker::do_flush_live_lighting, Qt::QueuedConnection);
    }
}

void HidWorker::do_flush_live_lighting() {
    Profile prof;
    {
        std::lock_guard<std::mutex> lk(pending_mutex_);
        light_flush_scheduled_.store(false);
        if (!has_pending_light_) return;
        prof = std::move(pending_profile_);
        has_pending_light_ = false;
    }

    if (!backend_) return;
    try {
        prof.validate();
        const bool want_reactive =
            prof.lighting.mode == LightingMode::Reactive && prof.lighting.brightness > 0 &&
            prof.lighting.react_button_mask != 0;
        reactive_enabled_ = want_reactive;
        reactive_profile_ = prof;
        if (!want_reactive && reactive_fade_timer_) {
            reactive_fade_timer_->stop();
        }
        setup_reactive_monitors(want_reactive);

        backend_->apply_lighting(prof);
        if (!backend_->info().simulated &&
            (service_required(prof) || is_input_service_running())) {
            restart_input_service(prof);
        }
    } catch (const std::exception& ex) {
        emit apply_finished(false, false,
                            QString("Lighting sync failed: %1").arg(ex.what()), "");
    }
}

void HidWorker::enqueue_live_dpi(const Profile& profile) {
    {
        std::lock_guard<std::mutex> lk(pending_mutex_);
        pending_dpi_profile_ = profile;
        has_pending_dpi_ = true;
    }
    bool expected = false;
    if (dpi_flush_scheduled_.compare_exchange_strong(expected, true)) {
        QMetaObject::invokeMethod(this, &HidWorker::do_flush_live_dpi, Qt::QueuedConnection);
    }
}

void HidWorker::do_flush_live_dpi() {
    Profile prof;
    {
        std::lock_guard<std::mutex> lk(pending_mutex_);
        dpi_flush_scheduled_.store(false);
        if (!has_pending_dpi_) return;
        prof = std::move(pending_dpi_profile_);
        has_pending_dpi_ = false;
    }

    if (!backend_) return;
    try {
        prof.validate();
        backend_->apply_dpi(prof);
        last_known_hw_stage_ = prof.active_dpi_stage;
        last_stage_poll_ = std::chrono::steady_clock::now();
        if (!backend_->info().simulated &&
            (service_required(prof) || is_input_service_running())) {
            restart_input_service(prof);
        }
        emit live_stage_changed(prof.active_dpi_stage);
    } catch (const std::exception& ex) {
        emit apply_finished(false, true, QString("DPI sync failed: %1").arg(ex.what()), "");
    }
}

void HidWorker::do_sync_input_service(const Profile& profile) {
    if (backend_ && backend_->info().simulated) return;
    try {
        Profile effective = profile;
        effective.validate();
        if (service_required(effective) || is_input_service_running()) {
            restart_input_service(effective);
        }
    } catch (const std::exception& ex) {
        emit apply_finished(false, true, QString("Input daemon sync failed: %1").arg(ex.what()), "");
    }
}

void HidWorker::do_apply_active_stage(int stage) {
    if (stage < 0 || stage >= static_cast<int>(kDpiStageCount)) return;
    reactive_profile_.active_dpi_stage = stage;
    if (!backend_) return;
    try {
        backend_->apply_active_stage_only(stage);
        last_known_hw_stage_ = stage;
        last_stage_poll_ = std::chrono::steady_clock::now();
        emit live_stage_changed(stage);
    } catch (const std::exception& ex) {
        emit apply_finished(false, true, QString::fromStdString(ex.what()), "");
    }
}

void HidWorker::trigger_reactive_click_hw() {
    if (reactive_enabled_ && reactive_profile_.lighting.brightness > 0) {
        trigger_reactive_pulse();
    }
}

void HidWorker::setup_reactive_monitors(bool enable) {
    if (!enable) {
        for (auto& mon : reactive_monitors_) {
            if (mon.notifier) {
                mon.notifier->setEnabled(false);
                mon.notifier->deleteLater();
                mon.notifier = nullptr;
            }
            if (mon.fd >= 0) {
                ::close(mon.fd);
                mon.fd = -1;
            }
        }
        reactive_monitors_.clear();
        return;
    }
    if (!reactive_monitors_.empty()) return;

    std::error_code ec;
    const std::filesystem::path sys_input("/sys/class/input");
    for (const auto& entry : std::filesystem::directory_iterator(sys_input, ec)) {
        std::string name = entry.path().filename().string();
        if (name.rfind("event", 0) != 0) continue;
        std::ifstream vid_f(entry.path() / "device/id/vendor");
        std::ifstream pid_f(entry.path() / "device/id/product");
        std::string vid_s, pid_s;
        if (!(vid_f >> vid_s) || !(pid_f >> pid_s)) continue;
        std::uint32_t vid = 0, pid = 0;
        try {
            vid = std::stoul(vid_s, nullptr, 16);
            pid = std::stoul(pid_s, nullptr, 16);
        } catch (...) {
            continue;
        }
        if (vid != kUsbVendorId) continue;
        if (pid > 0xFFFF || !is_supported_product_id(static_cast<std::uint16_t>(pid))) {
            continue;
        }

        std::string dev_name;
        {
            std::ifstream name_f(entry.path() / "device/name");
            std::getline(name_f, dev_name);
            while (!dev_name.empty() &&
                   (dev_name.back() == '\r' || dev_name.back() == '\n' || dev_name.back() == ' ')) {
                dev_name.pop_back();
            }
        }
        const bool is_virtual_uinput = (dev_name == kServiceName);

        std::string dev_path = "/dev/input/" + name;
        int fd = ::open(dev_path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;

        auto* notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, [this, fd, is_virtual_uinput]() {
            struct input_event ev{};
            bool clicked = false;
            const bool daemon_owns_hw = is_input_service_running();
            while (::read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_KEY && (ev.value == 0 || ev.value == 1)) {
                    int btn_idx = -1;
                    if (ev.code == BTN_LEFT) btn_idx = 0;
                    else if (ev.code == BTN_RIGHT) btn_idx = 1;
                    else if (ev.code == BTN_MIDDLE) btn_idx = 2;
                    else if (ev.code == BTN_SIDE) btn_idx = 3;
                    else if (ev.code == BTN_EXTRA) btn_idx = 4;
                    if (btn_idx >= 0 && reactive_enabled_ &&
                        (reactive_profile_.lighting.react_button_mask & (1U << btn_idx)) != 0) {
                        if (ev.value == 1) clicked = true;
                        // When phantom-air-inputd is active, it sends Reactive HID flashes under EVIOCGRAB;
                        // only emit HID reports from the fallback monitor when no daemon is running.
                        if (!is_virtual_uinput && !daemon_owns_hw &&
                            backend_ && !backend_->info().simulated) {
                            try {
                                backend_->send_button_response_event(
                                    reactive_profile_, static_cast<std::size_t>(btn_idx),
                                    ev.value == 1);
                            } catch (...) {
                            }
                        }
                    }
                }
            }
            if (clicked && reactive_enabled_) {
                emit reactive_click_detected();
            }
        });
        reactive_monitors_.push_back(InputMonitor{fd, notifier});
    }
}

void HidWorker::trigger_reactive_pulse() {
    // Hardware handles click-reactive flash natively via LED_TYPE 12 (0x98).
}

void HidWorker::step_reactive_fade() {
    if (reactive_fade_timer_) reactive_fade_timer_->stop();
}

void HidWorker::do_refresh_state(const Profile& profile) {
    if (!backend_) {
        emit hardware_diff_ready(last_error_.empty() ? "Hardware disconnected"
                                                   : QString::fromStdString(last_error_));
        return;
    }
    if (backend_->info().simulated) {
        emit hardware_diff_ready("Simulator mode active");
        return;
    }
    try {
        auto blocks = backend_->read_blocks(profile_block_addresses(profile));
        auto state = decode_owned_state(blocks);
        if (state.active_stage.has_value() && *state.active_stage != last_known_hw_stage_) {
            last_known_hw_stage_ = *state.active_stage;
            emit live_stage_changed(*state.active_stage);
        }
        auto div = describe_divergence(state, profile);
        if (div.empty()) {
            emit hardware_diff_ready("Hardware matches active profile (all readable fields).");
        } else {
            std::string joined;
            for (std::size_t i = 0; i < div.size(); ++i) {
                if (i > 0) joined += "; ";
                joined += div[i];
            }
            emit hardware_diff_ready(QString::fromStdString("Hardware differs: " + joined));
        }
    } catch (const std::exception& ex) {
        emit hardware_diff_ready(QString("Unreadable: %1").arg(ex.what()));
    }
}

void HidWorker::do_apply_profile(const Profile& profile,
                                 const std::vector<std::string>& force_domains,
                                 bool preserve_hw_stage,
                                 bool silent_auto) {
    if (!backend_) {
        if (!silent_auto) {
            emit apply_finished(false, silent_auto,
                                QString::fromStdString(last_error_.empty() ? "Mouse is disconnected"
                                                                         : last_error_),
                                "");
        }
        return;
    }
    try {
        Profile effective = profile;
        if (preserve_hw_stage && !backend_->info().simulated) {
            if (auto hw = backend_->read_live_dpi_stage(); hw.has_value()) {
                if (effective.dpi_stages[static_cast<std::size_t>(*hw)].enabled) {
                    effective.active_dpi_stage = *hw;
                    last_known_hw_stage_ = *hw;
                }
            }
        }
        effective.validate();
        auto res = backend_->apply_profile(effective, force_domains);
        if (!backend_->info().simulated) {
            last_known_hw_stage_ = effective.active_dpi_stage;
        }
        bool host_started = false;
        if (!backend_->info().simulated) {
            host_started = restart_input_service(effective);
        }

        std::ostringstream log;
        log << "Applied to " << (backend_->info().simulated ? "simulator" : backend_->info().path) << ":\n";
        log << "Written domains: " << (res.written_domains.empty() ? "none (memory unchanged)" : "");
        for (std::size_t i = 0; i < res.written_domains.size(); ++i) {
            if (i > 0) log << ", ";
            log << res.written_domains[i];
        }
        log << "\nPackets (" << res.packets.size() << "):\n";
        for (const auto& p : res.packets) {
            log << "  " << format_packet(p) << '\n';
        }

        std::string msg = res.written_domains.empty()
                              ? (silent_auto ? "Synced live settings" : "Applied & live reports refreshed")
                              : (silent_auto ? "Auto-synced EEPROM" : "Saved to mouse & verified");
        if (host_started) msg += " + daemon active";

        emit live_stage_changed(effective.active_dpi_stage);
        emit apply_finished(true, silent_auto, QString::fromStdString(msg),
                            QString::fromStdString(log.str()));
        do_refresh_state(effective);
    } catch (const std::exception& ex) {
        emit apply_finished(false, silent_auto, QString::fromStdString(ex.what()), "");
    }
}

void HidWorker::do_dry_run(const Profile& profile) {
    if (!backend_) {
        emit dry_run_finished(false, QString::fromStdString(
                                         last_error_.empty() ? "Mouse is disconnected"
                                                             : last_error_));
        return;
    }
    try {
        profile.validate();
        auto blocks = backend_->read_blocks(profile_block_addresses(profile));
        auto plan = plan_memory_writes(profile, blocks);
        std::ostringstream out;
        if (plan.writes.empty()) {
            out << "Dry-run: No EEPROM blocks differ; only live fire-interval & lighting reports would be sent.\n";
        } else {
            out << "Dry-run: Would write " << plan.writes.size() << " block(s):\n";
            for (const auto& [addr, bytes] : plan.writes) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "0x%04x", addr);
                out << "  " << buf << ": ";
                for (std::uint8_t b : bytes) {
                    std::snprintf(buf, sizeof(buf), "%02X ", b);
                    out << buf;
                }
                out << '\n';
            }
        }
        out << "Live packets preview:\n";
        out << "  " << format_packet(encode_fire_interval(profile.fire_interval_ms)) << '\n';
        if (profile.lighting.mode == LightingMode::SingleStatic) {
            for (std::size_t i = 0; i < kDpiStageCount; ++i) {
                out << "  " << format_packet(encode_color(static_cast<int>(i), profile.lighting.color)) << '\n';
            }
        }
        emit dry_run_finished(true, QString::fromStdString(out.str()));
    } catch (const std::exception& ex) {
        emit dry_run_finished(false, QString::fromStdString(ex.what()));
    }
}

void HidWorker::do_pull_from_device(const Profile& profile) {
    if (!backend_) {
        emit pull_finished(false, "Mouse is disconnected", {}, {});
        return;
    }
    try {
        auto blocks = backend_->read_blocks(profile_block_addresses(profile));
        auto state = decode_owned_state(blocks);
        auto div = describe_divergence(state, profile);
        QStringList qdiv;
        for (const auto& s : div) qdiv.push_back(QString::fromStdString(s));
        emit pull_finished(true, "", state, qdiv);
    } catch (const std::exception& ex) {
        emit pull_finished(false, QString::fromStdString(ex.what()), {}, {});
    }
}

void HidWorker::do_baseline_reset() {
    auto* hid = dynamic_cast<HidrawDevice*>(backend_.get());
    if (!hid) {
        emit baseline_finished(false, "Official baseline reset requires a physical connected mouse");
        return;
    }
    try {
        auto capture = load_baseline_capture();
        std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>> txs;
        txs.reserve(capture.transactions.size());
        for (const auto& tx : capture.transactions) txs.emplace_back(tx.address, tx.data);
        std::vector<Packet> direct_tail;
        for (const auto& d : capture.direct_reports) {
            if (d.size() == kFeatureReportLength && d[0] == kFeatureReportId && d[1] == 0x18 && d[2] == 0x10) {
                Packet p{};
                std::copy(d.begin(), d.end(), p.begin());
                direct_tail.push_back(p);
            }
        }
        std::size_t count = hid->replay_transactions(txs, direct_tail);
        emit baseline_finished(true, QString("Replayed %1 baseline transactions — unplug mouse for ~10s, then reconnect").arg(count));
    } catch (const std::exception& ex) {
        emit baseline_finished(false, QString::fromStdString(ex.what()));
    }
}

}  // namespace phantom_air::gui
