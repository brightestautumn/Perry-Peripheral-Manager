#include "phantom_air/input_service.hpp"

#include "phantom_air/constants.hpp"
#include "phantom_air/device.hpp"
#include "phantom_air/input_codes.hpp"
#include "phantom_air/protocol.hpp"
#include "phantom_air/storage.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <regex>
#include <set>
#include <sstream>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace phantom_air {

namespace {

constexpr std::array<int, 5> kPhysicalBtnCodes = {
    BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA,
};

constexpr std::array<std::string_view, 5> kMirroredPrefixes = {
    "Pointer", "NaturalScroll", "LeftHanded", "MiddleButtonEmulation", "ScrollMethod",
};

std::atomic<bool> g_daemon_stop{false};
std::atomic<bool> g_daemon_reload{false};

void signal_handler(int) {
    g_daemon_stop.store(true);
}

void reload_signal_handler(int) {
    g_daemon_reload.store(true);
}

void install_daemon_signal_handlers() {
    struct sigaction sa_stop{};
    sa_stop.sa_handler = signal_handler;
    sigemptyset(&sa_stop.sa_mask);
    ::sigaction(SIGTERM, &sa_stop, nullptr);
    ::sigaction(SIGINT, &sa_stop, nullptr);

    struct sigaction sa_reload{};
    sa_reload.sa_handler = reload_signal_handler;
    sigemptyset(&sa_reload.sa_mask);
    ::sigaction(SIGHUP, &sa_reload, nullptr);
}

void sleep_cancellable_ms(int ms, const std::atomic<bool>* cancelled) {
    if (ms <= 0) return;
    if (!cancelled) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        return;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (!cancelled->load()) {
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto slice = std::min<std::chrono::milliseconds>(
            std::chrono::milliseconds(10),
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now));
        if (slice.count() > 0) {
            std::this_thread::sleep_for(slice);
        } else {
            break;
        }
    }
}

