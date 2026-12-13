#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "perry_sdk/input_codes.hpp"
#include "perry_sdk/input_rules.hpp"
#include "perry_sdk/log.hpp"
#include "perry_sdk/module_loader.hpp"
#include "perry_sdk/storage.hpp"
#include "perry_sdk/types.hpp"

namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    explicit TempDir(const std::string& tag) {
        path = fs::temp_directory_path() / ("perry-test-" + tag);
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() { fs::remove_all(path); }
};

}  // namespace

TEST(PerrySdkRegistry, ZeroDefaultModulesInstalled) {
    TempDir empty_mods("empty");
    perry::sdk::ModuleRegistry reg;
    reg.set_search_paths({empty_mods.path.string()});
    reg.rescan();
    EXPECT_TRUE(reg.modules().empty());
}

TEST(PerrySdkManifest, OfflineByDefaultUnlessDeclaredInternet) {
    nlohmann::json offline_mod = {
        {"schema_version", 1},
        {"id", "org.perry.test-kb"},
        {"slug", "test-kb"},
        {"name", "Test Mechanical Keyboard"},
        {"category", "keyboard"},
        {"version", "1.0.0"},
        {"sdk_abi", "1.0"},
        {"entry_library", "libmod_test_kb.so"},
        {"illustration", ""},
        {"matches", {{{"bus", "hid"}, {"vid", "0x1234"}, {"pid", "0x5678"}}}},
        {"capabilities", {{"controls", false}, {"lighting", true}, {"performance", true}}},
        {"permissions", {"hid"}},
    };
    auto m = perry::sdk::parse_module_manifest(offline_mod, "/tmp/test-kb");
    EXPECT_FALSE(m.requires_internet);
    EXPECT_TRUE(m.illustration.empty());
    EXPECT_EQ(m.category, perry::sdk::DeviceCategory::Keyboard);
    EXPECT_TRUE(m.is_abi_compatible());

    offline_mod["requires_internet"] = true;
    auto m_net = perry::sdk::parse_module_manifest(offline_mod, "/tmp/test-kb");
    EXPECT_TRUE(m_net.requires_internet);
}

TEST(PerrySdkStorage, OfflineBackupAndRestoreRoundTrip) {
    TempDir cfg("backup");
    perry::sdk::PerryStorage store(cfg.path.string());

    perry::sdk::AppPreferences prefs;
    prefs.theme = "emerald";
    prefs.density = "compact";
    prefs.animations = false;
    store.save_preferences(prefs);

    perry::sdk::ModuleSavedData mod;
    mod.module_id = "org.perry.gamepad-x";
    mod.active_profile_id = "fps";
    perry::sdk::PerryProfile prof;
    prof.id = "fps";
    prof.name = "Apex";
    prof.module_id = mod.module_id;
    prof.category = perry::sdk::DeviceCategory::Gamepad;
    prof.module_state = {{"left_deadzone", 0.06}, {"gyro", true}};
    mod.profiles.push_back(prof);
    mod.color_presets.push_back(
        {"cp1", "Ice", "#00FFFF", {"#00FFFF", "#0088FF", "#FFFFFF"}, 0x07, false});
    store.save_module_data(mod);

    perry::sdk::MacroDef mac{"m1", "Quick Ping", "once", 1, perry::sdk::MacroBackend::HostDaemon,
                              {{"key_down", "KEY_G", 15}, {"key_up", "KEY_G", 15}}};
    store.save_macros({mac});

    std::string backup_file = (cfg.path / "bundle.perry-backup.json").string();
    store.export_backup_file(backup_file);

    // Restore into a completely fresh XDG root
    TempDir fresh("restore");
    perry::sdk::PerryStorage target(fresh.path.string());
    auto restored = target.restore_backup_file(backup_file);
    EXPECT_EQ(restored.preferences.theme, "emerald");
    EXPECT_EQ(restored.preferences.density, "compact");
    EXPECT_FALSE(restored.preferences.animations);
    ASSERT_EQ(restored.modules.size(), 1U);
    EXPECT_EQ(restored.modules[0].module_id, "org.perry.gamepad-x");
    ASSERT_EQ(restored.macros.size(), 1U);
    EXPECT_EQ(restored.macros[0].name, "Quick Ping");

    auto loaded_mod = target.load_module_data("org.perry.gamepad-x");
    EXPECT_EQ(loaded_mod.active_profile_id, "fps");
    ASSERT_EQ(loaded_mod.color_presets.size(), 1U);
    EXPECT_EQ(loaded_mod.color_presets[0].name, "Ice");
}

