#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>

#include "phantom_air/device.hpp"
#include "phantom_air/models.hpp"
#include "phantom_air/protocol.hpp"

using namespace phantom_air;

namespace {

class FakeHidrawDevice : public HidrawDevice {
public:
    FakeHidrawDevice()
        : HidrawDevice(DeviceInfo{"fake://hidraw", "Fake Mouse", kUsbVendorId, kUsbProductId, 1, std::nullopt, false},
                       9),
          memory(128, 0) {
        memory[0x19] = 0x3F;  // valid enable mask for read guard
    }

    std::vector<std::uint8_t> memory;
    std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>> writes;
    std::vector<Packet> sent_packets;
    bool fail_on_18 = false;
    bool failed_once = false;
    bool reject_zero_guard = false;
    bool saw_program_on_read = false;
    bool saw_read_before_finalize = false;

protected:
    void sleep_ms(int) const override {}
    void raw_set_feature(const Packet& pkt) override {
        sent_packets.push_back(pkt);
        if (pkt[1] == 0x18 && pkt[2] == 0x03 && fail_on_18 && !failed_once &&
            static_cast<std::uint16_t>(pkt[4] | (pkt[5] << 8)) == 0x0018) {
            failed_once = true;
            throw DeviceError("injected failure");
        }
        if (pkt[1] == 0x20) {
            if (saw_finalize_10_) {
                pending_finalize_ = false;
                saw_finalize_10_ = false;
            }
        } else if (pkt[1] == 0x18) {
            std::uint8_t op = pkt[2];
            std::uint8_t off = pkt[3];
            std::uint16_t addr = static_cast<std::uint16_t>(pkt[4] | (pkt[5] << 8));
            std::uint8_t val = pkt[6];
            std::uint8_t last = pkt[7];
            if (op == 0x03) {
                staged_is_read_ = false;
                staged_addr_ = addr;
                staged_[off] = val;
            } else if (op == 0x05) {
                if (pending_finalize_) {
                    saw_read_before_finalize = true;
                }
                staged_is_read_ = true;
                read_byte_ = memory[static_cast<std::size_t>(addr) + off];
            } else if (op == 0x09) {
                if (staged_is_read_) {
                    saw_program_on_read = true;
                } else if (!staged_.empty()) {
                    pending_finalize_ = true;
                    saw_finalize_10_ = false;
                    std::vector<std::uint8_t> blk;
                    for (int i = 0; i <= static_cast<int>(last); ++i) {
                        std::uint8_t b = staged_[static_cast<std::uint8_t>(i)];
                        memory[static_cast<std::size_t>(addr) + static_cast<std::size_t>(i)] = b;
                        blk.push_back(b);
                    }
                    writes.emplace_back(addr, blk);
                }
                staged_.clear();
                staged_is_read_ = false;
            } else if (op == 0x10) {
                saw_finalize_10_ = true;
            } else if (op == 0x00 && staged_is_read_) {
                staged_.clear();
                staged_is_read_ = false;
            }
        }
        (void)staged_addr_;
        (void)reject_zero_guard;
    }

    Packet raw_get_feature(std::uint8_t, std::size_t) override {
        Packet p{};
        p[0] = kFeatureReportId;
        p[1] = read_byte_;
        return p;
    }

private:
    std::uint16_t staged_addr_ = 0;
    std::map<std::uint8_t, std::uint8_t> staged_;
    bool staged_is_read_ = false;
    std::uint8_t read_byte_ = 0;
    bool pending_finalize_ = false;
    bool saw_finalize_10_ = false;
};

}  // namespace

TEST(DeviceTest, EmptySysfsReturnsNoDevices) {
    auto tmp = std::filesystem::temp_directory_path() / "phantom_empty_sysfs";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);
    EXPECT_TRUE(discover_devices(tmp).empty());
    std::filesystem::remove_all(tmp);
}