bool starts_with_mirrored_prefix(std::string_view key) {
    for (auto prefix : kMirroredPrefixes) {
        if (key.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    return false;
}

std::string trim_copy(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    return std::string(sv);
}

bool test_bit(const std::vector<unsigned long>& bits, int bit) {
    constexpr std::size_t bits_per_long = sizeof(unsigned long) * 8;
    std::size_t idx = static_cast<std::size_t>(bit) / bits_per_long;
    std::size_t off = static_cast<std::size_t>(bit) % bits_per_long;
    if (idx >= bits.size()) return false;
    return (bits[idx] & (1UL << off)) != 0;
}

std::vector<int> read_ev_bits(int fd, int ev_type, int max_code) {
    constexpr std::size_t bits_per_long = sizeof(unsigned long) * 8;
    std::size_t longs = (static_cast<std::size_t>(max_code) + bits_per_long) / bits_per_long;
    std::vector<unsigned long> bits(longs, 0);
    if (::ioctl(fd, EVIOCGBIT(ev_type, longs * sizeof(unsigned long)), bits.data()) < 0) {
        return {};
    }
    std::vector<int> set_bits;
    for (int code = 0; code <= max_code; ++code) {
        if (test_bit(bits, code)) {
            set_bits.push_back(code);
        }
    }
    return set_bits;
}

int mouse_button_code(std::string_view action) {
    if (action == "left") return BTN_LEFT;
    if (action == "right") return BTN_RIGHT;
    if (action == "middle") return BTN_MIDDLE;
    if (action == "back") return BTN_SIDE;
    if (action == "forward") return BTN_EXTRA;
    throw InputServiceError("Unknown mouse action: " + std::string(action));
}

int media_key_code(std::string_view action) {
    if (action == "play_pause") return KEY_PLAYPAUSE;
    if (action == "volume_up") return KEY_VOLUMEUP;
    if (action == "volume_down") return KEY_VOLUMEDOWN;
    if (action == "next_song") return KEY_NEXTSONG;
    if (action == "prev_song") return KEY_PREVIOUSSONG;
    if (action == "mute") return KEY_MUTE;
    if (action == "stop") return KEY_STOPCD;
    throw InputServiceError("Unknown media action: " + std::string(action));
}

bool executable_exists(const std::string& name) {
    const char* path_env = std::getenv("PATH");
    if (!path_env) return false;
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
        if (dir.empty()) continue;
        std::filesystem::path candidate = std::filesystem::path(dir) / name;
        if (::access(candidate.c_str(), X_OK) == 0) {
            return true;
        }
    }
    return false;
}

int run_quiet(const std::vector<const char*>& argv) {
    pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        std::vector<char*> args;
        for (const char* a : argv) args.push_back(const_cast<char*>(a));
        args.push_back(nullptr);
        ::execvp(args[0], args.data());
        _exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace

bool service_required(const Profile& profile) {
    return profile_requires_host(profile) ||
           (profile.lighting.mode == LightingMode::Reactive &&
            profile.lighting.react_button_mask != 0);
}

std::filesystem::path kcm_input_rc_path() {
    const char* home = std::getenv("HOME");
    std::filesystem::path base = (home && *home) ? std::filesystem::path(home) : std::filesystem::temp_directory_path();
    return base / ".config" / "kcminputrc";
}

std::pair<std::vector<std::string>, bool> mirror_kcm_groups(const std::vector<std::string>& lines) {
    static const std::regex kcm_group(R"(^\[Libinput\]\[(\d+)\]\[(\d+)\]\[(.+)\]$)");
    std::vector<std::map<std::string, std::string>> sources;
    std::map<std::string, std::string>* current = nullptr;

    for (const auto& line : lines) {
        std::string trimmed = trim_copy(line);
        std::smatch m;
        if (std::regex_match(trimmed, m, kcm_group)) {
            current = nullptr;
            unsigned long vid = std::stoul(m[1].str());
            unsigned long pid = std::stoul(m[2].str());
            if (vid == kUsbVendorId && pid <= 0xFFFF &&
                is_supported_product_id(static_cast<std::uint16_t>(pid)) &&
                m[3].str() != kServiceName) {
                sources.emplace_back();
                current = &sources.back();
            }
            continue;
        }
        if (current != nullptr && !line.empty() && line[0] != '#' && line[0] != '[') {
            auto eq = line.find('=');
            if (eq != std::string::npos) {
                std::string key = trim_copy(std::string_view(line).substr(0, eq));
                std::string val = trim_copy(std::string_view(line).substr(eq + 1));
                if (starts_with_mirrored_prefix(key)) {
                    (*current)[key] = val;
                }
            }
        } else if (!line.empty() && line[0] == '[') {
            current = nullptr;
        }
    }

    if (sources.empty()) {
        return {lines, false};
    }
    std::map<std::string, std::string> merged;
    for (const auto& src : sources) {
        for (const auto& [k, v] : src) {
            merged[k] = v;
        }
    }
    if (merged.empty()) {
        return {lines, false};
    }

    std::string target_header = "[Libinput][" + std::to_string(kUsbVendorId) + "][" +
                                std::to_string(kUsbProductId) + "][" + std::string(kServiceName) + "]";

    std::vector<std::string> output;
    bool changed = false;
    bool inside_target = false;
    std::set<std::string> written;

    auto flush_missing = [&]() {
        for (const auto& [k, v] : merged) {
            if (written.count(k) == 0) {
                output.push_back(k + "=" + v);
                changed = true;
            }
        }
    };

    for (const auto& line : lines) {
        std::string stripped = trim_copy(line);
        if (stripped == target_header) {
            inside_target = true;
            output.push_back(line);
            continue;
        }
        if (inside_target && !stripped.empty() && stripped.front() == '[' &&
            stripped.back() == ']' && stripped != target_header) {
            flush_missing();
            inside_target = false;
            output.push_back(line);
            continue;
        }
        if (inside_target && stripped.find('=') != std::string::npos && stripped.front() != '#') {
            auto eq = stripped.find('=');
            std::string key = trim_copy(std::string_view(stripped).substr(0, eq));
            std::string val = trim_copy(std::string_view(stripped).substr(eq + 1));
            if (auto it = merged.find(key); it != merged.end()) {
                if (val != it->second) {
                    changed = true;
                }
                output.push_back(key + "=" + it->second);
                written.insert(key);
                continue;
            }
            output.push_back(line);
            continue;
        }
        if (inside_target && !stripped.empty() && stripped.front() != '#') {
            flush_missing();
            inside_target = false;
        }
        output.push_back(line);
    }

    if (inside_target) {
        flush_missing();
    }

    bool has_header = std::any_of(output.begin(), output.end(), [&](const std::string& l) {
        return trim_copy(l) == target_header;
    });
    if (!has_header) {
        output.push_back("");
        output.push_back(target_header);
        for (const auto& [k, v] : merged) {
            output.push_back(k + "=" + v);
        }
        changed = true;
    }

    return {output, changed};
}

bool sync_desktop_pointer_settings() {
    auto path = kcm_input_rc_path();
    std::ifstream in(path);
    if (!in) return false;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        lines.push_back(line);
    }
    in.close();

    auto [updated, changed] = mirror_kcm_groups(lines);
    if (!changed) return false;

    std::ostringstream payload;
    for (const auto& l : updated) {
        payload << l << '\n';
    }
    std::string data = payload.str();

    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::string tmpl = (path.parent_path() / "kcminputrc-XXXXXX.tmp").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = ::mkstemps(buf.data(), 4);
    if (fd < 0) return false;
    std::filesystem::path tmp_path(buf.data());
    ssize_t wr = ::write(fd, data.data(), data.size());
    ::close(fd);
    if (wr < 0 || static_cast<std::size_t>(wr) != data.size()) {
        std::filesystem::remove(tmp_path, ec);
        return false;
    }
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        std::filesystem::remove(tmp_path, ec);
        return false;
    }

    if (executable_exists("gdbus")) {
        run_quiet({"gdbus", "call", "--session", "--dest", "org.kde.KWin",
                   "--object-path", "/KWin", "--method", "org.kde.KWin.reconfigure"});
    } else if (executable_exists("qdbus")) {
        run_quiet({"qdbus", "org.kde.KWin", "/KWin", "reconfigure"});
    }
    return true;
}

