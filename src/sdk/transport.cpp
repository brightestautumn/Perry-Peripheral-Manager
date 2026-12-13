#include "perry_sdk/transport.hpp"

#include <linux/hidraw.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

#include "perry_sdk/log.hpp"

namespace perry::sdk {

namespace fs = std::filesystem;

namespace {

std::optional<std::string> read_trimmed_text(const fs::path& p) {
    std::ifstream in(p);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    return s;
}

std::optional<std::vector<std::uint8_t>> read_binary_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

std::optional<fs::path> find_usb_device_parent(const fs::path& device_link) {
    std::error_code ec;
    fs::path cur = fs::weakly_canonical(device_link, ec);
    if (ec) return std::nullopt;
    for (fs::path p = cur; !p.empty() && p != p.root_path(); p = p.parent_path()) {
        if (fs::exists(p / "idVendor", ec) && fs::exists(p / "idProduct", ec)) {
            return p;
        }
    }
    return std::nullopt;
}

void parse_descriptor_usage(const std::vector<std::uint8_t>& desc,
                            std::uint16_t& out_usage_page,
                            std::uint16_t& out_usage,
                            std::vector<std::uint16_t>& out_usage_pages,
                            std::vector<std::uint16_t>& out_usages) {
    out_usage_page = 0;
    out_usage = 0;
    out_usage_pages.clear();
    out_usages.clear();

    std::size_t i = 0;
    while (i < desc.size()) {
        std::uint8_t b = desc[i];
        if (b == 0xFE) {
            // Long item
            if (i + 1 >= desc.size()) break;
            std::size_t len = desc[i + 1];
            i += 3 + len;
            continue;
        }
        std::uint8_t size_code = b & 0x03U;
        std::size_t len = (size_code == 3) ? 4 : size_code;
        std::uint8_t tag = b & 0xFCU;
        if (i + 1 + len > desc.size()) break;

        std::uint32_t val = 0;
        for (std::size_t k = 0; k < len; ++k) {
            val |= (static_cast<std::uint32_t>(desc[i + 1 + k]) << (8U * k));
        }

        if (tag == 0x04U) {
            std::uint16_t up = static_cast<std::uint16_t>(val & 0xFFFFU);
            if (std::find(out_usage_pages.begin(), out_usage_pages.end(), up) ==
                out_usage_pages.end()) {
                out_usage_pages.push_back(up);
            }
            if (out_usage_page == 0 || (up >= 0xFF00U && out_usage_page < 0xFF00U)) {
                out_usage_page = up;
            }
        } else if (tag == 0x08U) {
            std::uint16_t us = static_cast<std::uint16_t>(val & 0xFFFFU);
            if (std::find(out_usages.begin(), out_usages.end(), us) == out_usages.end()) {
                out_usages.push_back(us);
            }
            if (out_usage == 0) out_usage = us;
        }
        i += 1 + len;
    }
}

class LinuxHidrawTransport final : public IHidTransport {
public:
    explicit LinuxHidrawTransport(DiscoveredHidDevice dev) : info_(std::move(dev)) {
        fd_ = ::open(info_.path.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (fd_ < 0) {
            int err = errno;
            if (err == EACCES || err == EPERM) {
                throw TransportError("Permission denied opening " + info_.path +
                                     " — run `perry-modctl sync-udev` and reconnect device");
            }
            throw TransportError("Cannot open " + info_.path + ": " + std::strerror(err));
        }
    }

    ~LinuxHidrawTransport() override { close(); }

    const DiscoveredHidDevice& info() const override { return info_; }
    bool is_simulated() const override { return false; }

    void close() override {
        std::lock_guard<std::mutex> lk(io_mutex_);
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    void send_feature_report(const std::vector<std::uint8_t>& report) override {
        if (report.empty()) throw TransportError("Empty HID feature report");
        std::lock_guard<std::mutex> lk(io_mutex_);
        if (fd_ < 0) throw TransportError("HID transport closed");
        std::vector<std::uint8_t> buf = report;
        if (::ioctl(fd_, HIDIOCSFEATURE(buf.size()), buf.data()) < 0) {
            int err = errno;
            throw TransportError("HIDIOCSFEATURE failed: " + std::string(std::strerror(err)));
        }
    }

    std::vector<std::uint8_t> get_feature_report(std::uint8_t report_id,
                                                 std::size_t length) override {
        if (length == 0) throw TransportError("Invalid zero feature report read length");
        std::lock_guard<std::mutex> lk(io_mutex_);
        if (fd_ < 0) throw TransportError("HID transport closed");
        std::vector<std::uint8_t> buf(length, 0);
        buf[0] = report_id;
        int rc = ::ioctl(fd_, HIDIOCGFEATURE(buf.size()), buf.data());
        if (rc < 0) {
            int err = errno;
            throw TransportError("HIDIOCGFEATURE failed: " + std::string(std::strerror(err)));
        }
        buf.resize(static_cast<std::size_t>(rc));
        return buf;
    }

    void write_output_report(const std::vector<std::uint8_t>& report) override {
        if (report.empty()) throw TransportError("Empty HID output report");
        std::lock_guard<std::mutex> lk(io_mutex_);
        if (fd_ < 0) throw TransportError("HID transport closed");
        ssize_t w = ::write(fd_, report.data(), report.size());
        if (w < 0) {
            int err = errno;
            throw TransportError("HID output write failed: " + std::string(std::strerror(err)));
        }
    }

    std::vector<std::uint8_t> read_input_report(int timeout_ms) override {
        std::lock_guard<std::mutex> lk(io_mutex_);
        if (fd_ < 0) return {};
        struct pollfd pfd{};
        pfd.fd = fd_;
        pfd.events = POLLIN;
        int rc = ::poll(&pfd, 1, timeout_ms);
        if (rc <= 0 || (pfd.revents & POLLIN) == 0) return {};
        std::vector<std::uint8_t> buf(64, 0);
        ssize_t n = ::read(fd_, buf.data(), buf.size());
        if (n <= 0) return {};
        buf.resize(static_cast<std::size_t>(n));
        return buf;
    }

    bool poll_input_activity() override {
        std::lock_guard<std::mutex> lk(io_mutex_);
        if (fd_ < 0) return false;
        struct pollfd pfd{};
        pfd.fd = fd_;
        pfd.events = POLLIN;
        int rc = ::poll(&pfd, 1, 0);
        if (rc <= 0 || (pfd.revents & POLLIN) == 0) return false;
        std::uint8_t dump[64];
        bool saw = false;
        while (::read(fd_, dump, sizeof(dump)) > 0) {
            saw = true;
        }
        return saw;
    }

private:
    DiscoveredHidDevice info_;
    int fd_ = -1;
    std::mutex io_mutex_;
};

}  // namespace

bool DiscoveredHidDevice::matches(const UsbMatchRule& rule) const {
    if (rule.bus != "hid" && rule.bus != "usb") return false;
    if (rule.vid != vid || rule.pid != pid) return false;
    if (rule.usage_page) {
        if (!usage_pages.empty()) {
            if (std::find(usage_pages.begin(), usage_pages.end(), *rule.usage_page) ==
                usage_pages.end()) {
                return false;
            }
        } else if (usage_page != 0 && *rule.usage_page != usage_page) {
            return false;
        }
    }
    if (rule.usage) {
        if (!usages.empty()) {
            if (std::find(usages.begin(), usages.end(), *rule.usage) == usages.end()) {
                return false;
            }
        } else if (usage != 0 && *rule.usage != usage) {
            return false;
        }
    }
    if (rule.interface_num && interface_num >= 0 && *rule.interface_num != interface_num) {
        return false;
    }
    return true;
}

bool DiscoveredHidDevice::matches_any(const std::vector<UsbMatchRule>& rules) const {
    for (const auto& r : rules) {
        if (matches(r)) return true;
    }
    return false;
}

SimulatedHidTransport::SimulatedHidTransport(DiscoveredHidDevice info) : info_(std::move(info)) {
    info_.simulated = true;
}

void SimulatedHidTransport::set_feature_handler(FeatureHandler fn) {
    std::lock_guard<std::mutex> lk(mutex_);
    on_send_feature_ = std::move(fn);
}

void SimulatedHidTransport::set_get_feature_handler(GetFeatureHandler fn) {
    std::lock_guard<std::mutex> lk(mutex_);
    on_get_feature_ = std::move(fn);
}

void SimulatedHidTransport::send_feature_report(const std::vector<std::uint8_t>& report) {
    FeatureHandler cb;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        sent_features_.push_back(report);
        cb = on_send_feature_;
    }
    if (cb) cb(report);
}

std::vector<std::uint8_t> SimulatedHidTransport::get_feature_report(std::uint8_t report_id,
                                                                      std::size_t length) {
    GetFeatureHandler cb;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        cb = on_get_feature_;
    }
    if (cb) return cb(report_id, length);
    std::vector<std::uint8_t> empty(length, 0);
    if (!empty.empty()) empty[0] = report_id;
    return empty;
}

void SimulatedHidTransport::write_output_report(const std::vector<std::uint8_t>& report) {
    std::lock_guard<std::mutex> lk(mutex_);
    sent_outputs_.push_back(report);
}

std::vector<std::uint8_t> SimulatedHidTransport::read_input_report(int /*timeout_ms*/) {
    std::lock_guard<std::mutex> lk(mutex_);
    if (queued_inputs_.empty()) return {};
    auto r = std::move(queued_inputs_.front());
    queued_inputs_.erase(queued_inputs_.begin());
    return r;
}

bool SimulatedHidTransport::poll_input_activity() {
    std::lock_guard<std::mutex> lk(mutex_);
    if (queued_inputs_.empty()) return false;
    queued_inputs_.clear();
    return true;
}

void SimulatedHidTransport::enqueue_input_report(std::vector<std::uint8_t> report) {
    std::lock_guard<std::mutex> lk(mutex_);
    queued_inputs_.push_back(std::move(report));
}

std::vector<std::vector<std::uint8_t>> SimulatedHidTransport::sent_feature_reports() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return sent_features_;
}

