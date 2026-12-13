#include <gtest/gtest.h>

#include <linux/input-event-codes.h>
#include <tuple>
#include <vector>

#include "phantom_air/device.hpp"
#include "phantom_air/input_codes.hpp"
#include "phantom_air/input_service.hpp"
#include "phantom_air/models.hpp"

using namespace phantom_air;

namespace {

class MockEmitter : public InputEmitter {
public:
    std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>> events;

    void write(std::uint16_t type, std::uint16_t code, std::int32_t value) override {
        events.emplace_back(type, code, value);
    }
    void syn() override {}
};

const std::vector<std::string> kSampleKcm = {
    "[General]",
    "cursorTheme=breeze",
    "",
    "[Libinput][12538][5184][INSTANT USB  Gaming Mouse]",
    "PointerAcceleration=-0.8",
    "PointerAccelerationProfile=1",
    "PointerNaturalScroll=false",
    "",
    "[Libinput][1111][2222][Other Mouse]",
    "PointerAcceleration=5",
    "",
    "[SomeOtherGroup]",
    "key=value",
};

}  // namespace

TEST(KcmMirrorTest, AppendsVirtualGroupAndIsIdempotent) {
    auto [lines, changed] = mirror_kcm_groups(kSampleKcm);
    EXPECT_TRUE(changed);
    const std::string header = "[Libinput][12538][5184][Phantom Air Control Virtual Mouse]";
    EXPECT_NE(std::find(lines.begin(), lines.end(), header), lines.end());
    EXPECT_NE(std::find(lines.begin(), lines.end(), "PointerAcceleration=-0.8"), lines.end());

    auto [twice, changed2] = mirror_kcm_groups(lines);
    EXPECT_FALSE(changed2);
    EXPECT_EQ(lines, twice);
}

TEST(KcmMirrorTest, UpdatesExistingVirtualGroupAndSkipsWhenNoSource) {
    auto seeded = kSampleKcm;
    seeded.push_back("[Libinput][12538][5184][Phantom Air Control Virtual Mouse]");
    seeded.push_back("PointerAcceleration=-0.2");
    seeded.push_back("CustomThing=keep");

    auto [lines, changed] = mirror_kcm_groups(seeded);
    EXPECT_TRUE(changed);
    EXPECT_NE(std::find(lines.begin(), lines.end(), "PointerAcceleration=-0.8"), lines.end());
    EXPECT_EQ(std::find(lines.begin(), lines.end(), "PointerAcceleration=-0.2"), lines.end());
    EXPECT_NE(std::find(lines.begin(), lines.end(), "CustomThing=keep"), lines.end());

    auto [unchanged, changed_empty] = mirror_kcm_groups({"[General]", "a=b"});
    EXPECT_FALSE(changed_empty);
}

TEST(InputServiceTest, ServiceRequirementChecksScrollHostBindingsAndReactive) {
    Profile p = Configuration().profiles[0];
    p.scroll_speed = 1;
    EXPECT_FALSE(service_required(p));
    p.scroll_speed = 2;
    EXPECT_TRUE(service_required(p));

    p.scroll_speed = 1;
    p.buttons[0] = {ActionKind::Keyboard, "chord:CTRL+SHIFT+T", "New Tab"};
    EXPECT_TRUE(service_required(p));

    p.buttons[0] = {ActionKind::Mouse, "left", "Left click"};
    p.lighting.mode = LightingMode::Reactive;
    p.lighting.react_button_mask = 0x07;
    EXPECT_TRUE(service_required(p));

    p.lighting.react_button_mask = 0x00;
    EXPECT_FALSE(service_required(p));
}

TEST(InputServiceTest, ReactiveButtonResponseRespectsButtonMask) {
    MockEmitter out;
    Configuration cfg;
    cfg.profiles[0].scroll_speed = 1;
    cfg.profiles[0].lighting.mode = LightingMode::Reactive;
    cfg.profiles[0].lighting.react_button_mask = 0x02;  // Right click only

    SimulatorDevice* raw_sim = nullptr;
    Remapper r(out, cfg, std::nullopt, [&]() -> std::unique_ptr<DeviceBackend> {
        auto s = std::make_unique<SimulatorDevice>();
        raw_sim = s.get();
        return s;
    });

    r.binding_event(0, 1);  // Left excluded
    EXPECT_EQ(raw_sim, nullptr);
    r.binding_event(1, 1);  // Right included
    ASSERT_NE(raw_sim, nullptr);
    EXPECT_FALSE(raw_sim->packet_log.empty());
}

