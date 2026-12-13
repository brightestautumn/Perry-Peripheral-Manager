#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "perry_sdk/module_loader.hpp"
#include "perry_sdk/storage.hpp"
#include "perry_sdk/types.hpp"

namespace fs = std::filesystem;

namespace {

void print_usage() {
    std::cout << "Usage: perry-modctl <command> [args]\n\n"
              << "Commands:\n"
              << "  list                     List installed modules (0 installed by default)\n"
              << "  validate <dir>           Validate a module directory & manifest.json\n"
              << "  install <dir>            Install local module offline into user modules dir\n"
              << "  remove <id-or-slug>      Uninstall an installed module\n"
              << "  sync-udev                Write scoped udev rules for installed modules\n"
              << "  backup <out.json>        Export offline settings/profile/macro backup\n"
              << "  restore <in.json>        Restore offline settings backup\n"
              << "  init <dir> [opts]        Scaffold a new Perry-Modules/<device-name> skeleton\n"
              << "  simulate <dir>           Launch Perry GUI against local module in simulator mode\n";
}

int cmd_init(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: perry-modctl init <dir> [--category mouse|keyboard|gamepad|headset] "
                     "[--vid 0x1234] [--pid 0x5678]\n";
        return 1;
    }
    fs::path dir(argv[2]);
    std::string category = "gamepad";
    std::string vid = "0x054c";
    std::string pid = "0x0ce6";
    for (int i = 3; i + 1 < argc; i += 2) {
        std::string_view fl(argv[i]);
        if (fl == "--category") category = argv[i + 1];
        else if (fl == "--vid") vid = argv[i + 1];
        else if (fl == "--pid") pid = argv[i + 1];
    }

    std::string slug = dir.filename().string();
    fs::create_directories(dir / "src");
    fs::create_directories(dir / "assets");
    fs::create_directories(dir / "tests");

    const bool is_kb = (category == "keyboard");
    nlohmann::json manifest{
        {"schema_version", 1},
        {"id", "org.perry." + slug},
        {"slug", slug},
        {"name", slug},
        {"manufacturer", "Third-Party"},
        {"description", "Starter Perry peripheral module"},
        {"category", category},
        {"version", "0.1.0"},
        {"sdk_abi", std::string(perry::sdk::kSdkAbiString)},
        {"entry_library", "libmod_" + slug + ".so"},
        {"illustration", ""},
        {"requires_internet", false},
        {"matches", nlohmann::json::array({{{"bus", "hid"}, {"vid", vid}, {"pid", pid}}})},
        {"capabilities",
         {{"controls", true},
          {"lighting", true},
          {"performance", true},
          {"macros", !is_kb},
          {"onboard_profiles", false},
          {"battery", false},
          {"firmware_update", false},
          {"telemetry", false}}},
        {"permissions", {"hid"}},
    };
    {
        std::ofstream mf(dir / "manifest.json");
        mf << manifest.dump(2) << '\n';
    }
    {
        std::ofstream cm(dir / "CMakeLists.txt");
        cm << "cmake_minimum_required(VERSION 3.20)\n"
           << "project(perry_mod_" << slug << " LANGUAGES CXX)\n"
           << "set(CMAKE_CXX_STANDARD 20)\n"
           << "find_package(Perry REQUIRED)\n"
           << "add_library(mod_" << slug << " SHARED src/module.cpp)\n"
           << "set_target_properties(mod_" << slug << " PROPERTIES PREFIX \"lib\")\n"
           << "target_link_libraries(mod_" << slug << " PRIVATE Perry::SDK)\n";
    }
    {
        std::ofstream cpp(dir / "src" / "module.cpp");
        cpp << "#include <perry_sdk/facets.hpp>\n\n"
            << "// Implement IDeviceInstance + desired facets and export via PERRY_DECLARE_MODULE.\n";
    }
    std::cout << "Scaffolded starter Perry module at " << dir << '\n';
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    std::string_view cmd(argv[1]);
    perry::sdk::ModuleRegistry reg;
    reg.rescan();
    perry::sdk::PerryStorage storage;

    try {
        if (cmd == "list") {
            if (reg.modules().empty()) {
                std::cout << "No Perry modules installed (0 modules installed by default).\n";
                return 0;
            }
            for (const auto& rec : reg.modules()) {
                std::cout << rec.manifest.name << " (" << rec.manifest.id << ") v"
                          << rec.manifest.version << " ["
                          << perry::sdk::device_category_label(rec.manifest.category) << "] "
                          << (rec.manifest.requires_internet ? "[Online] " : "[Offline] ")
                          << (rec.abi_error.empty() ? "ABI OK" : rec.abi_error) << '\n';
            }
            return 0;
        }
        if (cmd == "validate" && argc >= 3) {
            fs::path p(argv[2]);
            auto m = perry::sdk::load_module_manifest_file((p / "manifest.json").string());
            if (!m.is_abi_compatible()) {
                std::cerr << "Incompatible SDK ABI: " << m.sdk_abi << '\n';
                return 2;
            }
            std::cout << "Valid Perry module: " << m.name << " (" << m.id << ") ["
                      << perry::sdk::to_string(m.category) << "]\n";
            return 0;
        }
        if (cmd == "install" && argc >= 3) {
            auto m = reg.install_from_local_dir(argv[2], true);
            std::cout << "Installed " << m.name << " -> " << m.install_dir << '\n';
            return 0;
        }
        if (cmd == "remove" && argc >= 3) {
            if (!reg.uninstall_module(argv[2])) {
                std::cerr << "Module not found: " << argv[2] << '\n';
                return 1;
            }
            std::cout << "Removed module " << argv[2] << '\n';
            return 0;
        }
        if (cmd == "sync-udev") {
            std::string rules = reg.generate_udev_rules();
            fs::path dst =
                fs::path(perry::sdk::PerryStorage::default_data_dir()) / "60-perry-modules.rules";
            fs::create_directories(dst.parent_path());
            std::ofstream out(dst, std::ios::trunc);
            out << rules;
            std::cout << "Wrote " << dst << " (" << reg.modules().size() << " module(s))\n";
            return 0;
        }
        if (cmd == "backup" && argc >= 3) {
            storage.export_backup_file(argv[2]);
            std::cout << "Exported backup to " << argv[2] << '\n';
            return 0;
        }
        if (cmd == "restore" && argc >= 3) {
            auto b = storage.restore_backup_file(argv[2]);
            std::cout << "Restored " << b.modules.size() << " module config(s)\n";
            return 0;
        }
        if (cmd == "init") {
            return cmd_init(argc, argv);
        }
        if (cmd == "simulate" && argc >= 3) {
            fs::path mod_dir = fs::weakly_canonical(argv[2]);
            auto m = perry::sdk::load_module_manifest_file((mod_dir / "manifest.json").string());
            std::error_code ec;
            fs::path self_exe = fs::read_symlink("/proc/self/exe", ec);
            fs::path sibling = (!ec && self_exe.has_parent_path())
                                   ? (self_exe.parent_path() / "perry")
                                   : fs::path("perry");
            std::string perry_bin = fs::exists(sibling, ec) ? sibling.string() : "perry";
            std::string cmdline = "\"" + perry_bin + "\" --simulate --modules-dir \"" +
                                  mod_dir.parent_path().string() + "\" --open \"" + m.id + "\"";
            return std::system(cmdline.c_str());
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return 1;
    }

    print_usage();
    return 1;
}
