#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "phantom_air/models.hpp"

namespace phantom_air {

class InputServiceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

bool service_required(const Profile& profile);

// KDE Plasma libinput mirroring helpers (pure + filesystem wrapper).
std::pair<std::vector<std::string>, bool> mirror_kcm_groups(const std::vector<std::string>& lines);
bool sync_desktop_pointer_settings();
std::filesystem::path kcm_input_rc_path();

// Daemon lifecycle management for GUI/CLI.
std::filesystem::path input_service_pid_path();
std::filesystem::path input_service_log_path();
std::filesystem::path find_input_daemon_binary();
void stop_input_service();
bool restart_input_service(const Profile& profile,
                           const std::optional<std::filesystem::path>& cfg_path = std::nullopt);
bool is_input_service_running();

// Abstract event sink so unit tests can verify exact evdev outputs without /dev/uinput.
class InputEmitter {
public:
    virtual ~InputEmitter() = default;
    virtual void write(std::uint16_t type, std::uint16_t code, std::int32_t value) = 0;
    virtual void syn() = 0;
};

class UInputEmitter : public InputEmitter {
public:
    UInputEmitter(const std::vector<int>& rel_bits,
                  const std::vector<int>& msc_bits,
                  const std::vector<int>& existing_keys);
    ~UInputEmitter() override;

    UInputEmitter(const UInputEmitter&) = delete;
    UInputEmitter& operator=(const UInputEmitter&) = delete;

    void write(std::uint16_t type, std::uint16_t code, std::int32_t value) override;
    void syn() override;

private:
    int fd_ = -1;
};

struct PhysicalInputDevice {
    std::string path;
    std::string name;
    int fd = -1;
    std::vector<int> rel_bits;
    std::vector<int> msc_bits;
    std::vector<int> key_bits;
};

PhysicalInputDevice open_physical_mouse();

struct ProbeResult {
    std::vector<std::string> presses;
    bool right_as_right = false;
};

ProbeResult probe_physical_buttons(double seconds,
                                   const std::function<void(const std::string&)>& on_press = {});

class Remapper {
public:
    using HardwareFactory = std::function<std::unique_ptr<class DeviceBackend>()>;

    Remapper(InputEmitter& output,
             Configuration config,
             std::optional<std::filesystem::path> config_override = std::nullopt,
             HardwareFactory hardware_factory = {});
    ~Remapper();

    void handle_event(std::uint16_t type, std::uint16_t code, std::int32_t value);
    void binding_event(std::size_t button_index, std::int32_t value);
    void execute_macro_event(const MacroEvent& event, const std::atomic<bool>* cancelled = nullptr);

    void stop_all_workers();
    void update_config(const Configuration& new_config);

private:
    struct ActiveWorker {
        std::shared_ptr<std::atomic<bool>> stop_flag;
        std::thread worker;
    };

    void emit_event(std::uint16_t type, std::uint16_t code, std::int32_t value);
    void emit_chord(const std::vector<int>& codes);
    void emit_sequence(const std::vector<int>& codes);
    void emit_clicks(int button_code, int count, int interval_ms,
                     const std::shared_ptr<std::atomic<bool>>& stop_flag);
    void run_rapid_fire(std::shared_ptr<std::atomic<bool>> stop_flag);
    void run_macro(std::size_t macro_index, std::shared_ptr<std::atomic<bool>> stop_flag);
    void cycle_dpi(int direction);
    void next_lighting();
    void next_profile();
    DeviceBackend& ensure_hardware();

    InputEmitter& output_;
    Configuration config_;
    std::optional<std::filesystem::path> config_path_;
    HardwareFactory hardware_factory_;
    std::unique_ptr<DeviceBackend> hardware_;

    std::mutex emit_mutex_;
    std::mutex state_mutex_;
    bool precision_ = false;
    double precision_x_ = 0.0;
    double precision_y_ = 0.0;
    std::map<std::size_t, ActiveWorker> workers_;
};

int run_input_daemon(const std::optional<std::filesystem::path>& cfg_path = std::nullopt,
                     bool watch_hotplug = true);

}  // namespace phantom_air