TEST(DeviceTest, SimulatorLogsLightingAndFullProfile) {
    SimulatorDevice sim;
    Profile p = Configuration().profiles[0];
    auto light = sim.apply_lighting(p);
    EXPECT_FALSE(light.empty());
    EXPECT_EQ(sim.packet_log, light);

    // Identical EEPROM lighting reapply skips redundant writes.
    sim.packet_log.clear();
    auto light2 = sim.apply_lighting(p);
    EXPECT_TRUE(light2.empty());
    EXPECT_TRUE(sim.packet_log.empty());

    // SingleStatic emits EEPROM write + live 0x07 0x14 color slots so solid color applies immediately.
    sim.packet_log.clear();
    p.lighting.mode = LightingMode::SingleStatic;
    p.lighting.color = "#0077ff";
    auto static_pkts = sim.apply_lighting(p);
    EXPECT_GT(static_pkts.size(), 6u);
    EXPECT_EQ(static_pkts.back()[1], 0x14);

    // Switching from SingleStatic to DpiStatic persists stage low nibbles if needed and restores the
    // 6 DPI color slots in live RAM; once EEPROM already holds those stage colors, only the 6 live
    // 0x07 0x14 reports are emitted.
    sim.packet_log.clear();
    p.lighting.mode = LightingMode::DpiStatic;
    auto dpi_restore_pkts = sim.apply_lighting(p);
    ASSERT_GE(dpi_restore_pkts.size(), kDpiStageCount);
    EXPECT_EQ(dpi_restore_pkts[dpi_restore_pkts.size() - kDpiStageCount],
              encode_color(0, p.dpi_stages[0].color));
    EXPECT_EQ(dpi_restore_pkts.back(), encode_color(5, p.dpi_stages[5].color));

    p.lighting.mode = LightingMode::SingleStatic;
    sim.apply_lighting(p);
    sim.packet_log.clear();
    p.lighting.mode = LightingMode::DpiStatic;
    auto dpi_live_only = sim.apply_lighting(p);
    ASSERT_EQ(dpi_live_only.size(), kDpiStageCount);
    EXPECT_EQ(dpi_live_only[0], encode_color(0, p.dpi_stages[0].color));
    EXPECT_EQ(dpi_live_only[5], encode_color(5, p.dpi_stages[5].color));

    // Reactive Button Response emits per-button click flashes only for enabled react_button_mask bits.
    p.lighting.mode = LightingMode::Reactive;
    p.lighting.react_button_mask = 0x05;  // Buttons 0 and 2 enabled
    EXPECT_TRUE(sim.send_button_response_event(p, 1, true).empty());
    auto rx_press = sim.send_button_response_event(p, 2, true);
    ASSERT_EQ(rx_press.size(), 1u);
    EXPECT_EQ(rx_press[0][2], 0x84);

    SimulatorDevice sim2;
    auto res = sim2.apply_profile(Configuration().profiles[0]);
    EXPECT_GT(res.packets.size(), 30u);
    EXPECT_EQ(sim2.packet_log, res.packets);
}

TEST(DeviceTest, SparseFieldsMergeIntoCompleteVendorBlocks) {
    MemoryFragments frags = {
        {0x08, {0x21, 0x22}},
        {0x15, {0xAA, 0xBB, 0xCC}},
        {0x1E, {0x07}},
    };
    EXPECT_EQ(block_starts(frags), (std::vector<std::uint16_t>{0x08, 0x10, 0x18}));
    BlockMap originals = {
        {0x08, {0, 1, 2, 3, 4, 5, 6, 7}},
        {0x10, {0, 1, 2, 3, 4, 5, 6, 7}},
        {0x18, {0, 1, 2, 3, 4, 5, 6, 7}},
    };
    auto merged = merge_blocks(frags, originals);
    EXPECT_EQ(merged.at(0x08), (std::vector<std::uint8_t>{0x21, 0x22, 2, 3, 4, 5, 6, 7}));
    EXPECT_EQ(merged.at(0x10), (std::vector<std::uint8_t>{0, 1, 2, 3, 4, 0xAA, 0xBB, 0xCC}));
    EXPECT_EQ(merged.at(0x18), (std::vector<std::uint8_t>{0, 1, 2, 3, 4, 5, 0x07, 7}));
}

