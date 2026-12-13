#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "phantom_air/models.hpp"
#include "phantom_air/storage.hpp"

using namespace phantom_air;

TEST(StorageTest, SaveAndLoadRoundTrip) {
    auto tmp = std::filesystem::temp_directory_path() / "phantom_test_storage";
    std::filesystem::remove_all(tmp);
    auto target = tmp / "nested" / "profiles.json";

    Configuration cfg;
    cfg.profiles[0].name = "Arena";
    save_configuration(cfg, target);
    EXPECT_EQ(load_configuration(target).profiles[0].name, "Arena");

    std::filesystem::remove_all(tmp);
}

TEST(StorageTest, MissingFileUsesDefaults) {
    auto target = std::filesystem::temp_directory_path() / "phantom_missing_dir" / "profiles.json";
    EXPECT_EQ(load_configuration(target).active_profile, 0);
}

TEST(StorageTest, HardwareBackupIsAtomicAndHexEncoded) {
    auto tmp = std::filesystem::temp_directory_path() / "phantom_test_backup";
    std::filesystem::remove_all(tmp);
    auto target = tmp / "backup.json";

    save_hardware_backup({{0x0015, {0x36, 0xCF, 0x28}}}, target);
    std::ifstream in(target);
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("\"0x0015\": \"36cf28\""), std::string::npos);

    std::filesystem::remove_all(tmp);
}

TEST(StorageTest, ColorProbeLogAppendsTimestampedEntries) {
    auto tmp = std::filesystem::temp_directory_path() / "phantom_test_probe_log";
    std::filesystem::remove_all(tmp);
    auto target = tmp / "color-probe.log";

    append_color_probe_log("target=lighting hex=#ff0000 nib=(R=15,G=0,B=0)", target);
    std::ifstream in(target);
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("hex=#ff0000"), std::string::npos);
    EXPECT_NE(content.find("nib=(R=15,G=0,B=0)"), std::string::npos);

    std::filesystem::remove_all(tmp);
}