std::filesystem::path input_service_pid_path() {
    return config_dir() / "input-service.pid";
}

std::filesystem::path input_service_log_path() {
    return config_dir() / "input-service.log";
}

std::filesystem::path find_input_daemon_binary() {
    char exe[4096] = {};
    ssize_t len = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (len > 0) {
        exe[len] = '\0';
        std::filesystem::path sibling = std::filesystem::path(exe).parent_path() / "phantom-air-inputd";
        if (::access(sibling.c_str(), X_OK) == 0) {
            return sibling;
        }
    }
    const char* path_env = std::getenv("PATH");
    if (path_env) {
        std::stringstream ss(path_env);
        std::string dir;
        while (std::getline(ss, dir, ':')) {
            if (dir.empty()) continue;
            auto candidate = std::filesystem::path(dir) / "phantom-air-inputd";
            if (::access(candidate.c_str(), X_OK) == 0) {
                return candidate;
            }
        }
    }
    return "phantom-air-inputd";
}

std::optional<pid_t> find_running_input_service_pid() {
    auto pid_file = input_service_pid_path();
    std::ifstream in(pid_file);
    if (!in) return std::nullopt;
    pid_t pid = 0;
    if (!(in >> pid) || pid <= 1) return std::nullopt;
    if (::kill(pid, 0) != 0) return std::nullopt;
    std::ifstream cmdline("/proc/" + std::to_string(pid) + "/cmdline", std::ios::binary);
    std::string cmd((std::istreambuf_iterator<char>(cmdline)),
                    std::istreambuf_iterator<char>());
    if (cmd.find("phantom-air-inputd") != std::string::npos ||
        cmd.find("phantom_air.input_service") != std::string::npos) {
        return pid;
    }
    return std::nullopt;
}