TEST(DeviceTest, ProfileFailureRollsBackPriorVerifiedWrites) {
    auto tmp_cfg = std::filesystem::temp_directory_path() / "phantom_test_rollback_cfg";
    std::filesystem::remove_all(tmp_cfg);
    ::setenv("XDG_CONFIG_HOME", tmp_cfg.c_str(), 1);

    FakeHidrawDevice dev;
    dev.fail_on_18 = true;
    EXPECT_THROW(dev.apply_profile(Configuration().profiles[0]), DeviceError);
    std::vector<std::uint8_t> expected(128, 0);
    expected[0x19] = 0x3F;
    EXPECT_EQ(dev.memory, expected);

    std::filesystem::remove_all(tmp_cfg);
    ::unsetenv("XDG_CONFIG_HOME");
}

TEST(DeviceTest, IdenticalReapplyWritesNoMemoryBlocks) {
    auto tmp_cfg = std::filesystem::temp_directory_path() / "phantom_test_reapply_cfg";
    std::filesystem::remove_all(tmp_cfg);
    ::setenv("XDG_CONFIG_HOME", tmp_cfg.c_str(), 1);

    FakeHidrawDevice dev;
    Profile p = Configuration().profiles[0];
    auto first = dev.apply_profile(p);
    std::vector<std::uint16_t> written_addrs;
    for (const auto& [addr, _] : dev.writes) written_addrs.push_back(addr);
    EXPECT_EQ(written_addrs, (std::vector<std::uint16_t>{0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x38}));
    EXPECT_EQ(first.written_domains,
              (std::vector<std::string>{std::string(kDomainButtons), std::string(kDomainDpiState),
                                        std::string(kDomainDpiValues), std::string(kDomainLighting),
                                        std::string(kDomainStageColors)}));

    dev.writes.clear();
    auto second = dev.apply_profile(p);
    EXPECT_TRUE(dev.writes.empty());
    EXPECT_TRUE(second.written_domains.empty());

    // Standalone apply_lighting writes only changed lighting registers without stomping DPI stages.
    p.lighting.mode = LightingMode::Flicker;
    p.lighting.brightness = 4;
    p.dpi_stages[0].color = "#123456";  // Un-applied DPI change
    dev.apply_lighting(p);
    EXPECT_FALSE(dev.writes.empty());
    EXPECT_EQ(dev.memory[0x33], 0xBF);
    EXPECT_EQ(dev.memory[0x3F] >> 4, 0x03);
    // Low nibble of 0x21 (DPI stage 1 green) remained intact instead of taking #123456.
    EXPECT_NE(dev.memory[0x21] & 0x0FU, quantized_inverted_nibble(0x34));

    std::filesystem::remove_all(tmp_cfg);
    ::unsetenv("XDG_CONFIG_HOME");
}

