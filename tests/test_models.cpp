#include <gtest/gtest.h>

#include "phantom_air/constants.hpp"
#include "phantom_air/models.hpp"

using namespace phantom_air;

TEST(ModelsTest, DefaultsMatchHardwareShape) {
    Configuration config;
    EXPECT_NO_THROW(config.validate());
    EXPECT_EQ(config.profiles.size(), kProfileCount);
    for (const auto& p : config.profiles) {
        EXPECT_EQ(p.buttons.size(), kButtonCount);
        EXPECT_EQ(p.dpi_stages.size(), kDpiStageCount);
    }
}

TEST(ModelsTest, JsonRoundTrip) {
    Configuration config;
    config.active_profile = 2;
    config.profiles[2].lighting.mode = LightingMode::Ripple;
    config.profiles[2].buttons[3] = ButtonBinding{ActionKind::Keyboard, "chord:CTRL+SHIFT+T", "Key: Ctrl+Shift+T"};
    config.macros.push_back(Macro{"Burst", {MacroEvent{"key_down", "A", 15}, MacroEvent{"key_up", "A", 20}}, "count", 3});

    auto json = to_json(config);
    Configuration restored = configuration_from_json(json);
    EXPECT_EQ(restored.active_profile, 2);
    EXPECT_EQ(restored.profiles[2].lighting.mode, LightingMode::Ripple);
    EXPECT_EQ(restored.profiles[2].buttons[3].action, "chord:CTRL+SHIFT+T");
    ASSERT_EQ(restored.macros.size(), 1u);
    EXPECT_EQ(restored.macros[0].repeat_count, 3);
}

TEST(ModelsTest, RejectsAllDisabledDpiStages) {
    Configuration config;
    for (auto& stage : config.profiles[0].dpi_stages) {
        stage.enabled = false;
    }
    EXPECT_THROW(config.validate(), ValidationError);
}

TEST(ModelsTest, MacroEventValuesValidatedBeforeExecution) {
    std::vector<MacroEvent> bad = {
        {"delay", "later", 20},
        {"move", "12", 20},
        {"wheel", "up", 20},
        {"key_down", "", 20},
        {"unknown", "A", 20},
    };
    for (const auto& ev : bad) {
        EXPECT_THROW(ev.validate(), ValidationError);
    }
}

TEST(ModelsTest, BuiltinPresetsAreAllValid) {
    for (const auto& info : builtin_presets()) {
        Profile p = make_preset_profile(info.kind);
        EXPECT_NO_THROW(p.validate());
    }
}

TEST(ModelsTest, LightingDirectionSymmetryAndValidation) {
    LightingSettings l;
    l.mode = LightingMode::FlowingWater;
    l.direction = 3;  // Overwrite
    l.symmetry = true;
    EXPECT_NO_THROW(l.validate());

    auto json = to_json(l);
    LightingSettings restored = lighting_from_json(json);
    EXPECT_EQ(restored.direction, 3);
    EXPECT_TRUE(restored.symmetry);

    // Backward-compatible load when legacy JSON omits "symmetry".
    json.erase("symmetry");
    LightingSettings legacy = lighting_from_json(json);
    EXPECT_FALSE(legacy.symmetry);
    EXPECT_EQ(legacy.direction, 3);

    l.direction = 4;
    EXPECT_THROW(l.validate(), ValidationError);
    l.direction = -1;
    EXPECT_THROW(l.validate(), ValidationError);
}

TEST(ModelsTest, CustomColorSequenceRoundTripAndValidation) {
    Profile p;
    p.custom_colors = {"#ff3366", "#8ab4f8", "#81c995"};
    p.custom_color_style = "step";
    p.custom_color_order = "lr_split";
    p.custom_color_active = true;
    EXPECT_NO_THROW(p.validate());

    Profile restored = profile_from_json(to_json(p));
    EXPECT_EQ(restored.custom_colors, p.custom_colors);
    EXPECT_EQ(restored.custom_color_style, "step");
    EXPECT_EQ(restored.custom_color_order, "lr_split");
    EXPECT_TRUE(restored.custom_color_active);

    p.custom_color_style = "invalid";
    EXPECT_THROW(p.validate(), ValidationError);
    p.custom_color_style = "morph";
    p.custom_color_order = "invalid_order";
    EXPECT_THROW(p.validate(), ValidationError);

    Configuration cfg;
    cfg.device_id = "evofox_phantom_air";
    cfg.mouse_finish = "red";
    cfg.app_theme = "emerald";
    auto back_cfg = configuration_from_json(to_json(cfg));
    EXPECT_EQ(back_cfg.device_id, "evofox_phantom_air");
    EXPECT_EQ(back_cfg.mouse_finish, "red");
    EXPECT_EQ(back_cfg.app_theme, "emerald");
    cfg.mouse_finish = "neon_pink";
    EXPECT_THROW(cfg.validate(), ValidationError);
    cfg.mouse_finish = "black";
    cfg.app_theme = "invalid_theme";
    EXPECT_THROW(cfg.validate(), ValidationError);
}

TEST(ModelsTest, UserPaletteMaskReactiveMaskAndDoubleClickRange) {
    Profile p;
    EXPECT_EQ(p.double_click_ms, kDefaultDoubleClickMs);
    p.double_click_ms = kDoubleClickMinMs;
    EXPECT_NO_THROW(p.validate());
    p.double_click_ms = kDoubleClickMaxMs;
    EXPECT_NO_THROW(p.validate());
    p.double_click_ms = kDoubleClickMinMs - 1;
    EXPECT_THROW(p.validate(), ValidationError);
    p.double_click_ms = kDoubleClickMaxMs + 1;
    EXPECT_THROW(p.validate(), ValidationError);

    p.double_click_ms = 50;
    p.lighting.mode = LightingMode::FlowingWater;
    p.lighting.user_colors = {
        "#ff0000", "#ff7700", "#ffff00", "#00ff00", "#00ffff", "#0000ff", "#ff00ff"};
    p.lighting.user_color_mask = 0x25;
    p.lighting.react_button_mask = 0x07;
    EXPECT_NO_THROW(p.validate());

    Profile restored = profile_from_json(to_json(p));
    EXPECT_EQ(restored.lighting.user_colors, p.lighting.user_colors);
    EXPECT_EQ(restored.lighting.user_color_mask, 0x25);
    EXPECT_EQ(restored.lighting.react_button_mask, 0x07);

    p.lighting.user_color_mask = 0x00;
    EXPECT_THROW(p.validate(), ValidationError);
    p.lighting.user_color_mask = 0x80;
    EXPECT_THROW(p.validate(), ValidationError);

    p.lighting.user_color_mask = 0x7F;
    p.lighting.mode = LightingMode::Reactive;
    p.lighting.react_button_mask = 0x00;
    EXPECT_THROW(p.validate(), ValidationError);
}
