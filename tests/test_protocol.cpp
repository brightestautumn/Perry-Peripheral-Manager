#include <gtest/gtest.h>

#include "phantom_air/constants.hpp"
#include "phantom_air/models.hpp"
#include "phantom_air/protocol.hpp"

using namespace phantom_air;

TEST(ProtocolTest, ColorPacketMatchesInstantLayout) {
    // 0x07 0x14: b[2] = (slot << 5) | inv4(R), b[3] = (inv4(G) << 4) | inv4(B)
    Packet expected = {0x07, 0x14, 0x40, 0x7F, 0x00, 0x00, 0x00, 0x00};
    EXPECT_EQ(encode_color(2, "#ff8000"), expected);
    EXPECT_EQ(encode_color(0, "#ff0000"), (Packet{0x07, 0x14, 0x00, 0xFF, 0, 0, 0, 0}));
    EXPECT_EQ(encode_color(1, "#00ff00"), (Packet{0x07, 0x14, 0x2F, 0x0F, 0, 0, 0, 0}));
    EXPECT_EQ(encode_color(3, "#0000ff"), (Packet{0x07, 0x14, 0x6F, 0xF0, 0, 0, 0, 0}));
}

TEST(ProtocolTest, DirectModePacket) {
    LightingSettings s{LightingMode::DpiStatic, "#ff6b35", 7, 3, 1, false};
    Packet expected = {0x07, 0x13, 0xFF, 0xA3, 0x1B, 0x00, 0x00, 0x02};
    EXPECT_EQ(encode_lighting(s), expected);
}

TEST(ProtocolTest, ExtendedModeUsesEepromBit33AndLiveB6) {
    LightingSettings s{LightingMode::Flicker, "#ff6b35", 4, 2, 0, false};
    Packet expected = {0x07, 0x13, 0xFF, 0x82, 0x0B, 0x03, 0x80, 0x02};
    EXPECT_EQ(encode_lighting(s), expected);

    Profile p;
    p.lighting = s;
    auto frags = encode_lighting_fragment(p);
    EXPECT_EQ(frags.at(0x001C), (std::vector<std::uint8_t>{0x82, 0xFF}));
    EXPECT_EQ(frags.at(0x0033), (std::vector<std::uint8_t>{0xBF}));
}

TEST(ProtocolTest, AllHardwarePresetsDirectionAndSymmetryEncodeCorrectly) {
    struct Case {
        LightingMode mode;
        std::uint8_t expected_b2;
        std::uint8_t expected_b3;
        bool expected_ext;
    };
    const std::array<Case, 16> cases = {{
        {LightingMode::DpiBreathing, 0xFF, 0x82, false},
        {LightingMode::CycleBreathing, 0xFF, 0x92, false},
        {LightingMode::DpiStatic, 0xFF, 0xA2, false},
        {LightingMode::SingleStatic, 0xFF, 0xA2, false},
        {LightingMode::FlowingWater, 0xFF, 0xB2, false},
        {LightingMode::MonoWater, 0xFF, 0xC2, false},
        {LightingMode::Comet, 0xFF, 0xD2, false},
        {LightingMode::Neon, 0xFF, 0xE2, false},
        {LightingMode::Ambilight, 0xFF, 0xF2, false},
        {LightingMode::Flicker, 0xFF, 0x82, true},
        {LightingMode::StarTrek, 0xFF, 0x92, true},
        {LightingMode::Ripple, 0xFF, 0xA2, true},
        {LightingMode::Enraptured, 0xFF, 0xB2, true},
        {LightingMode::Reactive, 0xFF, 0x9A, false},
        {LightingMode::SingleBreathing, 0x81, 0x92, false},
        {LightingMode::CycleColor, 0xFF, 0x92, false},
    }};
    for (const auto& c : cases) {
        LightingSettings l{c.mode, "#00ff80", 5, 2, 2, true};
        Packet pkt = encode_lighting(l);
        EXPECT_EQ(pkt[2], c.expected_b2);
        EXPECT_EQ(pkt[3], c.expected_b3);
        EXPECT_EQ(pkt[4], 0x6B);  // Symmetry (0x40) | Two-way (0x20) | 0x0B
        EXPECT_EQ(pkt[5], 0x02);  // (7 - 5) & 7
        EXPECT_EQ(pkt[6], c.expected_ext ? 0x80 : 0x00);
        EXPECT_EQ(pkt[7], 0x02);

        Profile p;
        p.lighting = l;
        auto lf = encode_lighting_fragment(p);
        EXPECT_EQ(lf.at(0x001C), (std::vector<std::uint8_t>{c.expected_b3, c.expected_b2}));
        EXPECT_EQ(lf.at(0x0033), (std::vector<std::uint8_t>{c.expected_ext ? std::uint8_t(0xBF)
                                                                           : std::uint8_t(0x3F)}));
        EXPECT_EQ(lf.at(0x003A), (std::vector<std::uint8_t>{0x6B}));
        EXPECT_EQ(lf.at(0x003E), (std::vector<std::uint8_t>{0x8F, 0x20}));  // u6=#7700ff -> inv(8,F,0) -> 3E=8F, 3F=(7-5)<<4|0=20
    }
}