TEST(DeviceTest, PlanWritesOnlyChangedDomainsAndPreservesUnknownBytes) {
    Profile p = Configuration().profiles[0];
    BlockMap live = {
        {0x08, std::vector<std::uint8_t>(8, 0)},
        {0x10, {0xDE, 0xAD, 0xBE, 0xEF, 0x42, 0, 0, 0}},
        {0x18, {0, 0x11, 0x22, 0x33, 0x00, 0x00, 0, 0x77}},
        {0x20, std::vector<std::uint8_t>(8, 0)},
        {0x28, std::vector<std::uint8_t>(8, 0)},
        {0x30, {0x11, 0x22, 0xA5, 0x3F, 0x55, 0x66, 0x77, 0x88}},
        {0x38, {0x12, 0x34, 0x8B, 0x56, 0x78, 0x9A, 0x00, 0x00}},
    };
    auto plan = plan_memory_writes(p, live);
    EXPECT_EQ(plan.writes.at(0x10)[0], 0xDE);
    EXPECT_EQ(plan.writes.at(0x10)[4], 0x42);
    EXPECT_EQ(plan.writes.at(0x10)[3], 0x30);
    EXPECT_EQ(plan.writes.at(0x18)[2], 0x32);
    EXPECT_EQ(plan.writes.at(0x18)[3], 0x00);
    EXPECT_EQ(plan.writes.at(0x18)[7], 0x77);
    EXPECT_EQ(plan.writes.at(0x30)[2], 0xA5);
    EXPECT_EQ(plan.writes.at(0x30)[3], 0x3F);
    EXPECT_EQ(plan.writes.at(0x38)[0], 0x12);
    EXPECT_EQ(plan.writes.at(0x38)[1], 0x34);
    EXPECT_EQ(plan.writes.at(0x38)[2] & 0x8FU, 0x8B);

    BlockMap matched = plan.writes;
    auto plan_again = plan_memory_writes(p, matched);
    EXPECT_TRUE(plan_again.writes.empty());

    p.polling_rate = 500;
    auto poll_plan = plan_memory_writes(p, matched);
    EXPECT_EQ(poll_plan.writes.size(), 1u);
    EXPECT_TRUE(poll_plan.writes.count(0x18));
    EXPECT_EQ(poll_plan.changed_domains, (std::vector<std::string>{std::string(kDomainDpiState)}));

    p.polling_rate = 1000;
    p.lighting.mode = LightingMode::Flicker;
    p.lighting.brightness = 4;
    p.lighting.direction = 2;
    p.lighting.symmetry = true;
    auto light_plan = plan_memory_writes(p, matched);
    EXPECT_EQ(light_plan.changed_domains, (std::vector<std::string>{std::string(kDomainLighting)}));
    EXPECT_EQ(light_plan.writes.at(0x18)[4], 0x83);
    EXPECT_EQ(light_plan.writes.at(0x30)[3], 0xBF);
    EXPECT_EQ(light_plan.writes.at(0x38)[2], 0xEB);
    EXPECT_EQ(light_plan.writes.at(0x38)[7] >> 4, 0x03);

    p.lighting = LightingSettings{};
    auto forced = plan_memory_writes(p, matched, {std::string(kDomainButtons)});
    EXPECT_EQ(forced.writes.size(), 1u);
    EXPECT_TRUE(forced.writes.count(0x08));
}