void stop_input_service() {
    auto pid_file = input_service_pid_path();
    if (auto pid = find_running_input_service_pid(); pid.has_value()) {
        ::kill(*pid, SIGTERM);
        for (int i = 0; i < 20; ++i) {
            if (::kill(*pid, 0) != 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }
    std::error_code ec;
    std::filesystem::remove(pid_file, ec);
}

bool is_input_service_running() {
    return find_running_input_service_pid().has_value();
}

bool restart_input_service(const Profile& profile,
                           const std::optional<std::filesystem::path>& cfg_path) {
    if (!service_required(profile)) {
        stop_input_service();
        if (executable_exists("systemctl")) {
            run_quiet({"systemctl", "--user", "stop", "phantom-air-input.service"});
        }
        return false;
    }

    // Hot-reload the live daemon via SIGHUP when already running on default config so EVIOCGRAB
    // stays seamless and systemd start-limit throttling is never hit on rapid GUI/lighting edits.
    if (!cfg_path.has_value()) {
        if (auto pid = find_running_input_service_pid(); pid.has_value()) {
            if (::kill(*pid, SIGHUP) == 0) {
                sync_desktop_pointer_settings();
                return true;
            }
        }
    }

    stop_input_service();

    const char* home = std::getenv("HOME");
    if (home && !cfg_path.has_value()) {
        auto unit = std::filesystem::path(home) / ".config/systemd/user/phantom-air-input.service";
        if (std::filesystem::exists(unit) && executable_exists("systemctl")) {
            run_quiet({"systemctl", "--user", "reset-failed", "phantom-air-input.service"});
            if (run_quiet({"systemctl", "--user", "restart", "phantom-air-input.service"}) == 0) {
                sync_desktop_pointer_settings();
                return true;
            }
        }
    }

    auto daemon_bin = find_input_daemon_binary();
    auto log_path = input_service_log_path();
    std::error_code ec;
    std::filesystem::create_directories(log_path.parent_path(), ec);
    int log_fd = ::open(log_path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);

    pid_t pid = ::fork();
    if (pid < 0) {
        if (log_fd >= 0) ::close(log_fd);
        throw InputServiceError("Failed to spawn phantom-air-inputd");
    }
    if (pid == 0) {
        ::setsid();
        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::close(devnull);
        }
        if (log_fd >= 0) {
            ::dup2(log_fd, STDOUT_FILENO);
            ::dup2(log_fd, STDERR_FILENO);
            ::close(log_fd);
        }
        std::vector<std::string> arg_storage;
        arg_storage.push_back(daemon_bin.string());
        if (cfg_path.has_value()) {
            arg_storage.push_back("--config");
            arg_storage.push_back(cfg_path->string());
        }
        std::vector<char*> argv;
        for (auto& s : arg_storage) argv.push_back(s.data());
        argv.push_back(nullptr);
        ::execvp(daemon_bin.c_str(), argv.data());
        _exit(127);
    }
    if (log_fd >= 0) ::close(log_fd);
    sync_desktop_pointer_settings();
    return true;
}

UInputEmitter::UInputEmitter(const std::vector<int>& rel_bits,
                             const std::vector<int>& msc_bits,
                             const std::vector<int>& existing_keys) {
    fd_ = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        int err = errno;
        throw InputServiceError(std::string("Cannot open /dev/uinput: ") + std::strerror(err));
    }
    auto setup_failed = [&](const char* msg) {
        int err = errno;
        ::close(fd_);
        fd_ = -1;
        throw InputServiceError(std::string(msg) + ": " + std::strerror(err));
    };

    if (::ioctl(fd_, UI_SET_EVBIT, EV_SYN) < 0) setup_failed("UI_SET_EVBIT EV_SYN");
    if (::ioctl(fd_, UI_SET_EVBIT, EV_KEY) < 0) setup_failed("UI_SET_EVBIT EV_KEY");
    if (!rel_bits.empty() && ::ioctl(fd_, UI_SET_EVBIT, EV_REL) < 0) setup_failed("UI_SET_EVBIT EV_REL");
    if (!msc_bits.empty() && ::ioctl(fd_, UI_SET_EVBIT, EV_MSC) < 0) setup_failed("UI_SET_EVBIT EV_MSC");

    for (int r : rel_bits) {
        ::ioctl(fd_, UI_SET_RELBIT, r);
    }
    for (int m : msc_bits) {
        ::ioctl(fd_, UI_SET_MSCBIT, m);
    }
    std::set<int> keys(existing_keys.begin(), existing_keys.end());
    for (int k = 1; k <= KEY_MAX; ++k) {
        keys.insert(k);
    }
    for (int k : keys) {
        ::ioctl(fd_, UI_SET_KEYBIT, k);
    }

    struct uinput_setup setup{};
    setup.id.bustype = BUS_USB;
    setup.id.vendor = kUsbVendorId;
    setup.id.product = kUsbProductId;
    setup.id.version = 0x0110;
    std::snprintf(setup.name, sizeof(setup.name), "%.*s",
                  static_cast<int>(kServiceName.size()), kServiceName.data());

    if (::ioctl(fd_, UI_DEV_SETUP, &setup) < 0) setup_failed("UI_DEV_SETUP");
    if (::ioctl(fd_, UI_DEV_CREATE) < 0) setup_failed("UI_DEV_CREATE");
}

UInputEmitter::~UInputEmitter() {
    if (fd_ >= 0) {
        ::ioctl(fd_, UI_DEV_DESTROY);
        ::close(fd_);
        fd_ = -1;
    }
}

void UInputEmitter::write(std::uint16_t type, std::uint16_t code, std::int32_t value) {
    struct input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    ssize_t n = ::write(fd_, &ev, sizeof(ev));
    if (n < 0) {
        throw InputServiceError(std::string("uinput write failed: ") + std::strerror(errno));
    }
}

void UInputEmitter::syn() {
    write(EV_SYN, SYN_REPORT, 0);
}

PhysicalInputDevice open_physical_mouse() {
    std::vector<std::filesystem::path> candidates;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input", ec)) {
        if (entry.path().filename().string().rfind("event", 0) == 0) {
            candidates.push_back(entry.path());
        }
    }
    std::sort(candidates.begin(), candidates.end());

    for (const auto& path : candidates) {
        int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;

        struct input_id id{};
        char name_buf[256] = {};
        if (::ioctl(fd, EVIOCGID, &id) == 0 && id.vendor == kUsbVendorId &&
            is_supported_product_id(id.product)) {
            ::ioctl(fd, EVIOCGNAME(sizeof(name_buf)), name_buf);
            std::string dev_name(name_buf);
            auto rel_bits = read_ev_bits(fd, EV_REL, REL_MAX);
            auto key_bits = read_ev_bits(fd, EV_KEY, KEY_MAX);
            auto msc_bits = read_ev_bits(fd, EV_MSC, MSC_MAX);

            bool has_x = std::find(rel_bits.begin(), rel_bits.end(), REL_X) != rel_bits.end();
            bool has_y = std::find(rel_bits.begin(), rel_bits.end(), REL_Y) != rel_bits.end();
            bool has_left = std::find(key_bits.begin(), key_bits.end(), BTN_LEFT) != key_bits.end();

            if (dev_name != kServiceName && has_x && has_y && has_left) {
                return PhysicalInputDevice{
                    path.string(),
                    std::move(dev_name),
                    fd,
                    std::move(rel_bits),
                    std::move(msc_bits),
                    std::move(key_bits),
                };
            }
        }
        ::close(fd);
    }
    throw InputServiceError("Phantom Air pointer event interface was not found");
}

