#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "phantom_air/device.hpp"
#include "phantom_air/models.hpp"

class QSocketNotifier;
class QTimer;

namespace phantom_air::gui {

class HidWorker : public QObject {
    Q_OBJECT

public:
    explicit HidWorker(QObject* parent = nullptr);
    ~HidWorker() override;

    void enqueue_live_lighting(const Profile& profile);
    void enqueue_live_dpi(const Profile& profile);

public slots:
    void do_connect(bool simulate);
    void do_poll_presence(bool simulate);
    void do_flush_live_lighting();
    void do_flush_live_dpi();
    void do_apply_active_stage(int stage);
    void do_sync_input_service(const phantom_air::Profile& profile);
    void trigger_reactive_click_hw();
    void do_apply_profile(const phantom_air::Profile& profile,
                          const std::vector<std::string>& force_domains,
                          bool preserve_hw_stage,
                          bool silent_auto);
    void do_refresh_state(const phantom_air::Profile& profile);
    void do_dry_run(const phantom_air::Profile& profile);
    void do_pull_from_device(const phantom_air::Profile& profile);
    void do_baseline_reset();
    void do_shutdown();

signals:
    void connection_changed(bool connected, const phantom_air::DeviceInfo& info,
                            const QString& error);
    void live_stage_changed(int hw_stage);
    void reactive_click_detected();
    void hardware_diff_ready(const QString& summary);
    void apply_finished(bool ok, bool silent_auto, const QString& status, const QString& packet_log);
    void dry_run_finished(bool ok, const QString& log_or_error);
    void pull_finished(bool ok, const QString& error, const phantom_air::OwnedState& state,
                       const QStringList& divergence);
    void baseline_finished(bool ok, const QString& msg);

private:
    void setup_reactive_monitors(bool enable);
    void trigger_reactive_pulse();
    void step_reactive_fade();

    struct InputMonitor {
        int fd = -1;
        QSocketNotifier* notifier = nullptr;
    };

    std::unique_ptr<DeviceBackend> backend_;
    std::string last_error_;

    int last_known_hw_stage_ = -1;
    std::chrono::steady_clock::time_point last_stage_poll_;

    bool reactive_enabled_ = false;
    Profile reactive_profile_;
    std::vector<InputMonitor> reactive_monitors_;
    QTimer* reactive_fade_timer_ = nullptr;

    std::mutex pending_mutex_;
    bool has_pending_light_ = false;
    Profile pending_profile_;
    std::atomic<bool> light_flush_scheduled_{false};
    bool has_pending_dpi_ = false;
    Profile pending_dpi_profile_;
    std::atomic<bool> dpi_flush_scheduled_{false};
};

}  // namespace phantom_air::gui

Q_DECLARE_METATYPE(phantom_air::Profile)
Q_DECLARE_METATYPE(phantom_air::OwnedState)
Q_DECLARE_METATYPE(phantom_air::DeviceInfo)
Q_DECLARE_METATYPE(std::vector<std::string>)