TEST(DeviceTest, DecodeOwnedStateAndApplyStateAndReadGuard) {
    for (int dpi : kSupportedDpi) {
        Profile p = Configuration().profiles[0];
        p.dpi_stages[0].value = dpi;
        auto frags = encode_profile_memory(p);
        BlockMap zero_blocks;
        for (auto a : block_starts(frags)) zero_blocks[a] = std::vector<std::uint8_t>(8, 0);
        auto blocks = merge_blocks(frags, zero_blocks);
        auto state = decode_owned_state(blocks);
        std::uint8_t code5 = dpi_to_5bit_code(dpi);
        EXPECT_EQ(state.dpi_codes[0], code5);
        EXPECT_EQ(state.dpi_values[0], dpi);
        EXPECT_FALSE(state.dpi_ambiguous[0]);
    }

    auto state_unknown = decode_owned_state({
        {0x08, {0x21, 0x22, 0x23, 0x24, 0x77, 0x26, 0x00, 0x00}},
        {0x10, {0x00, 0x00, 0x00, 0x30, 0x00, 0x36, 0xCF, 0x09}},
        {0x18, {0xFF, 0x3F, 0x05, 0x00, 0x00, 0x00, 0x05, 0x00}},
    });
    EXPECT_FALSE(state_unknown.button_bindings[4].has_value());
    EXPECT_EQ(state_unknown.button_codes[4], 0x77);
    EXPECT_EQ(state_unknown.dpi_values[0], 600);
    EXPECT_FALSE(state_unknown.dpi_ambiguous[0]);
    EXPECT_FALSE(state_unknown.dpi_values[5].has_value());
    EXPECT_FALSE(state_unknown.active_stage.has_value());
    EXPECT_FALSE(state_unknown.polling_rate.has_value());
    EXPECT_EQ(state_unknown.double_click_ms, 5);

    Profile target = Configuration().profiles[0];
    int orig_dc = target.double_click_ms;
    auto pulled = apply_state_to_profile(state_unknown, target);
    EXPECT_FALSE(pulled.warnings.empty());
    EXPECT_EQ(target.double_click_ms, orig_dc);

    auto state_valid_dc = decode_owned_state({
        {0x18, {0x19, 0x3F, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00}},
    });
    EXPECT_EQ(state_valid_dc.double_click_ms, 50);

    FakeHidrawDevice zero_dev;
    zero_dev.memory[0x19] = 0x00;
    EXPECT_THROW(zero_dev.read_blocks({0x08, 0x10, 0x18}), DeviceError);
    EXPECT_FALSE(zero_dev.saw_program_on_read);

    // apply_lighting must recover when 0x0018/0x0020 were previously zeroed instead of throwing.
    Profile p_recover = Configuration().profiles[0];
    p_recover.lighting.mode = LightingMode::FlowingWater;
    p_recover.lighting.speed = 3;
    p_recover.lighting.direction = 1;
    p_recover.lighting.symmetry = false;
    EXPECT_NO_THROW(zero_dev.apply_lighting(p_recover));
    EXPECT_EQ(zero_dev.memory[0x19], 0x3F);
    EXPECT_EQ(zero_dev.memory[0x1C], 0xB3);
    EXPECT_FALSE(zero_dev.saw_program_on_read);
}

TEST(DeviceTest, ExactStageColorsRoundTripAndDecodeBaseline) {
    Profile p = Configuration().profiles[0];
    p.lighting.mode = LightingMode::Ripple;
    p.lighting.brightness = 5;
    p.lighting.speed = 4;
    p.lighting.direction = 1;
    p.lighting.symmetry = false;
    p.dpi_stages[0].color = "#C061CB";
    p.dpi_stages[5].color = "#33d17a";
    auto frags = encode_profile_memory(p);
    BlockMap zeros = {
        {0x08, std::vector<std::uint8_t>(8, 0)},
        {0x10, std::vector<std::uint8_t>(8, 0)},
        {0x18, std::vector<std::uint8_t>(8, 0)},
        {0x20, std::vector<std::uint8_t>(8, 0)},
        {0x28, std::vector<std::uint8_t>(8, 0)},
        {0x30, {0, 0, 0xFF, 0x3F, 0, 0, 0, 0}},
        {0x38, std::vector<std::uint8_t>(8, 0)},
    };
    auto merged = merge_blocks(frags, zeros);
    auto state = decode_owned_state(merged);
    EXPECT_EQ(state.stage_colors[0], "#cc66cc");
    EXPECT_EQ(state.stage_colors[5], "#33dd77");
    EXPECT_EQ(state.lighting_mode, LightingMode::Ripple);
    EXPECT_EQ(state.lighting_brightness, 5);
    EXPECT_EQ(state.lighting_speed, 4);
    EXPECT_EQ(state.lighting_direction, 1);
    EXPECT_EQ(state.lighting_symmetry, false);
    EXPECT_TRUE(describe_divergence(state, p).empty());

    // Decode anko.pcapng active-low (R, G, B) 0x0020..0x0033 bytes (low nibble = DPI stage)
    auto baseline_state = decode_owned_state({
        {0x20, {0x00, 0x11, 0xFF, 0xF0, 0xFF, 0x0F, 0x00, 0xFF}},
        {0x28, {0x88, 0xFD, 0x00, 0xBF, 0x00, 0xFF, 0xFF, 0xFF}},
        {0x30, {0x00, 0x00, 0xFF, 0x3F, 0x00, 0x00, 0x00, 0x00}},
    });
    EXPECT_EQ(baseline_state.stage_colors[0], "#ffee00");
    EXPECT_EQ(baseline_state.stage_colors[1], "#ff0000");
    EXPECT_EQ(baseline_state.stage_colors[2], "#ff0077");
    EXPECT_EQ(baseline_state.stage_colors[3], "#22ff00");
    EXPECT_EQ(baseline_state.stage_colors[4], "#ff0000");
    EXPECT_EQ(baseline_state.stage_colors[5], "#00ffff");
}