std::vector<std::vector<std::uint8_t>> SimulatedHidTransport::sent_output_reports() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return sent_outputs_;
}

void SimulatedHidTransport::clear_logs() {
    std::lock_guard<std::mutex> lk(mutex_);
    sent_features_.clear();
    sent_outputs_.clear();
}

std::vector<DiscoveredHidDevice> discover_hid_devices(
    const std::vector<UsbMatchRule>& match_filter) {
    std::vector<DiscoveredHidDevice> out;
    const fs::path sys_hidraw("/sys/class/hidraw");
    std::error_code ec;
    if (!fs::exists(sys_hidraw, ec)) return out;

    std::vector<fs::path> entries;
    for (const auto& entry : fs::directory_iterator(sys_hidraw, ec)) {
        if (entry.path().filename().string().rfind("hidraw", 0) == 0) {
            entries.push_back(entry.path());
        }
    }
    std::sort(entries.begin(), entries.end());

    for (const auto& entry : entries) {
        fs::path dev_link = entry / "device";
        auto parent = find_usb_device_parent(dev_link);
        if (!parent) continue;

        auto vid_s = read_trimmed_text(*parent / "idVendor");
        auto pid_s = read_trimmed_text(*parent / "idProduct");
        if (!vid_s || !pid_s) continue;

        unsigned long vid = 0;
        unsigned long pid = 0;
        try {
            vid = std::stoul(*vid_s, nullptr, 16);
            pid = std::stoul(*pid_s, nullptr, 16);
        } catch (...) {
            continue;
        }
        if (vid > 0xFFFF || pid > 0xFFFF) continue;

        DiscoveredHidDevice dev;
        dev.path = "/dev/" + entry.filename().string();
        dev.vid = static_cast<std::uint16_t>(vid);
        dev.pid = static_cast<std::uint16_t>(pid);
        dev.manufacturer = read_trimmed_text(*parent / "manufacturer").value_or("");
        dev.product = read_trimmed_text(*parent / "product").value_or("USB HID Peripheral");
        dev.serial = read_trimmed_text(*parent / "serial").value_or("");

        fs::path resolved_dev = fs::weakly_canonical(dev_link, ec);
        if (!ec) {
            if (auto iface_s = read_trimmed_text(resolved_dev.parent_path() / "bInterfaceNumber")) {
                try {
                    dev.interface_num = static_cast<int>(std::stoul(*iface_s, nullptr, 16));
                } catch (...) {
                }
            }
            if (auto desc = read_binary_file(resolved_dev / "report_descriptor"); desc && !desc->empty()) {
                parse_descriptor_usage(*desc, dev.usage_page, dev.usage, dev.usage_pages, dev.usages);
            }
        }

        if (!match_filter.empty() && !dev.matches_any(match_filter)) {
            continue;
        }
        out.push_back(std::move(dev));
    }

    return out;
}

std::unique_ptr<IHidTransport> open_hid_transport(const DiscoveredHidDevice& dev) {
    if (dev.simulated) {
        return std::make_unique<SimulatedHidTransport>(dev);
    }
    return std::make_unique<LinuxHidrawTransport>(dev);
}

std::string format_packet_hex(const std::vector<std::uint8_t>& packet) {
    std::ostringstream oss;
    oss << std::hex;
    for (std::size_t i = 0; i < packet.size(); ++i) {
        if (i > 0) oss << ' ';
        oss.width(2);
        oss.fill('0');
        oss << static_cast<unsigned>(packet[i]);
    }
    return oss.str();
}

}  // namespace perry::sdk