ProbeResult probe_physical_buttons(double seconds,
                                   const std::function<void(const std::string&)>& on_press) {
    auto dev = open_physical_mouse();
    ProbeResult result;
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::duration<double>(seconds);
    try {
        while (std::chrono::steady_clock::now() < deadline) {
            struct pollfd pfd{};
            pfd.fd = dev.fd;
            pfd.events = POLLIN;
            int r = ::poll(&pfd, 1, 150);
            if (r <= 0) continue;

            struct input_event ev{};
            while (::read(dev.fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
                if (ev.type == EV_KEY && ev.value == 1) {
                    std::string name = input_code_name(ev.code);
                    result.presses.push_back(name);
                    if (name == "BTN_RIGHT") {
                        result.right_as_right = true;
                    }
                    if (on_press) on_press(name);
                }
            }
        }
    } catch (...) {
        ::close(dev.fd);
        throw;
    }
    ::close(dev.fd);
    return result;
}

Remapper::Remapper(InputEmitter& output,
                   Configuration config,
                   std::optional<std::filesystem::path> config_override,
                   HardwareFactory hardware_factory)
    : output_(output),
      config_(std::move(config)),
      config_path_(std::move(config_override)),
      hardware_factory_(std::move(hardware_factory)) {}

Remapper::~Remapper() {
    stop_all_workers();
    if (hardware_) {
        hardware_->close();
    }
}

void Remapper::stop_all_workers() {
    std::map<std::size_t, ActiveWorker> local;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        local.swap(workers_);
    }
    for (auto& [_, w] : local) {
        w.stop_flag->store(true);
    }
    for (auto& [_, w] : local) {
        if (w.worker.joinable()) {
            w.worker.join();
        }
    }
}

void Remapper::update_config(const Configuration& new_config) {
    stop_all_workers();
    std::lock_guard<std::mutex> lk(state_mutex_);
    config_ = new_config;
    precision_ = false;
    precision_x_ = 0.0;
    precision_y_ = 0.0;
}

DeviceBackend& Remapper::ensure_hardware() {
    if (!hardware_) {
        if (hardware_factory_) {
            hardware_ = hardware_factory_();
        } else {
            auto backend = connect(false);
            if (backend->info().simulated) {
                throw InputServiceError("Physical Phantom Air HID interface was not found");
            }
            hardware_ = std::move(backend);
        }
    }
    return *hardware_;
}

void Remapper::emit_event(std::uint16_t type, std::uint16_t code, std::int32_t value) {
    std::lock_guard<std::mutex> lk(emit_mutex_);
    output_.write(type, code, value);
    output_.syn();
}

