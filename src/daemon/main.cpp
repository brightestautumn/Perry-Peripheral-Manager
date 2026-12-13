#include "phantom_air/constants.hpp"
#include "phantom_air/input_service.hpp"

#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    std::optional<std::filesystem::path> cfg_path;
    bool watch_hotplug = true;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--config" && i + 1 < argc) {
            cfg_path = std::filesystem::path(argv[++i]);
        } else if (arg == "--no-watch") {
            watch_hotplug = false;
        } else if (arg == "--version") {
            std::cout << phantom_air::kAppVersion << '\n';
            return 0;
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: phantom-air-inputd [--config PATH] [--no-watch] [--version]\n";
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << '\n';
            return 2;
        }
    }
    return phantom_air::run_input_daemon(cfg_path, watch_hotplug);
}
