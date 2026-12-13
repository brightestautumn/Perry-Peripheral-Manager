#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "phantom_air/constants.hpp"
#include "phantom_air/models.hpp"
#include "phantom_air/protocol.hpp"

namespace phantom_air {

inline constexpr std::size_t kMemoryBlockSize = 8;

class DeviceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class PermissionDenied : public DeviceError {
public:
    using DeviceError::DeviceError;
};

enum class SensorModel {
    InstantA825Wired,
    InstantS203Wireless,
};

struct DeviceInfo {
    std::string path;
    std::string name;
    std::uint16_t vendor_id = 0;
    std::uint16_t product_id = 0;
    std::optional<int> interface;
    std::optional<std::string> serial;
    bool simulated = false;

    bool operator==(const DeviceInfo&) const = default;
};

SensorModel detect_sensor_model(const DeviceInfo& info);
std::string_view sensor_display_name(SensorModel model);
std::vector<int> supported_dpi_for_sensor(SensorModel model);

using BlockMap = std::map<std::uint16_t, std::vector<std::uint8_t>>;

struct WritePlan {
    BlockMap writes;
    std::vector<std::uint16_t> unchanged_blocks;
    std::vector<std::string> changed_domains;
    std::vector<std::string> considered_domains;
};

struct AppliedResult {
    std::vector<Packet> packets;
    std::vector<std::string> written_domains;
    std::vector<std::string> unchanged_domains;
};

struct OwnedState {
    std::array<std::optional<std::uint8_t>, kButtonCount> button_codes;
    std::array<std::optional<ButtonBinding>, kButtonCount> button_bindings;
    std::array<std::optional<std::uint8_t>, kDpiStageCount> dpi_codes;
    std::array<std::optional<int>, kDpiStageCount> dpi_values;
    std::array<bool, kDpiStageCount> dpi_ambiguous = {};
    std::optional<std::uint8_t> enabled_mask;
    std::optional<int> active_stage;
    std::optional<int> double_click_ms;
    std::optional<int> polling_rate;
    std::array<std::optional<std::string>, kDpiStageCount> stage_colors;
    std::array<std::optional<std::string>, kUserColorCount> lighting_user_colors;
    std::optional<std::uint8_t> lighting_user_color_mask;
    std::optional<LightingMode> lighting_mode;
    std::optional<int> lighting_brightness;
    std::optional<int> lighting_speed;
    std::optional<int> lighting_direction;
    std::optional<bool> lighting_symmetry;
};

std::vector<std::uint16_t> block_starts(const MemoryFragments& fragments);
BlockMap merge_blocks(const MemoryFragments& fragments, const BlockMap& originals);
std::vector<std::uint16_t> profile_block_addresses(const Profile& profile);

WritePlan plan_memory_writes(
    const Profile& profile,
    const BlockMap& live_blocks,
    const std::vector<std::string>& force_domains = {});

OwnedState decode_owned_state(const BlockMap& blocks);

std::vector<std::string> describe_divergence(const OwnedState& state, const Profile& profile);

struct PullResult {
    std::vector<std::tuple<std::string, std::string, std::string>> changes;
    std::vector<std::string> warnings;
};

PullResult apply_state_to_profile(const OwnedState& state, Profile& profile);

std::vector<DeviceInfo> discover_devices(
    const std::filesystem::path& sys_class = "/sys/class/hidraw");

class DeviceBackend {
public:
    virtual ~DeviceBackend() = default;
    virtual const DeviceInfo& info() const = 0;
    virtual std::vector<Packet> apply_lighting(const Profile& profile) = 0;
    virtual std::vector<Packet> send_button_response_event(
        const Profile& profile, std::size_t button_index, bool pressed) = 0;
    virtual std::vector<Packet> apply_color_slots_only(
        const std::array<std::string, kDpiStageCount>& colors) = 0;
    virtual Packet apply_color_slot_single(int slot, std::string_view color) = 0;
    virtual std::vector<Packet> apply_active_stage_only(int stage) = 0;
    virtual std::vector<Packet> apply_dpi(const Profile& profile) = 0;
    virtual AppliedResult apply_profile(
        const Profile& profile,
        const std::vector<std::string>& force_domains = {}) = 0;
    virtual std::vector<Packet> apply_live_reports(const Profile& profile) = 0;
    virtual BlockMap read_blocks(const std::vector<std::uint16_t>& addresses) = 0;
    virtual std::optional<int> read_live_dpi_stage() = 0;
    virtual bool poll_input_activity() = 0;
    virtual void close() = 0;
};

class HidrawDevice : public DeviceBackend {
public:
    explicit HidrawDevice(DeviceInfo info);
    ~HidrawDevice() override;