TEST(ProtocolTest, OffUsesSpeedSevenWithoutClobberingDpiColors) {
    LightingSettings s;
    s.mode = LightingMode::Off;
    s.brightness = 6;
    std::array<std::string, 6> colors = {"#ff0000", "#00ff00", "#0000ff", "#ffff00", "#00ffff", "#ff00ff"};
    auto pkts = encode_lighting_transaction(s, colors);
    ASSERT_EQ(pkts.size(), 7u);
    EXPECT_EQ(pkts[0], encode_color(0, "#ff0000"));
    EXPECT_EQ(pkts.back()[3], 0x97);
    EXPECT_EQ(pkts.back()[5], 0x07);
}

TEST(ProtocolTest, RejectsBadSlotAndColor) {
    EXPECT_THROW(encode_color(6, "#ffffff"), ProtocolError);
    EXPECT_THROW(encode_color(0, "orange"), ProtocolError);
}

TEST(ProtocolTest, MemoryPacketMatchesVendorLayout) {
    Packet expected = {0x07, 0x18, 0x05, 0x02, 0x34, 0x12, 0x00, 0x07};
    EXPECT_EQ(encode_memory_packet(0x05, 0x1234, 2, 0, 7), expected);
}

TEST(ProtocolTest, MemoryReadTransactionMatchesVendorSequence) {
    auto tx = encode_memory_read_transaction(0x18, 2);
    ASSERT_EQ(tx.prepare.size(), 3u);
    EXPECT_EQ(tx.prepare[0], (Packet{0x07, 0x18, 0x03, 0x00, 0x18, 0x00, 0x00, 0x01}));
    EXPECT_EQ(tx.prepare[1], (Packet{0x07, 0x18, 0x03, 0x01, 0x18, 0x00, 0x00, 0x01}));
    EXPECT_EQ(tx.prepare[2], (Packet{0x07, 0x18, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00}));
    EXPECT_EQ(tx.reads[1], (Packet{0x07, 0x18, 0x05, 0x01, 0x18, 0x00, 0x00, 0x01}));
    ASSERT_EQ(tx.finish.size(), 1u);
    EXPECT_EQ(tx.finish[0], (Packet{0x07, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
}

TEST(ProtocolTest, MemoryWriteTransactionMatchesVendorSequence) {
    auto frames = encode_memory_write_transaction(0x70, {0x12, 0x34});
    ASSERT_EQ(frames.size(), 4u);
    EXPECT_EQ(frames[0], (Packet{0x07, 0x18, 0x03, 0x00, 0x70, 0x00, 0x12, 0x01}));
    EXPECT_EQ(frames[1], (Packet{0x07, 0x18, 0x03, 0x01, 0x70, 0x00, 0x34, 0x01}));
    EXPECT_EQ(frames[2], (Packet{0x07, 0x18, 0x09, 0x00, 0x70, 0x00, 0x00, 0x01}));
    EXPECT_EQ(frames[3], (Packet{0x07, 0x18, 0x00, 0x00, 0x70, 0x00, 0x00, 0x00}));
}

TEST(ProtocolTest, MemoryTransactionsRejectOutOfRange) {
    EXPECT_THROW(encode_memory_read_transaction(0, 257), ProtocolError);
    EXPECT_THROW(encode_memory_write_transaction(0, {}), ProtocolError);
    EXPECT_THROW(encode_memory_packet(0, 0x10000), ProtocolError);
}

TEST(ProtocolTest, DefaultProfileMatchesCapturedVendorBytes) {
    auto mem = encode_profile_memory(Configuration().profiles[0]);
    EXPECT_EQ(mem.at(0x0008), (std::vector<std::uint8_t>{0x21, 0x22, 0x23, 0x24, 0x25, 0x26}));
    EXPECT_EQ(mem.at(0x0013), (std::vector<std::uint8_t>{0x30}));
    EXPECT_EQ(mem.at(0x0015), (std::vector<std::uint8_t>{0x36, 0xCF, 0x28}));
    EXPECT_EQ(mem.at(0x0018), (std::vector<std::uint8_t>{0x19}));
    EXPECT_EQ(mem.at(0x0019), (std::vector<std::uint8_t>{0x3F}));
    EXPECT_EQ(mem.at(0x001A), (std::vector<std::uint8_t>{0x32, 0x00}));
    EXPECT_EQ(mem.at(0x001E), (std::vector<std::uint8_t>{0x00}));
}

TEST(ProtocolTest, AllDpiScaleCodesAndPollingRates) {
    constexpr std::array<std::uint8_t, 23> expected = {
        1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13,
        14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8,
    };
    for (std::size_t i = 0; i < kSupportedDpi.size(); ++i) {
        Profile p = Configuration().profiles[0];
        p.dpi_stages[0].value = kSupportedDpi[i];
        auto mem = encode_profile_memory(p);
        EXPECT_EQ(mem.at(0x0015)[0] >> 4, expected[i]);
        std::uint8_t bit0 = (kSupportedDpi[i] >= 5600) ? 1 : 0;
        EXPECT_EQ(mem.at(0x0013)[0] & 0x01, bit0);
    }
    const std::array<std::pair<int, std::uint8_t>, 4> rates = {{
        {125, 7}, {250, 3}, {500, 1}, {1000, 0},
    }};
    for (auto [rate, enc] : rates) {
        Profile p = Configuration().profiles[0];
        p.polling_rate = rate;
        EXPECT_EQ(encode_profile_memory(p).at(0x001E), (std::vector<std::uint8_t>{enc}));
    }
}

TEST(ProtocolTest, NativeActionCodesMatchCapturedValues) {
    EXPECT_EQ(encode_button({ActionKind::Dpi, "cycle_down", "DPI down"}), 0x2C);
    EXPECT_EQ(encode_button({ActionKind::Profile, "next", "Next profile"}), 0x2D);
    EXPECT_EQ(encode_button({ActionKind::Lighting, "next", "Next lighting"}), 0x35);
    EXPECT_EQ(encode_button({ActionKind::Mouse, "double_click", "Double click"}), 0x28);
    EXPECT_EQ(encode_button({ActionKind::Mouse, "rapid_fire", "Rapid fire"}), 0x29);
}

TEST(ProtocolTest, HostBindingKeepsPhysicalEventSource) {
    Profile p = Configuration().profiles[0];
    p.buttons[0] = {ActionKind::Keyboard, "copy", "Copy"};
    p.buttons[1] = {ActionKind::Mouse, "left", "Left"};
    EXPECT_EQ(encode_profile_memory(p).at(0x0008),
              (std::vector<std::uint8_t>{0x21, 0x22, 0x23, 0x24, 0x25, 0x26}));
    p.buttons[5] = {ActionKind::Macro, "0", "Macro"};
    EXPECT_THROW(encode_profile_memory(p), ProtocolError);
}

TEST(ProtocolTest, AnyButtonRemapRequiresHostService) {
    Profile p = Configuration().profiles[0];
    p.scroll_speed = 1;
    EXPECT_FALSE(profile_requires_host(p));
    p.buttons[1] = {ActionKind::Mouse, "left", "Left"};
    EXPECT_TRUE(profile_requires_host(p));
    EXPECT_EQ(encode_profile_memory(p).at(0x0008),
              (std::vector<std::uint8_t>{0x21, 0x22, 0x23, 0x24, 0x25, 0x26}));
}

TEST(ProtocolTest, PrimaryColorAndPaletteAndNormalization) {
    EXPECT_TRUE(lighting_uses_primary_color(LightingMode::SingleStatic));
    EXPECT_TRUE(lighting_uses_primary_color(LightingMode::SingleBreathing));
    EXPECT_FALSE(lighting_uses_primary_color(LightingMode::MonoWater));
    EXPECT_FALSE(lighting_uses_primary_color(LightingMode::CycleColor));
    EXPECT_FALSE(lighting_uses_primary_color(LightingMode::Off));

    EXPECT_TRUE(lighting_uses_user_palette(LightingMode::CycleBreathing));
    EXPECT_TRUE(lighting_uses_user_palette(LightingMode::FlowingWater));
    EXPECT_TRUE(lighting_uses_user_palette(LightingMode::MonoWater));
    EXPECT_TRUE(lighting_uses_user_palette(LightingMode::Comet));
    EXPECT_FALSE(lighting_uses_user_palette(LightingMode::SingleStatic));

    EXPECT_EQ(quantize_to_4bit_hex("#f88212"), "#ff8811");
    EXPECT_EQ(encode_button_response_flash(3, 0x05),
              (Packet{0x07, 0x13, 0x85, 0x13, 0x0B, 0x00, 0x00, 0x02}));
    EXPECT_EQ(encode_button_response_restore(3),
              (Packet{0x07, 0x13, 0xFF, 0x9B, 0x0B, 0x00, 0x00, 0x02}));

    EXPECT_EQ(encode_fire_interval(1000), (Packet{0x07, 0x17, 0x03, 0xE8, 0, 0, 0, 0}));
    EXPECT_THROW(encode_fire_interval(9), ProtocolError);

    EXPECT_EQ(normalize_hex_color("#ff69b4"), "#ff69b4");
    EXPECT_EQ(normalize_hex_color(" 'F69' "), "#ff6699");
    EXPECT_EQ(normalize_hex_color("0xFF69B4"), "#ff69b4");
    EXPECT_FALSE(normalize_hex_color("red").has_value());
    EXPECT_FALSE(normalize_hex_color("##ff69b4").has_value());

    EXPECT_EQ(rgba_to_hex(1.0, 0.4117, 0.7058), "#ff69b4");
    EXPECT_EQ(rgba_to_hex(-2.0, 0.5, 9.0), "#0080ff");

    Profile p = Configuration().profiles[0];
    p.lighting.mode = LightingMode::Off;
    EXPECT_TRUE(stage_colors_hidden(p));
    p.lighting.mode = LightingMode::DpiStatic;
    EXPECT_FALSE(stage_colors_hidden(p));
}

TEST(ProtocolTest, StageColorsPackUserHiAndDpiLoInvertedRgbNibbles) {
    Profile p = Configuration().profiles[0];
    p.lighting.mode = LightingMode::SingleStatic;
    p.lighting.color = "#0080ff";
    p.lighting.user_color_mask = 0x15;
    const std::array<const char*, 6> cols = {
        "#ff0000", "#00ff00", "#0000ff", "#ffff00", "#00ffff", "#ff00ff",
    };
    for (std::size_t i = 0; i < 6; ++i) p.dpi_stages[i].color = cols[i];
    auto frags = encode_stage_colors_fragment(p);
    ASSERT_EQ(frags.size(), 3u);
    EXPECT_EQ(frags.at(0x0020).size(), 8u);
    EXPECT_EQ(frags.at(0x0028).size(), 8u);
    EXPECT_EQ(frags.at(0x0030).size(), 2u);
    EXPECT_EQ(fragment_domain(0x0030), kDomainStageColors);
    EXPECT_EQ(fragment_domain(0x0033), kDomainLighting);

    std::vector<std::uint8_t> combined = frags.at(0x0020);
    combined.insert(combined.end(), frags.at(0x0028).begin(), frags.at(0x0028).end());
    combined.insert(combined.end(), frags.at(0x0030).begin(), frags.at(0x0030).end());
    // Default kDefaultUserColors[0..5] = #ffee00, #0077ff, #ff0077, #00ff44, #ff0000, #00ffff
    EXPECT_EQ(combined, (std::vector<std::uint8_t>{
        0x00, 0x1F, 0xFF,  // S0: user #ffee00 (0,1,F) | dpi #ff0000 (0,F,F)
        0xFF, 0x80, 0x0F,  // S1: user #0077ff (F,8,0) | dpi #00ff00 (F,0,F)
        0x0F, 0xFF, 0x80,  // S2: user #ff0077 (0,F,8) | dpi #0000ff (F,F,0)
        0xF0, 0x00, 0xBF,  // S3: user #00ff44 (F,0,B) | dpi #ffff00 (0,0,F)
        0x0F, 0xF0, 0xF0,  // S4: user #ff0000 (0,F,F) | dpi #00ffff (F,0,0)
        0xF0, 0x0F, 0x00,  // S5: user #00ffff (F,0,0) | dpi #ff00ff (0,F,0)
    }));
}

TEST(ProtocolTest, FinalizeSequenceMatchesVendorCapture) {
    auto frames = encode_memory_finalize();
    ASSERT_EQ(frames.size(), 3u);
    EXPECT_EQ(frames[0], (Packet{0x07, 0x18, 0x10, 0, 0, 0, 0, 0}));
    EXPECT_EQ(frames[1], (Packet{0x07, 0x18, 0x00, 0, 0, 0, 0, 0}));
    EXPECT_EQ(frames[2], (Packet{0x07, 0x20, 0x00, 0, 0, 0, 0, 0}));
}
