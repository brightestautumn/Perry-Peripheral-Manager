#include "phantom_air/constants.hpp"
#include "phantom_air/device.hpp"
#include "phantom_air/device_driver.hpp"
#include "phantom_air/input_service.hpp"
#include "phantom_air/models.hpp"
#include "phantom_air/protocol.hpp"
#include "phantom_air/storage.hpp"
#include "phantom_air/vendor_capture.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <sys/utsname.h>
#include <unistd.h>
#include <vector>

namespace {

using namespace phantom_air;

void print_help() {
    std::cout <<
        "Usage: phantom-air-cli [--version] [--config PATH] <command> [options]\n\n"
        "Commands:\n"
        "  list                      List matching EvoFox Phantom Air HID interfaces\n"
        "  doctor                    Check runtime, device discovery, and permissions\n"
        "  show                      Print the current saved JSON configuration\n"
        "  status                    Compare saved profile with live controller state (read-only)\n"
        "  probe-buttons             Report raw physical button events (read-only)\n"
        "                            [--seconds 12]\n"
        "  packets                   Preview feature reports without touching hardware\n"
        "                            [--profile 1..4]\n"
        "  apply                     Apply only changed domains to the controller\n"
        "                            [--profile 1..4] [--simulate] [--dry-run]\n"
        "  pull-from-device          Copy readable hardware values into the active profile\n"
        "                            [--profile 1..4] [--yes]\n"
        "  repair-buttons            Force-rewrite button table + guided power cycle\n"
        "                            [--profile 1..4] [--yes]\n"
        "  baseline-reset            Replay official 89-tx baseline capture + power cycle\n"
        "                            [--yes]\n"
        "  set-lighting <mode>       Change and apply a lighting preset\n"
        "                            [--color #RRGGBB] [--user-colors C1..C7]\n"
        "                            [--color-mask 1..127] [--react-mask 1..63]\n"
        "                            [--brightness 0..7] [--speed 0..5]\n"
        "                            [--direction 0..3] [--symmetry 0|1] [--profile 1..4] [--simulate]\n"
        "  apply-preset <preset>     Load a built-in preset into a profile slot and apply\n"
        "                            [--profile 1..4] [--simulate] [--no-apply]\n";
}

bool confirm_prompt(const std::string& prompt) {
    std::cout << prompt << " [y/N] " << std::flush;
    std::string ans;
    if (!std::getline(std::cin, ans)) return false;
    std::transform(ans.begin(), ans.end(), ans.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ans == "y" || ans == "yes";
}

std::unique_ptr<DeviceBackend> require_physical_backend() {
    auto backend = connect(false);
    if (backend->info().simulated) {
        throw DeviceError("No physical Phantom Air configuration interface was found");
    }
    return backend;
}

int parse_profile_index(const std::string& s) {
    int idx = std::stoi(s);
    if (idx < 1 || idx > static_cast<int>(kProfileCount)) {
        throw std::invalid_argument("Profile must be between 1 and 4");
    }
    return idx - 1;
}

std::string join_strings(const std::vector<std::string>& items, const char* sep) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += sep;
        out += items[i];
    }
    return out;
}

int cmd_list() {
    auto entries = DeviceRegistry::builtin().discover_all();
    if (entries.empty()) {
        std::cout << "No supported peripheral configuration interfaces found.\n";
        return 1;
    }
    for (const auto& entry : entries) {
        const auto& d = entry.info;
        char id_buf[16];
        std::snprintf(id_buf, sizeof(id_buf), "%04x:%04x", d.vendor_id, d.product_id);
        std::cout << d.path << '\t' << id_buf << '\t'
                  << '[' << to_string(entry.category) << ':' << entry.driver_id << "]\t"
                  << "interface " << (d.interface ? std::to_string(*d.interface) : "?")
                  << '\t' << d.name << '\n';
    }
    return 0;
}

