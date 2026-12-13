#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <thread>
#include <vector>

#include "phantom_air/input_codes.hpp"
#include "perry_sdk/input_rules.hpp"
#include "perry_sdk/log.hpp"

namespace fs = std::filesystem;

namespace {

std::atomic<bool> g_stop{false};
std::atomic<bool> g_reload{false};

void handle_stop(int) { g_stop.store(true); }
void handle_reload(int) { g_reload.store(true); }

int create_virtual_uinput_device() {
    int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;

    ::ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ::ioctl(fd, UI_SET_EVBIT, EV_REL);
    ::ioctl(fd, UI_SET_EVBIT, EV_SYN);

    for (int btn : {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA}) {
        ::ioctl(fd, UI_SET_KEYBIT, btn);
    }
    for (int k = 1; k <= 248; ++k) {
        ::ioctl(fd, UI_SET_KEYBIT, k);
    }
    ::ioctl(fd, UI_SET_RELBIT, REL_X);
    ::ioctl(fd, UI_SET_RELBIT, REL_Y);
    ::ioctl(fd, UI_SET_RELBIT, REL_WHEEL);

    struct uinput_setup usetup{};
    usetup.id.bustype = BUS_VIRTUAL;
    usetup.id.vendor = 0x1D6B;
    usetup.id.product = 0x0104;
    std::snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "Perry Virtual Input Injector");
    if (::ioctl(fd, UI_DEV_SETUP, &usetup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

void emit_event(int fd, std::uint16_t type, std::uint16_t code, std::int32_t value) {
    struct input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    (void)::write(fd, &ev, sizeof(ev));
}

void sync_event(int fd) { emit_event(fd, EV_SYN, SYN_REPORT, 0); }

void execute_macro(int ufd, const perry::sdk::MacroDef& macro) {
    int repeats = (macro.repeat == "count") ? macro.repeat_count : 1;
    for (int r = 0; r < repeats && !g_stop.load(); ++r) {
        for (const auto& step : macro.events) {
            if (g_stop.load()) break;
            if (step.kind == "delay") {
                std::this_thread::sleep_for(std::chrono::milliseconds(step.delay_ms));
                continue;
            }
            if (step.kind == "wheel") {
                int delta = std::atoi(step.value.c_str());
                emit_event(ufd, EV_REL, REL_WHEEL, delta);
                sync_event(ufd);
            } else if (auto code = phantom_air::resolve_input_code(step.value)) {
                int val = (step.kind == "key_down" || step.kind == "mouse_down") ? 1 : 0;
                emit_event(ufd, EV_KEY, static_cast<std::uint16_t>(*code), val);
                sync_event(ufd);
            }
            if (step.delay_ms > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(step.delay_ms));
            }
        }
    }
}

void execute_rule_action(int ufd,
                         const perry::sdk::HostInputRule& rule,
                         const std::vector<perry::sdk::MacroDef>& macros,
                         int press_value) {
    if (rule.target_kind == "disabled") return;
    if (rule.target_kind == "macro") {
        if (press_value != 1) return;
        std::size_t idx = static_cast<std::size_t>(std::stoul(rule.target_action));
        if (idx < macros.size()) execute_macro(ufd, macros[idx]);
        return;
    }
    if (rule.target_kind == "keyboard" || rule.target_kind == "media") {
        if (auto parsed = phantom_air::parse_keyboard_action(rule.target_action)) {
            if (parsed->is_sequence) {
                if (press_value == 1) {
                    for (int code : parsed->codes) {
                        emit_event(ufd, EV_KEY, static_cast<std::uint16_t>(code), 1);
                        sync_event(ufd);
                        std::this_thread::sleep_for(std::chrono::milliseconds(8));
                        emit_event(ufd, EV_KEY, static_cast<std::uint16_t>(code), 0);
                        sync_event(ufd);
                    }
                }
            } else {
                for (int code : parsed->codes) {
                    emit_event(ufd, EV_KEY, static_cast<std::uint16_t>(code), press_value);
                }
                sync_event(ufd);
            }
        }
        return;
    }
    if (rule.target_kind == "mouse") {
        if (auto code = phantom_air::resolve_input_code(rule.target_action)) {
            emit_event(ufd, EV_KEY, static_cast<std::uint16_t>(*code), press_value);
            sync_event(ufd);
        }
    }
}

struct OpenedEvdev {
    int fd = -1;
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
};

// Open matching non-keyboard evdev interfaces strictly for Perry rules (never intercepts keyboards for keyd)
std::vector<OpenedEvdev> open_non_keyboard_evdevs(const std::vector<perry::sdk::HostInputRule>& rules) {
    std::vector<OpenedEvdev> out;
    std::error_code ec;
    const fs::path input_dir("/dev/input");
    if (!fs::exists(input_dir, ec)) return out;

    for (const auto& entry : fs::directory_iterator(input_dir, ec)) {
        std::string name = entry.path().filename().string();
        if (name.rfind("event", 0) != 0) continue;
        int fd = ::open(entry.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;

        struct input_id id{};
        if (::ioctl(fd, EVIOCGID, &id) < 0) {
            ::close(fd);
            continue;
        }
        bool wanted = false;
        for (const auto& r : rules) {
            if (r.vid == id.vendor && r.pid == id.product &&
                !perry::sdk::is_keyboard_remap_rule(r)) {
                wanted = true;
                break;
            }
        }
        if (!wanted) {
            ::close(fd);
            continue;
        }
        if (::ioctl(fd, EVIOCGRAB, 1) < 0) {
            ::close(fd);
            continue;
        }
        out.push_back({fd, id.vendor, id.product});
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    std::string rules_path;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--rules") rules_path = argv[++i];
    }

    struct sigaction sa{};
    sa.sa_handler = handle_stop;
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);
    struct sigaction sah{};
    sah.sa_handler = handle_reload;
    ::sigaction(SIGHUP, &sah, nullptr);

    int ufd = create_virtual_uinput_device();
    if (ufd < 0) {
        std::cerr << "perry-inputd: unable to open /dev/uinput (check udev / permissions)\n";
        return 1;
    }

    auto ruleset = perry::sdk::load_host_rules(rules_path);
    ruleset.rules = perry::sdk::sanitize_host_rules(ruleset.rules);
    auto devs = open_non_keyboard_evdevs(ruleset.rules);
    std::cout << "perry-inputd running (" << ruleset.rules.size() << " non-keyboard rule(s), "
              << devs.size() << " grabbed device(s))\n";

    while (!g_stop.load()) {
        if (g_reload.exchange(false)) {
            for (auto& d : devs) {
                ::ioctl(d.fd, EVIOCGRAB, 0);
                ::close(d.fd);
            }
            ruleset = perry::sdk::load_host_rules(rules_path);
            ruleset.rules = perry::sdk::sanitize_host_rules(ruleset.rules);
            devs = open_non_keyboard_evdevs(ruleset.rules);
        }

        if (devs.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            g_reload.store(true);
            continue;
        }

        std::vector<struct pollfd> pfds;
        pfds.reserve(devs.size());
        for (const auto& d : devs) pfds.push_back({d.fd, POLLIN, 0});

        int rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 300);
        if (rc <= 0) continue;

        for (std::size_t i = 0; i < devs.size(); ++i) {
            if ((pfds[i].revents & POLLIN) == 0) continue;
            struct input_event ev{};
            while (::read(devs[i].fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_KEY) {
                    bool handled = false;
                    for (const auto& r : ruleset.rules) {
                        if (r.vid == devs[i].vid && r.pid == devs[i].pid &&
                            r.source_code == ev.code) {
                            execute_rule_action(ufd, r, ruleset.macros, ev.value);
                            handled = true;
                            break;
                        }
                    }
                    if (!handled) {
                        emit_event(ufd, ev.type, ev.code, ev.value);
                        sync_event(ufd);
                    }
                } else {
                    emit_event(ufd, ev.type, ev.code, ev.value);
                    if (ev.type == EV_SYN) sync_event(ufd);
                }
            }
        }
    }

    for (auto& d : devs) {
        ::ioctl(d.fd, EVIOCGRAB, 0);
        ::close(d.fd);
    }
    ::ioctl(ufd, UI_DEV_DESTROY);
    ::close(ufd);
    return 0;
}