void Remapper::emit_chord(const std::vector<int>& codes) {
    {
        std::lock_guard<std::mutex> lk(emit_mutex_);
        for (int code : codes) {
            output_.write(EV_KEY, static_cast<std::uint16_t>(code), 1);
        }
        output_.syn();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    {
        std::lock_guard<std::mutex> lk(emit_mutex_);
        for (auto it = codes.rbegin(); it != codes.rend(); ++it) {
            output_.write(EV_KEY, static_cast<std::uint16_t>(*it), 0);
        }
        output_.syn();
    }
}

void Remapper::emit_sequence(const std::vector<int>& codes) {
    for (int code : codes) {
        emit_event(EV_KEY, static_cast<std::uint16_t>(code), 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        emit_event(EV_KEY, static_cast<std::uint16_t>(code), 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
}

void Remapper::emit_clicks(int button_code, int count, int interval_ms,
                           const std::shared_ptr<std::atomic<bool>>& stop_flag) {
    int hold_ms = std::min(6, std::max(1, interval_ms / 4));
    int rest_ms = std::max(0, interval_ms - hold_ms);
    for (int i = 0; i < count; ++i) {
        if (stop_flag && stop_flag->load()) return;
        emit_event(EV_KEY, static_cast<std::uint16_t>(button_code), 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(hold_ms));
        emit_event(EV_KEY, static_cast<std::uint16_t>(button_code), 0);
        if (rest_ms > 0) {
            sleep_cancellable_ms(rest_ms, stop_flag.get());
        }
    }
}

void Remapper::run_rapid_fire(std::shared_ptr<std::atomic<bool>> stop_flag) {
    int interval_ms = 80;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        interval_ms = config_.profiles[static_cast<std::size_t>(config_.active_profile)].fire_interval_ms;
    }
    while (!stop_flag->load()) {
        emit_clicks(BTN_LEFT, 1, interval_ms, stop_flag);
    }
}

void Remapper::execute_macro_event(const MacroEvent& event, const std::atomic<bool>* cancelled) {
    if (cancelled && cancelled->load()) return;
    if (event.kind == "delay") {
        int ms = std::stoi(event.value);
        if (ms > 0) {
            sleep_cancellable_ms(ms, cancelled);
        }
        return;
    }
    if (event.kind == "key_down" || event.kind == "key_up" ||
        event.kind == "mouse_down" || event.kind == "mouse_up") {
        auto code = resolve_input_code(event.value);
        if (!code.has_value()) {
            throw InputServiceError("Unknown Linux input key: " + event.value);
        }
        std::int32_t val = (event.kind == "key_down" || event.kind == "mouse_down") ? 1 : 0;
        emit_event(EV_KEY, static_cast<std::uint16_t>(*code), val);
    } else if (event.kind == "move") {
        auto comma = event.value.find(',');
        int dx = std::stoi(event.value.substr(0, comma));
        int dy = std::stoi(event.value.substr(comma + 1));
        std::lock_guard<std::mutex> lk(emit_mutex_);
        output_.write(EV_REL, REL_X, dx);
        output_.write(EV_REL, REL_Y, dy);
        output_.syn();
    } else if (event.kind == "wheel") {
        int delta = std::stoi(event.value);
        emit_event(EV_REL, REL_WHEEL, delta);
    }
    if (event.delay_ms > 0) {
        sleep_cancellable_ms(event.delay_ms, cancelled);
    }
}

void Remapper::run_macro(std::size_t macro_index, std::shared_ptr<std::atomic<bool>> stop_flag) {
    Macro macro;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        if (macro_index >= config_.macros.size()) return;
        macro = config_.macros[macro_index];
    }
    if (macro.events.empty()) return;

    int count = (macro.repeat == "count") ? macro.repeat_count : 1;
    std::set<int> held_codes;
    auto track_and_run = [&](const MacroEvent& ev) {
        if (ev.kind == "key_down" || ev.kind == "mouse_down") {
            if (auto c = resolve_input_code(ev.value)) held_codes.insert(*c);
        } else if (ev.kind == "key_up" || ev.kind == "mouse_up") {
            if (auto c = resolve_input_code(ev.value)) held_codes.erase(*c);
        }
        execute_macro_event(ev, stop_flag.get());
    };

    bool aborted = false;
    while (!aborted) {
        for (const auto& ev : macro.events) {
            if (stop_flag->load() &&
                (macro.repeat == "while_pressed" || macro.repeat == "toggle")) {
                aborted = true;
                break;
            }
            track_and_run(ev);
        }
        if (aborted) break;
        --count;
        if (macro.repeat == "once" || (macro.repeat == "count" && count <= 0)) {
            break;
        }
        if ((macro.repeat == "while_pressed" || macro.repeat == "toggle") && stop_flag->load()) {
            break;
        }
    }

    for (int code : held_codes) {
        emit_event(EV_KEY, static_cast<std::uint16_t>(code), 0);
    }
}

void Remapper::cycle_dpi(int direction) {
    Profile prof;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        auto& active = config_.profiles[static_cast<std::size_t>(config_.active_profile)];
        std::vector<int> enabled;
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            if (active.dpi_stages[i].enabled) {
                enabled.push_back(static_cast<int>(i));
            }
        }
        if (enabled.empty()) return;
        auto it = std::find(enabled.begin(), enabled.end(), active.active_dpi_stage);
        std::size_t pos = (it != enabled.end())
                              ? static_cast<std::size_t>(std::distance(enabled.begin(), it))
                              : 0;
        int idx = static_cast<int>((static_cast<int>(pos) + direction + static_cast<int>(enabled.size())) %
                                   static_cast<int>(enabled.size()));
        active.active_dpi_stage = enabled[static_cast<std::size_t>(idx)];
        prof = active;
    }
    ensure_hardware().apply_dpi(prof);
    save_configuration(config_, config_path_);
}

void Remapper::next_lighting() {
    Profile prof;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        auto& active = config_.profiles[static_cast<std::size_t>(config_.active_profile)];
        const auto& modes = all_lighting_modes();
        auto it = std::find(modes.begin(), modes.end(), active.lighting.mode);
        std::size_t idx = (it != modes.end())
                              ? (static_cast<std::size_t>(std::distance(modes.begin(), it)) + 1) % modes.size()
                              : 0;
        active.lighting.mode = modes[idx];
        prof = active;
    }
    ensure_hardware().apply_lighting(prof);
    save_configuration(config_, config_path_);
}

void Remapper::next_profile() {
    Profile prof;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        config_.active_profile = (config_.active_profile + 1) % static_cast<int>(kProfileCount);
        prof = config_.profiles[static_cast<std::size_t>(config_.active_profile)];
    }
    ensure_hardware().apply_profile(prof);
    save_configuration(config_, config_path_);
}