int cmd_doctor() {
    std::cout << "Phantom Air Control " << kAppVersion << " (native C++)\n";
    struct utsname uts{};
    if (::uname(&uts) == 0) {
        std::cout << "Linux: " << uts.release << " (" << uts.machine << ")\n";
    }
    std::cout << "Input daemon: " << find_input_daemon_binary().string()
              << (is_input_service_running() ? " (running)" : " (stopped)") << '\n';
    std::cout << "uinput node: "
              << (::access("/dev/uinput", R_OK | W_OK) == 0 ? "read/write access" : "restricted or missing")
              << '\n';

    auto devices = discover_devices();
    if (devices.empty()) {
        std::cout << "Device: not found\n";
        return 1;
    }
    bool all_ok = true;
    for (const auto& d : devices) {
        bool rw = (::access(d.path.c_str(), R_OK | W_OK) == 0);
        if (!rw) all_ok = false;
        std::cout << "Device: " << d.name << " at " << d.path
                  << " (interface " << (d.interface ? std::to_string(*d.interface) : "?") << ")\n";
        std::cout << "Device node: " << (rw ? "read/write access" : "permission denied or hidden") << '\n';
    }
    bool udev_installed =
        std::filesystem::exists("/usr/lib/udev/rules.d/60-phantom-air.rules") ||
        std::filesystem::exists("/etc/udev/rules.d/60-phantom-air.rules");
    std::cout << "udev rule: " << (udev_installed ? "installed" : "not installed") << '\n';
    if (!all_ok) {
        std::cout << "Fix: run ./scripts/install.sh, then reconnect the mouse.\n";
        return 2;
    }
    return 0;
}