TEST(PerryInputGuard, RejectsKeyboardRemappingForKeydBoundary) {
    perry::sdk::HostInputRule mouse_rule{"org.perry.mouse", 0x30FA, 0x1440,
                                         "mouse_button", 0x113, "media", "PLAYPAUSE"};
    perry::sdk::HostInputRule kb_rule{"org.perry.keyboard", 0x1234, 0x5678,
                                      "keyboard_key", 30, "keyboard", "KEY_ESCAPE"};
    std::vector<std::string> warnings;
    auto clean = perry::sdk::sanitize_host_rules({mouse_rule, kb_rule}, &warnings);
    ASSERT_EQ(clean.size(), 1U);
    EXPECT_EQ(clean[0].source_input_kind, "mouse_button");
    EXPECT_EQ(warnings.size(), 1U);
}

TEST(PerryLogStore, RecordsAndFiltersStartupLogs) {
    perry::sdk::LogStore store(10);
    store.append(perry::sdk::LogLevel::Info, "boot", "Perry initialized");
    store.append(perry::sdk::LogLevel::Warning, "hid", "Permission denied on /dev/hidraw9");
    store.append(perry::sdk::LogLevel::Error, "abi", "Mismatch v2.0");

    auto errs = store.entries(perry::sdk::LogLevel::Error);
    ASSERT_EQ(errs.size(), 1U);
    EXPECT_EQ(errs[0].source, "abi");

    auto hid_logs = store.entries(std::nullopt, "hidraw");
    ASSERT_EQ(hid_logs.size(), 1U);
    EXPECT_EQ(hid_logs[0].level, perry::sdk::LogLevel::Warning);
}

TEST(PerrySdkTransport, MatchesMultiCollectionVendorUsagePage) {
    perry::sdk::DiscoveredHidDevice dev;
    dev.path = "/dev/hidraw1";
    dev.vid = 0x30FA;
    dev.pid = 0x1440;
    dev.usage_page = 0xFF00;
    dev.usage_pages = {0x0001, 0x0007, 0x000C, 0xFF00, 0xFF01};

    perry::sdk::UsbMatchRule vendor_rule;
    vendor_rule.bus = "hid";
    vendor_rule.vid = 0x30FA;
    vendor_rule.pid = 0x1440;
    vendor_rule.usage_page = 0xFF00;
    EXPECT_TRUE(dev.matches(vendor_rule));

    perry::sdk::UsbMatchRule wrong_page = vendor_rule;
    wrong_page.usage_page = 0xFF99;
    EXPECT_FALSE(dev.matches(wrong_page));
}

TEST(PerrySdkInputCodes, ResolvesKeysAndChords) {
    EXPECT_TRUE(perry::sdk::resolve_input_code("KEY_A").has_value());
    EXPECT_TRUE(perry::sdk::resolve_input_code("btn_side").has_value());
    auto chord = perry::sdk::parse_keyboard_action("chord:CTRL+SHIFT+T");
    ASSERT_TRUE(chord.has_value());
    EXPECT_FALSE(chord->is_sequence);
    EXPECT_EQ(chord->codes.size(), 3U);

    auto seq = perry::sdk::parse_keyboard_action("seq:A,B,ENTER");
    ASSERT_TRUE(seq.has_value());
    EXPECT_TRUE(seq->is_sequence);
    EXPECT_EQ(seq->codes.size(), 3U);
}