TEST(DeviceTest, SensorModelDistinguishesWiredA825FromWirelessS203) {
    DeviceInfo wired{"/dev/hidraw1", "USB  Gaming Mouse", kUsbVendorId, kUsbProductId, 1, std::nullopt, false};
    EXPECT_EQ(detect_sensor_model(wired), SensorModel::InstantA825Wired);
    DeviceInfo wired_alt{"/dev/hidraw3", "INSTANT USB GAMING MOUSE", kUsbVendorId, kUsbProductIdWiredAlt, 1, std::nullopt, false};
    EXPECT_EQ(detect_sensor_model(wired_alt), SensorModel::InstantA825Wired);
    EXPECT_TRUE(is_supported_product_id(kUsbProductIdWiredAlt));
    auto wired_dpi = supported_dpi_for_sensor(SensorModel::InstantA825Wired);
    ASSERT_FALSE(wired_dpi.empty());
    EXPECT_EQ(wired_dpi.front(), 600);
    EXPECT_EQ(wired_dpi.back(), 12800);
    EXPECT_EQ(wired_dpi.size(), 21u);

    DeviceInfo wireless{"/dev/hidraw2", "2.4G Wireless Gaming Mouse", kUsbVendorId, 0x1540, 1, std::nullopt, false};
    EXPECT_EQ(detect_sensor_model(wireless), SensorModel::InstantS203Wireless);
    auto wireless_dpi = supported_dpi_for_sensor(SensorModel::InstantS203Wireless);
    EXPECT_EQ(wireless_dpi.front(), 200);
    EXPECT_EQ(wireless_dpi.back(), 12800);
    EXPECT_EQ(wireless_dpi.size(), 23u);
}

TEST(DeviceTest, CommitOrderEmitsFinalize20AndLiveLightingReport) {
    auto tmp_cfg = std::filesystem::temp_directory_path() / "phantom_test_commit_order_cfg";
    std::filesystem::remove_all(tmp_cfg);
    ::setenv("XDG_CONFIG_HOME", tmp_cfg.c_str(), 1);

    FakeHidrawDevice dev;
    Profile p = Configuration().profiles[0];
    p.lighting.mode = LightingMode::Flicker;
    p.lighting.brightness = 5;
    p.lighting.speed = 3;

    dev.apply_profile(p);
    EXPECT_FALSE(dev.saw_read_before_finalize);
    bool has_20 = std::any_of(dev.sent_packets.begin(), dev.sent_packets.end(), [](const Packet& pkt) {
        return pkt[0] == kFeatureReportId && pkt[1] == 0x20 && pkt[2] == 0x00;
    });
    EXPECT_TRUE(has_20);
    ASSERT_FALSE(dev.sent_packets.empty());
    const Packet* last_light = nullptr;
    for (const auto& pkt : dev.sent_packets) {
        if (pkt[0] == kFeatureReportId && pkt[1] == 0x13) last_light = &pkt;
    }
    ASSERT_NE(last_light, nullptr);
    EXPECT_EQ((*last_light)[6], 0x80);  // Extended Flicker live bit

    // Reapplying lighting even with identical EEPROM still pushes live 0x07 0x13 report.
    dev.sent_packets.clear();
    dev.writes.clear();
    auto light_pkts = dev.apply_lighting(p);
    EXPECT_TRUE(dev.writes.empty());
    ASSERT_FALSE(light_pkts.empty());
    EXPECT_EQ(light_pkts.back()[1], 0x13);
    EXPECT_EQ(light_pkts.back()[6], 0x80);

    // Live DPI update persists stage & values, finalizes with 0x20 before verify.
    dev.sent_packets.clear();
    p.active_dpi_stage = 4;
    p.dpi_stages[4].value = 3200;
    auto dpi_pkts = dev.apply_dpi(p);
    EXPECT_FALSE(dev.saw_read_before_finalize);
    EXPECT_EQ(dev.memory[0x18], 0x18 + 4);
    EXPECT_TRUE(std::any_of(dpi_pkts.begin(), dpi_pkts.end(), [](const Packet& pkt) {
        return pkt[1] == 0x20;
    }));

    std::filesystem::remove_all(tmp_cfg);
    ::unsetenv("XDG_CONFIG_HOME");
}