int cmd_status(const std::optional<std::filesystem::path>& cfg_path) {
    auto backend = require_physical_backend();
    auto config = load_configuration(cfg_path);
    const auto& profile = config.profiles[static_cast<std::size_t>(config.active_profile)];
    auto blocks = backend->read_blocks(profile_block_addresses(profile));
    auto state = decode_owned_state(blocks);

    std::cout << "Live controller state versus profile '" << profile.name << "':\n";
    std::vector<std::string> btn_parts;
    for (std::size_t i = 0; i < kButtonCount; ++i) {
        if (state.button_bindings[i].has_value()) {
            btn_parts.push_back(state.button_bindings[i]->label);
        } else if (state.button_codes[i].has_value()) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "unknown code 0x%02x", *state.button_codes[i]);
            btn_parts.emplace_back(buf);
        } else {
            btn_parts.emplace_back("unreadable");
        }
    }
    std::cout << "  buttons:          " << join_strings(btn_parts, ", ") << '\n';

    std::vector<std::string> stage_parts;
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        if (!state.dpi_values[i].has_value()) {
            stage_parts.push_back("stage " + std::to_string(i + 1) + ": unknown");
        } else if (state.dpi_ambiguous[i]) {
            auto other = alternative_scale_value(*state.dpi_codes[i], *state.dpi_values[i]);
            stage_parts.push_back("stage " + std::to_string(i + 1) + ": " +
                                  std::to_string(profile.dpi_stages[i].value) +
                                  " (nibble also reads as " + std::to_string(*state.dpi_values[i]) +
                                  "/" + (other ? std::to_string(*other) : "?") + ")");
        } else {
            stage_parts.push_back("stage " + std::to_string(i + 1) + ": " +
                                  std::to_string(*state.dpi_values[i]));
        }
    }
    std::cout << "  DPI values:       " << join_strings(stage_parts, ", ") << '\n';

    std::string mask_bits = "unreadable";
    if (state.enabled_mask.has_value()) {
        mask_bits.clear();
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            mask_bits.push_back((*state.enabled_mask & (1U << i)) ? '1' : '0');
        }
    }
    std::cout << "  active stage:     "
              << (state.active_stage ? std::to_string(*state.active_stage + 1) : "unknown")
              << "   enabled mask: " << mask_bits << '\n';
    std::cout << "  double-click:     "
              << (state.double_click_ms ? std::to_string(*state.double_click_ms) + " ms" : "unknown")
              << "   polling: "
              << (state.polling_rate ? std::to_string(*state.polling_rate) + " Hz" : "unknown")
              << '\n';

    std::vector<std::string> color_parts;
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        color_parts.push_back(state.stage_colors[i].value_or("unknown"));
    }
    std::cout << "  stage colors:     " << join_strings(color_parts, ", ") << '\n';

    if (state.lighting_mode.has_value()) {
        std::cout << "  lighting:         " << lighting_label(*state.lighting_mode)
                  << "   brightness: "
                  << (state.lighting_brightness ? std::to_string(*state.lighting_brightness) : "?")
                  << "   speed: "
                  << (state.lighting_speed ? std::to_string(*state.lighting_speed) : "?")
                  << "   dir: "
                  << (state.lighting_direction ? std::to_string(*state.lighting_direction) : "?")
                  << "   sym: "
                  << (state.lighting_symmetry ? (*state.lighting_symmetry ? "on" : "off") : "?")
                  << '\n';
    }
    if (state.lighting_user_colors[0].has_value()) {
        std::vector<std::string> user_parts;
        for (std::size_t i = 0; i < kUserColorCount; ++i) {
            bool en = !state.lighting_user_color_mask.has_value() ||
                      ((*state.lighting_user_color_mask & (1U << i)) != 0);
            user_parts.push_back((en ? "" : "(") + state.lighting_user_colors[i].value_or("?") +
                                 (en ? "" : ")"));
        }
        std::cout << "  user palette:     " << join_strings(user_parts, ", ") << '\n';
    }

    auto div = describe_divergence(state, profile);
    if (!div.empty()) {
        std::cout << "Differs from saved profile:\n";
        for (const auto& line : div) {
            std::cout << "  - " << line << '\n';
        }
    } else {
        std::cout << "Saved profile matches the live controller for all readable fields.\n";
    }
    std::cout << "Rapid-fire repeat interval is a live report and cannot be read back.\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        std::optional<std::filesystem::path> cfg_path;
        std::vector<std::string> positional;
        for (int i = 1; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--version") {
                std::cout << kAppVersion << '\n';
                return 0;
            }
            if (arg == "--help" || arg == "-h") {
                print_help();
                return 0;
            }
            if (arg == "--config" && i + 1 < argc) {
                cfg_path = std::filesystem::path(argv[++i]);
                continue;
            }
            positional.emplace_back(arg);
        }

        if (positional.empty()) {
            print_help();
            return 2;
        }

        const std::string& cmd = positional[0];
        if (cmd == "list") return cmd_list();
        if (cmd == "doctor") return cmd_doctor();
        if (cmd == "status") return cmd_status(cfg_path);

        if (cmd == "probe-buttons") {
            double seconds = 12.0;
            for (std::size_t i = 1; i < positional.size(); ++i) {
                if (positional[i] == "--seconds" && i + 1 < positional.size()) {
                    seconds = std::stod(positional[++i]);
                }
            }
            std::cout << "Listening for " << static_cast<int>(seconds)
                      << " s. Click LEFT once, then RIGHT once.\n";
            auto res = probe_physical_buttons(seconds, [](const std::string& name) {
                std::cout << "  press: " << name << '\n';
            });
            std::cout << "Result: "
                      << (res.right_as_right
                              ? "physical right reaches Linux as BTN_RIGHT ✓"
                              : "BTN_RIGHT was never seen; presses observed: " +
                                    (res.presses.empty() ? std::string("none")
                                                         : join_strings(res.presses, ", ")))
                      << '\n';
            return res.right_as_right ? 0 : 3;
        }

        if (cmd == "baseline-reset") {
            bool yes = false;
            for (std::size_t i = 1; i < positional.size(); ++i) {
                if (positional[i] == "--yes") yes = true;
            }
            auto backend = require_physical_backend();
            auto* hid = dynamic_cast<HidrawDevice*>(backend.get());
            auto capture = load_baseline_capture();
            std::cout << "This replays " << capture.transactions.size()
                      << " official vendor baseline transactions to restore controller memory, "
                      << "then requires a ~10-second physical USB power cycle.\n";
            if (!yes && !confirm_prompt("Proceed?")) {
                std::cout << "Cancelled; nothing was written.\n";
                return 1;
            }
            std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>> txs;
            txs.reserve(capture.transactions.size());
            for (const auto& tx : capture.transactions) {
                txs.emplace_back(tx.address, tx.data);
            }
            std::vector<Packet> direct_tail;
            for (const auto& d : capture.direct_reports) {
                if (d.size() == kFeatureReportLength && d[0] == kFeatureReportId && d[1] == 0x18 && d[2] == 0x10) {
                    Packet p{};
                    std::copy(d.begin(), d.end(), p.begin());
                    direct_tail.push_back(p);
                }
            }
            std::size_t count = hid->replay_transactions(txs, direct_tail);
            std::cout << "Replayed " << count << " baseline transactions to " << backend->info().path << ".\n"
                      << "Now unplug the mouse, wait ~10 seconds, and reconnect it.\n";
            return 0;
        }

        auto config = load_configuration(cfg_path);
        int profile_idx = config.active_profile;
        bool simulate = false;
        bool dry_run = false;
        bool yes = false;
        bool no_apply = false;

        if (cmd == "show") {
            std::cout << to_json(config).dump(2) << '\n';
            return 0;
        }

        auto parse_common_flags = [&](std::size_t start) {
            for (std::size_t i = start; i < positional.size(); ++i) {
                const auto& a = positional[i];
                if (a == "--profile" && i + 1 < positional.size()) {
                    profile_idx = parse_profile_index(positional[++i]);
                } else if (a == "--simulate") {
                    simulate = true;
                } else if (a == "--dry-run") {
                    dry_run = true;
                } else if (a == "--yes") {
                    yes = true;
                } else if (a == "--no-apply") {
                    no_apply = true;
                }
            }
        };

        if (cmd == "packets") {
            profile_idx = 0;
            parse_common_flags(1);
            const auto& prof = config.profiles[static_cast<std::size_t>(profile_idx)];
            std::vector<Packet> packets;
            for (const auto& [addr, data] : encode_profile_memory(prof)) {
                auto tx = encode_memory_write_transaction(addr, data);
                packets.insert(packets.end(), tx.begin(), tx.end());
            }
            if (prof.lighting.mode == LightingMode::SingleStatic) {
                for (std::size_t i = 0; i < kDpiStageCount; ++i) {
                    packets.push_back(encode_color(static_cast<int>(i), prof.lighting.color));
                }
            }
            for (const auto& p : packets) {
                std::cout << format_packet(p) << '\n';
            }
            return 0;
        }

        if (cmd == "pull-from-device") {
            profile_idx = 0;
            parse_common_flags(1);
            auto& prof = config.profiles[static_cast<std::size_t>(profile_idx)];
            auto backend = require_physical_backend();
            auto blocks = backend->read_blocks(profile_block_addresses(prof));
            auto state = decode_owned_state(blocks);
            auto div = describe_divergence(state, prof);
            if (div.empty()) {
                std::cout << "The active profile already matches the controller.\n";
                return 0;
            }
            std::cout << "Pulling these hardware values into the active profile:\n";
            for (const auto& line : div) std::cout << "  - " << line << '\n';
            if (!yes && !confirm_prompt("Proceed?")) {
                std::cout << "Cancelled; nothing was changed.\n";
                return 1;
            }
            auto pulled = apply_state_to_profile(state, prof);
            for (const auto& w : pulled.warnings) {
                std::cout << "warning: " << w << '\n';
            }
            save_configuration(config, cfg_path);
            std::cout << "Updated profile '" << prof.name << "' with " << pulled.changes.size()
                      << " field change(s); saved to JSON.\n";
            return 0;
        }

        if (cmd == "repair-buttons") {
            profile_idx = 0;
            parse_common_flags(1);
            const auto& prof = config.profiles[static_cast<std::size_t>(profile_idx)];
            auto backend = require_physical_backend();
            std::cout << "This force-rewrites the button identity table (domain: buttons) "
                         "even if the bytes already match, then requires a physical power cycle.\n";
            if (!yes && !confirm_prompt("Proceed?")) {
                std::cout << "Cancelled; nothing was written.\n";
                return 1;
            }
            auto res = backend->apply_profile(prof, {std::string(kDomainButtons)});
            std::cout << "Written and read back on " << backend->info().path << ": domains "
                      << join_strings(res.written_domains, ", ") << ".\n"
                      << "Now unplug the mouse, wait about ten seconds, and reconnect it so the "
                         "firmware reloads the persistent table. Then test right click and run "
                         "'phantom-air-cli probe-buttons' to verify BTN_RIGHT arrives.\n";
            return 0;
        }

        if (cmd == "apply-preset") {
            if (positional.size() < 2) {
                throw std::invalid_argument("apply-preset requires a preset name");
            }
            profile_idx = 0;
            parse_common_flags(2);
            PresetKind kind = preset_from_string(positional[1]);
            config.profiles[static_cast<std::size_t>(profile_idx)] = make_preset_profile(kind);
            config.active_profile = profile_idx;
            save_configuration(config, cfg_path);
            std::cout << "Loaded preset '" << positional[1] << "' into profile slot "
                      << (profile_idx + 1) << ".\n";
            if (no_apply) return 0;
        } else if (cmd == "set-lighting") {
            if (positional.size() < 2) {
                throw std::invalid_argument("set-lighting requires a mode");
            }
            profile_idx = 0;
            std::string color = "#ff0000";
            int brightness = 6;
            int speed = 3;
            int direction = 0;
            bool symmetry = false;
            auto& prof = config.profiles[static_cast<std::size_t>(profile_idx)];
            color = prof.lighting.color;
            brightness = prof.lighting.brightness;
            speed = prof.lighting.speed;
            direction = prof.lighting.direction;
            symmetry = prof.lighting.symmetry;
            std::optional<std::string> user_colors_arg;
            std::optional<int> color_mask_arg;
            std::optional<int> react_mask_arg;
            for (std::size_t i = 2; i < positional.size(); ++i) {
                const auto& a = positional[i];
                if (a == "--color" && i + 1 < positional.size()) color = positional[++i];
                else if (a == "--user-colors" && i + 1 < positional.size()) user_colors_arg = positional[++i];
                else if (a == "--color-mask" && i + 1 < positional.size()) color_mask_arg = std::stoi(positional[++i]);
                else if (a == "--react-mask" && i + 1 < positional.size()) react_mask_arg = std::stoi(positional[++i]);
                else if (a == "--brightness" && i + 1 < positional.size()) brightness = std::stoi(positional[++i]);
                else if (a == "--speed" && i + 1 < positional.size()) speed = std::stoi(positional[++i]);
                else if (a == "--direction" && i + 1 < positional.size()) direction = std::stoi(positional[++i]);
                else if (a == "--symmetry" && i + 1 < positional.size()) symmetry = (std::stoi(positional[++i]) != 0);
                else if (a == "--profile" && i + 1 < positional.size()) profile_idx = parse_profile_index(positional[++i]);
                else if (a == "--simulate") simulate = true;
            }
            prof.lighting.mode = lighting_mode_from_string(positional[1]);
            auto norm = normalize_hex_color(color);
            if (!norm) throw ValidationError("Invalid color: " + color);
            prof.lighting.color = *norm;
            if (user_colors_arg) {
                std::size_t slot = 0;
                std::size_t start = 0;
                while (start <= user_colors_arg->size() && slot < kUserColorCount) {
                    auto comma = user_colors_arg->find(',', start);
                    std::string token = (comma == std::string::npos)
                                            ? user_colors_arg->substr(start)
                                            : user_colors_arg->substr(start, comma - start);
                    auto n = normalize_hex_color(token);
                    if (!n) throw ValidationError("Invalid palette color: " + token);
                    prof.lighting.user_colors[slot++] = *n;
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
            if (color_mask_arg) {
                if (*color_mask_arg < 1 || *color_mask_arg > 127) {
                    throw ValidationError("Color mask must be from 1 to 127");
                }
                prof.lighting.user_color_mask = static_cast<std::uint8_t>(*color_mask_arg);
            }
            if (react_mask_arg) {
                if (*react_mask_arg < 1 || *react_mask_arg > 63) {
                    throw ValidationError("Button response mask must be from 1 to 63");
                }
                prof.lighting.react_button_mask = static_cast<std::uint8_t>(*react_mask_arg);
            }
            prof.lighting.brightness = brightness;
            prof.lighting.speed = speed;
            prof.lighting.direction = direction;
            prof.lighting.symmetry = symmetry;
            prof.validate();
            save_configuration(config, cfg_path);
        } else if (cmd == "apply" || cmd == "apply-lighting") {
            profile_idx = 0;
            parse_common_flags(1);
        } else {
            std::cerr << "Unknown command: " << cmd << '\n';
            print_help();
            return 2;
        }

        const auto& prof = config.profiles[static_cast<std::size_t>(profile_idx)];
        auto backend = connect(simulate);
        if (dry_run) {
            auto blocks = backend->read_blocks(profile_block_addresses(prof));
            auto plan = plan_memory_writes(prof, blocks);
            if (!plan.writes.empty()) {
                std::vector<std::string> addrs;
                for (const auto& [addr, _] : plan.writes) {
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), "0x%04x", addr);
                    addrs.emplace_back(buf);
                }
                std::cout << "Would write blocks: " << join_strings(addrs, ", ") << '\n';
                std::cout << "Affected domains: " << join_strings(plan.changed_domains, ", ") << '\n';
            } else {
                std::cout << "No memory changes needed; only lighting and timing reports would be sent.\n";
            }
            std::vector<std::string> unchanged;
            for (const auto& d : plan.considered_domains) {
                if (std::find(plan.changed_domains.begin(), plan.changed_domains.end(), d) ==
                    plan.changed_domains.end()) {
                    unchanged.push_back(d);
                }
            }
            std::cout << "Unchanged domains: " << join_strings(unchanged, ", ") << '\n';
            return 0;
        }

        auto res = backend->apply_profile(prof);
        std::string service_note;
        if (!backend->info().simulated) {
            if (restart_input_service(prof, cfg_path)) {
                service_note = " + Linux input service restarted";
            }
        }
        std::string dest = backend->info().simulated ? "simulator" : backend->info().path;
        if (!res.written_domains.empty()) {
            std::cout << "Written and read back to " << dest << ": domains "
                      << join_strings(res.written_domains, ", ") << "." << service_note << '\n';
        } else {
            std::cout << "No memory changes were needed; live reports refreshed on "
                      << dest << "." << service_note << '\n';
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "error: " << ex.what() << '\n';
        return 2;
    }
}