TEST(InputServiceTest, ShortcutAndCustomChordEmitOrderedPressAndRelease) {
    MockEmitter out;
    Configuration cfg;
    cfg.profiles[0].scroll_speed = 1;
    cfg.profiles[0].buttons[0] = {ActionKind::Keyboard, "copy", "Copy"};
    cfg.profiles[0].buttons[3] = {ActionKind::Keyboard, "chord:CTRL+SHIFT+T", "Reopen Tab"};

    Remapper r(out, cfg);
    r.binding_event(0, 1);
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_KEY, KEY_LEFTCTRL, 1}, {EV_KEY, KEY_C, 1},
        {EV_KEY, KEY_C, 0}, {EV_KEY, KEY_LEFTCTRL, 0},
    }));

    out.events.clear();
    r.binding_event(3, 1);
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_KEY, KEY_LEFTCTRL, 1}, {EV_KEY, KEY_LEFTSHIFT, 1}, {EV_KEY, KEY_T, 1},
        {EV_KEY, KEY_T, 0}, {EV_KEY, KEY_LEFTSHIFT, 0}, {EV_KEY, KEY_LEFTCTRL, 0},
    }));
}

TEST(InputServiceTest, RightButtonRemapAndPrecisionAndMacroEvents) {
    MockEmitter out;
    Configuration cfg;
    cfg.profiles[0].scroll_speed = 3;
    cfg.profiles[0].buttons[1] = {ActionKind::Mouse, "left", "Left click"};
    cfg.profiles[0].buttons[4] = {ActionKind::Dpi, "precision", "Precision"};

    Remapper r(out, cfg);
    r.binding_event(1, 1);
    r.binding_event(1, 0);
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_KEY, BTN_LEFT, 1}, {EV_KEY, BTN_LEFT, 0},
    }));

    out.events.clear();
    r.handle_event(EV_REL, REL_WHEEL, 2);
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_REL, REL_WHEEL, 6},
    }));

    out.events.clear();
    r.binding_event(4, 1);  // enable precision 0.25x
    r.handle_event(EV_REL, REL_X, 2);
    EXPECT_TRUE(out.events.empty());  // 0.5 accumulated
    r.handle_event(EV_REL, REL_X, 2);
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_REL, REL_X, 1},
    }));

    out.events.clear();
    r.execute_macro_event({"key_down", "A", 0});
    r.execute_macro_event({"key_up", "A", 0});
    r.execute_macro_event({"move", "4,-3", 0});
    r.execute_macro_event({"wheel", "-1", 0});
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_KEY, KEY_A, 1}, {EV_KEY, KEY_A, 0},
        {EV_REL, REL_X, 4}, {EV_REL, REL_Y, -3},
        {EV_REL, REL_WHEEL, -1},
    }));

    out.events.clear();
    cfg.profiles[0].buttons[2] = {ActionKind::Keyboard, "seq:A,B", "Seq: A,B"};
    r.update_config(cfg);
    r.binding_event(2, 1);
    r.stop_all_workers();
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_KEY, KEY_A, 1}, {EV_KEY, KEY_A, 0},
        {EV_KEY, KEY_B, 1}, {EV_KEY, KEY_B, 0},
    }));

    // Repeat-count & while_pressed macros + dynamic update_config hot-reload.
    out.events.clear();
    cfg.macros.clear();
    cfg.macros.push_back(Macro{"Burst", {{"key_down", "KEY_X", 1}, {"key_up", "KEY_X", 1}}, "count", 2});
    cfg.macros.push_back(Macro{"Hold", {{"mouse_down", "BTN_LEFT", 1}, {"mouse_up", "BTN_LEFT", 5}}, "while_pressed", 1});
    cfg.macros.push_back(Macro{"ToggleLoop", {{"key_down", "KEY_Y", 1}, {"key_up", "KEY_Y", 5}}, "toggle", 1});
    cfg.profiles[0].buttons[3] = {ActionKind::Macro, "0", "Macro: Burst"};
    cfg.profiles[0].buttons[4] = {ActionKind::Macro, "1", "Macro: Hold"};
    cfg.profiles[0].buttons[2] = {ActionKind::Macro, "2", "Macro: ToggleLoop"};
    r.update_config(cfg);
    r.binding_event(3, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    r.stop_all_workers();
    EXPECT_EQ(out.events, (std::vector<std::tuple<std::uint16_t, std::uint16_t, std::int32_t>>{
        {EV_KEY, KEY_X, 1}, {EV_KEY, KEY_X, 0},
        {EV_KEY, KEY_X, 1}, {EV_KEY, KEY_X, 0},
    }));

    out.events.clear();
    r.binding_event(4, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    r.binding_event(4, 0);
    EXPECT_FALSE(out.events.empty());
    EXPECT_EQ(out.events.front(), (std::tuple<std::uint16_t, std::uint16_t, std::int32_t>{EV_KEY, BTN_LEFT, 1}));
    EXPECT_EQ(out.events.back(), (std::tuple<std::uint16_t, std::uint16_t, std::int32_t>{EV_KEY, BTN_LEFT, 0}));

    out.events.clear();
    r.binding_event(2, 1);  // Toggle ON
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    r.binding_event(2, 1);  // Toggle OFF
    EXPECT_FALSE(out.events.empty());
    EXPECT_EQ(out.events.front(), (std::tuple<std::uint16_t, std::uint16_t, std::int32_t>{EV_KEY, KEY_Y, 1}));
    EXPECT_EQ(out.events.back(), (std::tuple<std::uint16_t, std::uint16_t, std::int32_t>{EV_KEY, KEY_Y, 0}));
}