TEST(DeviceTest, DpiSyncedLightingPersistsStageColorsAndDpiPreservesSolidStatic) {
    auto tmp_cfg = std::filesystem::temp_directory_path() / "phantom_test_dpi_light_sync_cfg";
    std::filesystem::remove_all(tmp_cfg);
    ::setenv("XDG_CONFIG_HOME", tmp_cfg.c_str(), 1);

    FakeHidrawDevice dev;
    Profile p = Configuration().profiles[0];
    dev.apply_profile(p);

    // Editing stage color under DpiStatic via apply_lighting must persist low nibbles to EEPROM.
    p.lighting.mode = LightingMode::DpiStatic;
    p.dpi_stages[2].color = "#00ff00";  // active-low RGB: R=F, G=0, B=F
    dev.apply_lighting(p);
    EXPECT_EQ(dev.memory[0x26] & 0x0FU, 0x0FU);
    EXPECT_EQ(dev.memory[0x27] & 0x0FU, 0x00U);
    EXPECT_EQ(dev.memory[0x28] & 0x0FU, 0x0FU);

    // Updating DPI under SingleStatic must re-push solid live color slots + 0x07 0x13 after 0x07 0x20.
    p.lighting.mode = LightingMode::SingleStatic;
    p.lighting.color = "#0077ff";
    dev.apply_lighting(p);
    dev.sent_packets.clear();
    p.dpi_stages[0].value = 800;
    auto dpi_pkts = dev.apply_dpi(p);
    auto finalize_it = std::find_if(dpi_pkts.begin(), dpi_pkts.end(), [](const Packet& pkt) {
        return pkt[0] == kFeatureReportId && pkt[1] == 0x20;
    });
    ASSERT_NE(finalize_it, dpi_pkts.end());
    auto color_after_finalize = std::find_if(finalize_it, dpi_pkts.end(), [&](const Packet& pkt) {
        return pkt == encode_color(0, "#0077ff");
    });
    EXPECT_NE(color_after_finalize, dpi_pkts.end());
    EXPECT_EQ(dpi_pkts.back()[1], 0x13);

    // SingleBreathing updates LED_USER[0] high nibbles and live 0x07 0x14 color slots.
    p.lighting.mode = LightingMode::SingleBreathing;
    p.lighting.color = "#ff0077";  // active-low RGB: R=0, G=F, B=8
    auto breath_pkts = dev.apply_lighting(p);
    EXPECT_EQ(dev.memory[0x20] >> 4, 0x00U);
    EXPECT_EQ(dev.memory[0x21] >> 4, 0x0FU);
    EXPECT_EQ(dev.memory[0x22] >> 4, 0x08U);
    EXPECT_TRUE(std::any_of(breath_pkts.begin(), breath_pkts.end(), [](const Packet& pkt) {
        return pkt == encode_color(0, "#ff0077");
    }));

    std::filesystem::remove_all(tmp_cfg);
    ::unsetenv("XDG_CONFIG_HOME");
}
