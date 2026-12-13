#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "phantom_air/constants.hpp"

namespace phantom_air {

class ValidationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class ActionKind {
    Mouse,
    Dpi,
    Profile,
    Lighting,
    Keyboard,
    Media,
    Macro,
    Disabled,
};

std::string_view to_string(ActionKind kind);
ActionKind action_kind_from_string(std::string_view text);

struct ButtonBinding {
    ActionKind kind = ActionKind::Mouse;
    std::string action;
    std::string label;

    bool operator==(const ButtonBinding&) const = default;
};

struct DpiStage {
    bool enabled = true;
    int value = 1200;
    std::string color = "#0077ff";

    void validate() const;
    bool operator==(const DpiStage&) const = default;
};

enum class LightingMode {
    DpiBreathing,
    CycleBreathing,
    DpiStatic,
    SingleStatic,
    FlowingWater,
    MonoWater,
    Comet,
    Neon,
    Ambilight,
    Flicker,
    StarTrek,
    Ripple,
    Enraptured,
    Reactive,
    SingleBreathing,
    CycleColor,
    Off,
};

const std::vector<LightingMode>& all_lighting_modes();
std::string_view to_string(LightingMode mode);
std::string_view lighting_label(LightingMode mode);
LightingMode lighting_mode_from_string(std::string_view text);

inline std::array<std::string, kUserColorCount> default_user_colors() {
    std::array<std::string, kUserColorCount> cols{};
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        cols[i] = std::string(kDefaultUserColors[i]);
    }
    return cols;
}

struct LightingSettings {
    LightingMode mode = LightingMode::CycleColor;
    std::string color = "#ff0000";
    int brightness = 6;
    int speed = 3;
    int direction = 0;  // 0=Clockwise, 1=Anti-Clockwise, 2=Two-way, 3=Overwrite
    bool symmetry = false;
    std::array<std::string, kUserColorCount> user_colors = default_user_colors();
    std::uint8_t user_color_mask = 0x7F;                  // bits 0..6 enable hardware slots COL0..6
    std::uint8_t react_button_mask = kDefaultReactButtonMask;  // bits 0..5 enable reactive flash per button

    void validate() const;
    bool operator==(const LightingSettings&) const = default;
};

struct MacroEvent {
    std::string kind;
    std::string value;
    int delay_ms = 20;

    void validate() const;
    bool operator==(const MacroEvent&) const = default;
};

struct Macro {
    std::string name;
    std::vector<MacroEvent> events;
    std::string repeat = "once";
    int repeat_count = 1;

    void validate() const;
    bool operator==(const Macro&) const = default;
};

std::array<ButtonBinding, kButtonCount> default_bindings();

struct Profile {
    std::string name = "Desktop";
    std::array<ButtonBinding, kButtonCount> buttons = default_bindings();
    std::array<DpiStage, kDpiStageCount> dpi_stages = {};
    int active_dpi_stage = 1;
    int polling_rate = 1000;
    int scroll_speed = 3;
    int double_click_ms = kDefaultDoubleClickMs;
    int fire_interval_ms = 80;
    LightingSettings lighting = {};
    std::vector<std::string> custom_colors = {"#ff0000", "#0077ff", "#22ff00"};
    std::string custom_color_style = "morph";
    std::string custom_color_order = "forward";
    bool custom_color_active = false;

    Profile();
    explicit Profile(std::string profile_name);

    void validate() const;
    bool operator==(const Profile&) const = default;
};

struct Configuration {
    int schema_version = 1;
    std::string device_id = "evofox_phantom_air";
    int active_profile = 0;
    std::string mouse_finish = "white";  // "white", "red", "black"
    std::string app_theme = "blue";      // "blue", "crimson", "amber", "emerald", "violet", "mono"
    std::array<Profile, kProfileCount> profiles;
    std::vector<Macro> macros;

    Configuration();
    void validate() const;
    bool operator==(const Configuration&) const = default;
};

// Built-in preset profile templates that users can apply to any profile slot.
enum class PresetKind {
    OfficialBaseline,
    Desktop,
    Fps,
    Moba,
    Work,
    HighDpi,
};

struct PresetInfo {
    PresetKind kind;
    std::string id;
    std::string title;
    std::string description;
};

const std::vector<PresetInfo>& builtin_presets();
Profile make_preset_profile(PresetKind kind);
PresetKind preset_from_string(std::string_view id);

// JSON serialization compatible with schema_version 1 profiles.json.
nlohmann::json to_json(const ButtonBinding& b);
ButtonBinding button_binding_from_json(const nlohmann::json& j);
nlohmann::json to_json(const DpiStage& s);
DpiStage dpi_stage_from_json(const nlohmann::json& j);
nlohmann::json to_json(const LightingSettings& l);
LightingSettings lighting_from_json(const nlohmann::json& j);
nlohmann::json to_json(const MacroEvent& e);
MacroEvent macro_event_from_json(const nlohmann::json& j);
nlohmann::json to_json(const Macro& m);
Macro macro_from_json(const nlohmann::json& j);
nlohmann::json to_json(const Profile& p);
Profile profile_from_json(const nlohmann::json& j);
nlohmann::json to_json(const Configuration& c);
Configuration configuration_from_json(const nlohmann::json& j);

}  // namespace phantom_air
