#include "phantom_air/storage.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace phantom_air {

namespace {

void atomic_write_string(const std::filesystem::path& target, const std::string& payload,
                         const std::string& prefix) {
    std::filesystem::create_directories(target.parent_path());
    std::string tmpl = (target.parent_path() / (prefix + "XXXXXX.json")).string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = ::mkstemps(buf.data(), 5);  // ".json" length = 5
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), "mkstemps failed");
    }
    std::filesystem::path tmp_path(buf.data());
    auto cleanup = [&]() {
        std::error_code ec;
        std::filesystem::remove(tmp_path, ec);
    };
    try {
        std::size_t written = 0;
        while (written < payload.size()) {
            ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
            if (n < 0) {
                if (errno == EINTR) continue;
                throw std::system_error(errno, std::generic_category(), "write failed");
            }
            written += static_cast<std::size_t>(n);
        }
        if (::fsync(fd) != 0) {
            throw std::system_error(errno, std::generic_category(), "fsync failed");
        }
        ::close(fd);
        fd = -1;
        std::filesystem::rename(tmp_path, target);
    } catch (...) {
        if (fd >= 0) ::close(fd);
        cleanup();
        throw;
    }
}

std::string bytes_to_hex(const std::vector<std::uint8_t>& data) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::uint8_t b : data) {
        out << std::setw(2) << static_cast<int>(b);
    }
    return out.str();
}

}  // namespace

std::filesystem::path config_dir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "phantom-air-control";
    }
    const char* home = std::getenv("HOME");
    std::filesystem::path base = (home && *home) ? std::filesystem::path(home) : std::filesystem::temp_directory_path();
    return base / ".config" / "phantom-air-control";
}

std::filesystem::path config_path() {
    return config_dir() / "profiles.json";
}

std::filesystem::path hardware_backup_path() {
    return config_dir() / "hardware-backup.json";
}

std::filesystem::path color_probe_log_path() {
    return config_dir() / "color-probe.log";
}

void append_color_probe_log(
    const std::string& entry,
    const std::optional<std::filesystem::path>& path) {
    std::filesystem::path target = path.value_or(color_probe_log_path());
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    std::ofstream out(target, std::ios::app);
    if (!out) return;

    std::time_t now = std::time(nullptr);
    std::tm tm_now{};
    ::localtime_r(&now, &tm_now);
    char ts[32]{};
    std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_now);
    out << '[' << ts << "] " << entry << '\n';
}

std::filesystem::path save_hardware_backup(
    const std::map<std::uint16_t, std::vector<std::uint8_t>>& blocks,
    const std::optional<std::filesystem::path>& path,
    const std::string& usb_id) {
    std::filesystem::path target = path.value_or(hardware_backup_path());
    nlohmann::json blocks_json = nlohmann::json::object();
    for (const auto& [addr, bytes] : blocks) {
        char key[16];
        std::snprintf(key, sizeof(key), "0x%04x", addr);
        blocks_json[key] = bytes_to_hex(bytes);
    }
    nlohmann::json payload = {
        {"usb_id", usb_id},
        {"blocks", blocks_json},
    };
    atomic_write_string(target, payload.dump(2) + "\n", "hardware-");
    return target;
}

Configuration load_configuration(const std::optional<std::filesystem::path>& path) {
    std::filesystem::path target = path.value_or(config_path());
    if (!std::filesystem::exists(target)) {
        return Configuration();
    }
    std::ifstream in(target);
    if (!in) {
        throw std::runtime_error("Cannot open configuration file: " + target.string());
    }
    nlohmann::json raw;
    in >> raw;
    return configuration_from_json(raw);
}

std::filesystem::path save_configuration(
    const Configuration& config,
    const std::optional<std::filesystem::path>& path) {
    config.validate();
    std::filesystem::path target = path.value_or(config_path());
    atomic_write_string(target, to_json(config).dump(2) + "\n", "profiles-");
    return target;
}

}  // namespace phantom_air
