#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "phantom_air/models.hpp"

namespace phantom_air {

std::filesystem::path config_dir();
std::filesystem::path config_path();
std::filesystem::path hardware_backup_path();
std::filesystem::path color_probe_log_path();

void append_color_probe_log(
    const std::string& entry,
    const std::optional<std::filesystem::path>& path = std::nullopt);

std::filesystem::path save_hardware_backup(
    const std::map<std::uint16_t, std::vector<std::uint8_t>>& blocks,
    const std::optional<std::filesystem::path>& path = std::nullopt,
    const std::string& usb_id = "30fa:1440");

Configuration load_configuration(
    const std::optional<std::filesystem::path>& path = std::nullopt);

std::filesystem::path save_configuration(
    const Configuration& config,
    const std::optional<std::filesystem::path>& path = std::nullopt);

}  // namespace phantom_air