void Remapper::binding_event(std::size_t button_index, std::int32_t value) {
    Profile snapshot;
    ButtonBinding binding;
    int double_click_ms = kDefaultDoubleClickMs;
    std::vector<Macro> macros;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        snapshot = config_.profiles[static_cast<std::size_t>(config_.active_profile)];
        if (button_index >= snapshot.buttons.size()) return;
        binding = snapshot.buttons[button_index];
        double_click_ms = snapshot.double_click_ms;
        macros = config_.macros;
    }

    if (snapshot.lighting.mode == LightingMode::Reactive &&
        (value == 0 || value == 1) &&
        (snapshot.lighting.react_button_mask & (1U << button_index)) != 0) {
        try {
            ensure_hardware().send_button_response_event(snapshot, button_index, value == 1);
        } catch (...) {
            // Never stall or drop evdev button dispatch if HID reactive write fails.
        }
    }

    if (binding.kind == ActionKind::Disabled) {
        return;
    }

    auto spawn_worker = [&](std::function<void(std::shared_ptr<std::atomic<bool>>)> fn) {
        ActiveWorker old;
        {
            std::lock_guard<std::mutex> lk(state_mutex_);
            if (auto it = workers_.find(button_index); it != workers_.end()) {
                it->second.stop_flag->store(true);
                old = std::move(it->second);
                workers_.erase(it);
            }
        }
        if (old.worker.joinable()) old.worker.join();
        auto flag = std::make_shared<std::atomic<bool>>(false);
        std::thread th([fn = std::move(fn), flag]() { fn(flag); });
        std::lock_guard<std::mutex> lk(state_mutex_);
        workers_[button_index] = ActiveWorker{flag, std::move(th)};
    };

    auto stop_worker = [&]() {
        ActiveWorker old;
        {
            std::lock_guard<std::mutex> lk(state_mutex_);
            auto it = workers_.find(button_index);
            if (it == workers_.end()) return false;
            it->second.stop_flag->store(true);
            old = std::move(it->second);
            workers_.erase(it);
        }
        if (old.worker.joinable()) old.worker.join();
        return true;
    };

    switch (binding.kind) {
        case ActionKind::Disabled:
            return;
        case ActionKind::Mouse:
            if (binding.action == "double_click") {
                if (value == 1) {
                    spawn_worker([this, double_click_ms](auto flag) {
                        emit_clicks(BTN_LEFT, 2, double_click_ms, flag);
                    });
                }
            } else if (binding.action == "rapid_fire") {
                if (value == 1) {
                    spawn_worker([this](auto flag) { run_rapid_fire(std::move(flag)); });
                } else if (value == 0) {
                    stop_worker();
                }
            } else {
                emit_event(EV_KEY, static_cast<std::uint16_t>(mouse_button_code(binding.action)), value);
            }
            return;
        case ActionKind::Keyboard:
            if (value == 1) {
                auto parsed = parse_keyboard_action(binding.action);
                if (!parsed.has_value()) {
                    throw InputServiceError("Unknown keyboard shortcut: " + binding.action);
                }
                if (parsed->is_sequence) {
                    spawn_worker([this, codes = parsed->codes](auto) { emit_sequence(codes); });
                } else {
                    emit_chord(parsed->codes);
                }
            }
            return;
        case ActionKind::Media:
            emit_event(EV_KEY, static_cast<std::uint16_t>(media_key_code(binding.action)), value);
            return;
        case ActionKind::Dpi:
            if (binding.action == "precision") {
                std::lock_guard<std::mutex> lk(state_mutex_);
                precision_ = (value != 0);
            } else if (value == 1) {
                cycle_dpi(binding.action == "cycle_down" ? -1 : 1);
            }
            return;
        case ActionKind::Lighting:
            if (value == 1) next_lighting();
            return;
        case ActionKind::Profile:
            if (value == 1) next_profile();
            return;
        case ActionKind::Macro: {
            std::size_t macro_idx = static_cast<std::size_t>(std::stoul(binding.action));
            if (value == 1) {
                if (macro_idx < macros.size() && macros[macro_idx].repeat == "toggle") {
                    bool already_running = false;
                    {
                        std::lock_guard<std::mutex> lk(state_mutex_);
                        auto it = workers_.find(button_index);
                        already_running = (it != workers_.end() && !it->second.stop_flag->load());
                    }
                    if (already_running) {
                        stop_worker();
                        return;
                    }
                }
                spawn_worker([this, macro_idx](auto flag) {
                    run_macro(macro_idx, std::move(flag));
                });
            } else if (value == 0 && macro_idx < macros.size() &&
                       macros[macro_idx].repeat == "while_pressed") {
                stop_worker();
            }
            return;
        }
    }
}

