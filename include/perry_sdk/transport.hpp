#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "perry_sdk/types.hpp"

namespace perry::sdk {

struct DiscoveredHidDevice {
    std::string path;               // e.g. /dev/hidraw3 or simulated://...
    std::string input_event_path;   // e.g. /dev/input/event5 (when resolved)
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    std::uint16_t usage_page = 0;
    std::uint16_t usage = 0;
    std::vector<std::uint16_t> usage_pages;  // All Top-Level / declared usage pages in descriptor
    std::vector<std::uint16_t> usages;
    int interface_num = -1;
    std::string manufacturer;
    std::string product;
    std::string serial;
    bool simulated = false;

    bool matches(const UsbMatchRule& rule) const;
    bool matches_any(const std::vector<UsbMatchRule>& rules) const;
};

/// Cross-platform hardware HID abstraction. Modules never use raw hidraw/ioctl/OS ifdefs.
class IHidTransport {
public:
    virtual ~IHidTransport() = default;

    virtual const DiscoveredHidDevice& info() const = 0;
    virtual bool is_simulated() const = 0;
    virtual void close() = 0;

    virtual void send_feature_report(const std::vector<std::uint8_t>& report) = 0;
    virtual std::vector<std::uint8_t> get_feature_report(std::uint8_t report_id,
                                                         std::size_t length) = 0;
    virtual void write_output_report(const std::vector<std::uint8_t>& report) = 0;
    virtual std::vector<std::uint8_t> read_input_report(int timeout_ms) = 0;
    virtual bool poll_input_activity() = 0;
};

/// In-memory simulated/replay HID transport so modules & tests run cleanly offline.
class SimulatedHidTransport : public IHidTransport {
public:
    using FeatureHandler = std::function<void(const std::vector<std::uint8_t>&)>;
    using GetFeatureHandler =
        std::function<std::vector<std::uint8_t>(std::uint8_t report_id, std::size_t length)>;

    explicit SimulatedHidTransport(DiscoveredHidDevice info);

    const DiscoveredHidDevice& info() const override { return info_; }
    bool is_simulated() const override { return true; }
    void close() override {}

    void set_feature_handler(FeatureHandler fn);
    void set_get_feature_handler(GetFeatureHandler fn);

    void send_feature_report(const std::vector<std::uint8_t>& report) override;
    std::vector<std::uint8_t> get_feature_report(std::uint8_t report_id,
                                                 std::size_t length) override;
    void write_output_report(const std::vector<std::uint8_t>& report) override;
    std::vector<std::uint8_t> read_input_report(int timeout_ms) override;
    bool poll_input_activity() override;

    void enqueue_input_report(std::vector<std::uint8_t> report);
    std::vector<std::vector<std::uint8_t>> sent_feature_reports() const;
    std::vector<std::vector<std::uint8_t>> sent_output_reports() const;
    void clear_logs();

private:
    DiscoveredHidDevice info_;
    mutable std::mutex mutex_;
    FeatureHandler on_send_feature_;
    GetFeatureHandler on_get_feature_;
    std::vector<std::vector<std::uint8_t>> sent_features_;
    std::vector<std::vector<std::uint8_t>> sent_outputs_;
    std::vector<std::vector<std::uint8_t>> queued_inputs_;
};

/// Enumerate attached Linux HID devices filtered strictly to a module's declared matches.
std::vector<DiscoveredHidDevice> discover_hid_devices(
    const std::vector<UsbMatchRule>& match_filter = {});

/// Open a Linux hidraw transport (caller only receives devices already scoped to its matches).
std::unique_ptr<IHidTransport> open_hid_transport(const DiscoveredHidDevice& dev);

std::string format_packet_hex(const std::vector<std::uint8_t>& packet);

}  // namespace perry::sdk