    HidrawDevice(const HidrawDevice&) = delete;
    HidrawDevice& operator=(const HidrawDevice&) = delete;

    const DeviceInfo& info() const override { return info_; }

    std::vector<std::uint8_t> read_memory(std::uint16_t address, std::size_t length);
    std::vector<Packet> write_memory(std::uint16_t address,
                                     const std::vector<std::uint8_t>& data,
                                     bool verify = true);

    std::vector<Packet> apply_lighting(const Profile& profile) override;
    std::vector<Packet> send_button_response_event(
        const Profile& profile, std::size_t button_index, bool pressed) override;
    std::vector<Packet> apply_color_slots_only(
        const std::array<std::string, kDpiStageCount>& colors) override;
    Packet apply_color_slot_single(int slot, std::string_view color) override;
    std::vector<Packet> apply_active_stage_only(int stage) override;
    std::vector<Packet> apply_dpi(const Profile& profile) override;
    AppliedResult apply_profile(
        const Profile& profile,
        const std::vector<std::string>& force_domains = {}) override;
    std::vector<Packet> apply_live_reports(const Profile& profile) override;
    BlockMap read_blocks(const std::vector<std::uint16_t>& addresses) override;
    std::optional<int> read_live_dpi_stage() override;
    bool poll_input_activity() override;

    // Replay the vendor capture transactions (baseline factory reset).
    std::size_t replay_transactions(
        const std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>>& transactions,
        const std::vector<Packet>& trailing_direct);

    void close() override;

    static void set_feature(int fd, const Packet& packet);
    static Packet get_feature(int fd, std::uint8_t report_id = kFeatureReportId,
                              std::size_t length = kFeatureReportLength);

protected:
    // Hookable constructor/primitives for deterministic unit tests.
    HidrawDevice(DeviceInfo info, int fd) : info_(std::move(info)), fd_(fd) {}
    virtual void sleep_ms(int ms) const;
    virtual void raw_set_feature(const Packet& packet);
    virtual Packet raw_get_feature(std::uint8_t report_id, std::size_t length);

private:
    BlockMap read_blocks_raw(const std::vector<std::uint16_t>& addresses, bool allow_zero_mask);
    std::vector<Packet> commit_memory_blocks(const BlockMap& blocks, bool verify = true);

    DeviceInfo info_;
    int fd_ = -1;
    BlockMap cached_blocks_;
};

class SimulatorDevice : public DeviceBackend {
public:
    SimulatorDevice();

    const DeviceInfo& info() const override { return info_; }
    std::vector<Packet> apply_lighting(const Profile& profile) override;
    std::vector<Packet> send_button_response_event(
        const Profile& profile, std::size_t button_index, bool pressed) override;
    std::vector<Packet> apply_color_slots_only(
        const std::array<std::string, kDpiStageCount>& colors) override;
    Packet apply_color_slot_single(int slot, std::string_view color) override;
    std::vector<Packet> apply_active_stage_only(int stage) override;
    std::vector<Packet> apply_dpi(const Profile& profile) override;
    AppliedResult apply_profile(
        const Profile& profile,
        const std::vector<std::string>& force_domains = {}) override;
    std::vector<Packet> apply_live_reports(const Profile& profile) override;
    BlockMap read_blocks(const std::vector<std::uint16_t>& addresses) override;
    std::optional<int> read_live_dpi_stage() override;
    bool poll_input_activity() override { return false; }
    void close() override {}

    std::string diagnostics() const;

    std::vector<Packet> packet_log;
    BlockMap memory;
    std::vector<std::string> last_written_domains;

private:
    DeviceInfo info_;
};

std::unique_ptr<DeviceBackend> connect(bool prefer_simulator = false);

}  // namespace phantom_air