void Remapper::handle_event(std::uint16_t type, std::uint16_t code, std::int32_t value) {
    if (type == EV_SYN) return;
    if (type == EV_KEY) {
        for (std::size_t i = 0; i < kPhysicalBtnCodes.size(); ++i) {
            if (code == kPhysicalBtnCodes[i]) {
                binding_event(i, value);
                return;
            }
        }
    }
    if (type == EV_REL && (code == REL_WHEEL || code == REL_WHEEL_HI_RES)) {
        int scale = 1;
        {
            std::lock_guard<std::mutex> lk(state_mutex_);
            scale = config_.profiles[static_cast<std::size_t>(config_.active_profile)].scroll_speed;
        }
        emit_event(type, code, value * scale);
        return;
    }
    if (type == EV_REL && (code == REL_X || code == REL_Y)) {
        bool prec = false;
        std::int32_t out_val = value;
        {
            std::lock_guard<std::mutex> lk(state_mutex_);
            prec = precision_;
            if (prec) {
                double& acc = (code == REL_X) ? precision_x_ : precision_y_;
                acc += static_cast<double>(value) * 0.25;
                int whole = static_cast<int>(acc);
                acc -= static_cast<double>(whole);
                out_val = whole;
            }
        }
        if (prec) {
            if (out_val != 0) emit_event(type, code, out_val);
            return;
        }
    }
    emit_event(type, code, value);
}

int run_input_daemon(const std::optional<std::filesystem::path>& cfg_path, bool watch_hotplug) {
    g_daemon_stop.store(false);
    g_daemon_reload.store(false);
    install_daemon_signal_handlers();

    try {
        Configuration config = load_configuration(cfg_path);
        const auto& profile = config.profiles[static_cast<std::size_t>(config.active_profile)];
        if (!service_required(profile)) {
            return 0;
        }

        auto pid_file = input_service_pid_path();
        std::error_code ec;
        std::filesystem::create_directories(pid_file.parent_path(), ec);
        {
            std::ofstream pid_out(pid_file);
            pid_out << ::getpid() << '\n';
        }

        auto check_reload = [&](Remapper* active_remapper) -> bool {
            if (!g_daemon_reload.exchange(false)) return true;
            try {
                Configuration next_cfg = load_configuration(cfg_path);
                const auto& next_prof =
                    next_cfg.profiles[static_cast<std::size_t>(next_cfg.active_profile)];
                if (!service_required(next_prof)) {
                    config = std::move(next_cfg);
                    g_daemon_stop.store(true);
                    return false;
                }
                config = std::move(next_cfg);
                if (active_remapper) {
                    active_remapper->update_config(config);
                }
                sync_desktop_pointer_settings();
            } catch (const std::exception& ex) {
                std::cerr << "input service reload error: " << ex.what() << '\n';
            }
            return true;
        };

        while (!g_daemon_stop.load()) {
            if (!check_reload(nullptr)) break;
            PhysicalInputDevice source;
            try {
                source = open_physical_mouse();
            } catch (const InputServiceError& ex) {
                if (!watch_hotplug) {
                    std::cerr << "input service: " << ex.what() << '\n';
                    std::filesystem::remove(pid_file, ec);
                    return 2;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(750));
                continue;
            }

            try {
                UInputEmitter output(source.rel_bits, source.msc_bits, source.key_bits);
                if (::ioctl(source.fd, EVIOCGRAB, 1) < 0) {
                    throw InputServiceError(std::string("EVIOCGRAB failed: ") + std::strerror(errno));
                }

                Remapper remapper(output, config, cfg_path);
                while (!g_daemon_stop.load()) {
                    if (!check_reload(&remapper)) break;
                    struct pollfd pfd{};
                    pfd.fd = source.fd;
                    pfd.events = POLLIN;
                    int r = ::poll(&pfd, 1, 250);
                    if (r < 0) {
                        if (errno == EINTR) continue;
                        break;
                    }
                    if (!check_reload(&remapper)) break;
                    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
                        break;
                    }
                    if (r == 0) continue;

                    struct input_event ev{};
                    ssize_t n = 0;
                    while ((n = ::read(source.fd, &ev, sizeof(ev))) == static_cast<ssize_t>(sizeof(ev))) {
                        try {
                            remapper.handle_event(ev.type, ev.code, ev.value);
                        } catch (const std::exception& ex) {
                            std::cerr << "input service event error: " << ex.what() << '\n';
                        }
                    }
                    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                        break;
                    }
                }
                remapper.stop_all_workers();
                ::ioctl(source.fd, EVIOCGRAB, 0);
                ::close(source.fd);
            } catch (const std::exception& ex) {
                ::ioctl(source.fd, EVIOCGRAB, 0);
                ::close(source.fd);
                if (!watch_hotplug) {
                    std::cerr << "input service: " << ex.what() << '\n';
                    std::filesystem::remove(pid_file, ec);
                    return 2;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
        }

        std::ifstream pid_check(pid_file);
        pid_t stored = 0;
        if (pid_check >> stored && stored == ::getpid()) {
            std::filesystem::remove(pid_file, ec);
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "input service: " << ex.what() << '\n';
        return 2;
    }
}

}  // namespace phantom_air
