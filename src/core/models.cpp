#include "phantom_air/models.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <unordered_map>

namespace phantom_air {

namespace {

bool is_valid_hex_color(std::string_view color) {
    if (color.size() != 7 || color[0] != '#') {
        return false;
    }
    for (std::size_t i = 1; i < 7; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(color[i]))) {
            return false;
        }
    }
    return true;
}

std::optional<int> parse_strict_int(std::string_view text) {
    // Match Python's int(text) behavior: trim outer whitespace, optional sign, digits.
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return std::nullopt;
    }
    int value = 0;
    const char* begin = text.data();
    const char* end = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

std::string_view to_string(ActionKind kind) {
    switch (kind) {
        case ActionKind::Mouse: return "mouse";
        case ActionKind::Dpi: return "dpi";
        case ActionKind::Profile: return "profile";
        case ActionKind::Lighting: return "lighting";
        case ActionKind::Keyboard: return "keyboard";
        case ActionKind::Media: return "media";
        case ActionKind::Macro: return "macro";
        case ActionKind::Disabled: return "disabled";
    }
    return "disabled";
}

ActionKind action_kind_from_string(std::string_view text) {
    if (text == "mouse") return ActionKind::Mouse;
    if (text == "dpi") return ActionKind::Dpi;
    if (text == "profile") return ActionKind::Profile;
    if (text == "lighting") return ActionKind::Lighting;
    if (text == "keyboard") return ActionKind::Keyboard;
    if (text == "media") return ActionKind::Media;
    if (text == "macro") return ActionKind::Macro;
    if (text == "disabled") return ActionKind::Disabled;
    throw ValidationError("Unsupported action kind: " + std::string(text));
}

void DpiStage::validate() const {
    if (std::find(kSupportedDpi.begin(), kSupportedDpi.end(), value) == kSupportedDpi.end()) {
        throw ValidationError("Unsupported DPI value: " + std::to_string(value));
    }
    if (!is_valid_hex_color(color)) {
        throw ValidationError("Invalid color: " + color);
    }
}

const std::vector<LightingMode>& all_lighting_modes() {
    static const std::vector<LightingMode> modes = {
        LightingMode::DpiBreathing,
        LightingMode::CycleBreathing,
        LightingMode::DpiStatic,
        LightingMode::SingleStatic,
        LightingMode::FlowingWater,
        LightingMode::MonoWater,
        LightingMode::Comet,
        LightingMode::Neon,
        LightingMode::Ambilight,
        LightingMode::Flicker,
        LightingMode::StarTrek,
        LightingMode::Ripple,
        LightingMode::Enraptured,
        LightingMode::Reactive,
        LightingMode::SingleBreathing,
        LightingMode::CycleColor,
        LightingMode::Off,
    };
    return modes;
}

std::string_view to_string(LightingMode mode) {
    switch (mode) {
        case LightingMode::DpiBreathing: return "dpi_breathing";
        case LightingMode::CycleBreathing: return "cycle_breathing";
        case LightingMode::DpiStatic: return "dpi_static";
        case LightingMode::SingleStatic: return "single_static";
        case LightingMode::FlowingWater: return "flowing_water";
        case LightingMode::MonoWater: return "mono_water";
        case LightingMode::Comet: return "comet";
        case LightingMode::Neon: return "neon";
        case LightingMode::Ambilight: return "ambilight";
        case LightingMode::Flicker: return "flicker";
        case LightingMode::StarTrek: return "star_trek";
        case LightingMode::Ripple: return "ripple";
        case LightingMode::Enraptured: return "enraptured";
        case LightingMode::Reactive: return "reactive";
        case LightingMode::SingleBreathing: return "single_breathing";
        case LightingMode::CycleColor: return "cycle_color";
        case LightingMode::Off: return "off";
    }
    return "cycle_color";
}

std::string_view lighting_label(LightingMode mode) {
    switch (mode) {
        case LightingMode::DpiBreathing: return "DPI breathing";
        case LightingMode::CycleBreathing: return "Cycle breathing";
        case LightingMode::DpiStatic: return "DPI color · static";
        case LightingMode::SingleStatic: return "Static color";
        case LightingMode::FlowingWater: return "Flowing water";
        case LightingMode::MonoWater: return "Mono water";
        case LightingMode::Comet: return "Comet streak";
        case LightingMode::Neon: return "Neon spectrum";
        case LightingMode::Ambilight: return "Ambilight";
        case LightingMode::Flicker: return "Flicker";
        case LightingMode::StarTrek: return "Star trek";
        case LightingMode::Ripple: return "Ripple";
        case LightingMode::Enraptured: return "Enraptured";
        case LightingMode::Reactive: return "Button response";
        case LightingMode::SingleBreathing: return "Single-color breathing";
        case LightingMode::CycleColor: return "Cycle color";
        case LightingMode::Off: return "Off";
    }
    return "Cycle color";
}

LightingMode lighting_mode_from_string(std::string_view text) {
    for (LightingMode mode : all_lighting_modes()) {
        if (to_string(mode) == text) {
            return mode;
        }
    }
    throw ValidationError("Unsupported lighting mode: " + std::string(text));
}

void LightingSettings::validate() const {
    if (brightness < 0 || brightness > 7) {
        throw ValidationError("Brightness must be from 0 to 7");
    }
    if (speed < 0 || speed > 5) {
        throw ValidationError("Speed must be from 0 to 5");
    }
    if (direction < 0 || direction > 3) {
        throw ValidationError("Direction must be from 0 to 3");
    }
    if (!is_valid_hex_color(color)) {
        throw ValidationError("Color must be #RRGGBB");
    }
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        if (!is_valid_hex_color(user_colors[i])) {
            throw ValidationError("Palette color " + std::to_string(i + 1) + " must be #RRGGBB");
        }
    }
    if (user_color_mask == 0 || user_color_mask > 0x7F) {
        throw ValidationError("User color mask must enable between 1 and 7 slots (1..127)");
    }
    if (react_button_mask > 0x3F ||
        (mode == LightingMode::Reactive && react_button_mask == 0)) {
        throw ValidationError("Button response mask must enable between 1 and 6 buttons (1..63)");
    }
}

void MacroEvent::validate() const {
    static const std::array<std::string_view, 7> valid_kinds = {
        "key_down", "key_up", "mouse_down", "mouse_up", "delay", "move", "wheel",
    };
    if (std::find(valid_kinds.begin(), valid_kinds.end(), kind) == valid_kinds.end()) {
        throw ValidationError("Unsupported macro event: " + kind);
    }
    if (delay_ms < 0 || delay_ms > 60000) {
        throw ValidationError("Macro delay must be from 0 to 60000 ms");
    }
    if (kind == "key_down" || kind == "key_up" || kind == "mouse_down" || kind == "mouse_up") {
        bool has_non_ws = std::any_of(value.begin(), value.end(), [](unsigned char ch) {
            return !std::isspace(ch);
        });
        if (!has_non_ws) {
            throw ValidationError("Key and mouse events require a Linux input key name");
        }
    } else if (kind == "delay" || kind == "wheel") {
        auto numeric = parse_strict_int(value);
        if (!numeric.has_value()) {
            throw ValidationError(kind + " requires an integer");
        }
        if (kind == "delay" && (*numeric < 0 || *numeric > 60000)) {
            throw ValidationError("Macro delay event must be from 0 to 60000 ms");
        }
    } else if (kind == "move") {
        auto comma = value.find(',');
        if (comma == std::string::npos) {
            throw ValidationError("Pointer movement must use X,Y integer notation");
        }
        auto x = parse_strict_int(std::string_view(value).substr(0, comma));
        auto y = parse_strict_int(std::string_view(value).substr(comma + 1));
        if (!x.has_value() || !y.has_value()) {
            throw ValidationError("Pointer movement must use X,Y integer notation");
        }
    }
}

void Macro::validate() const {
    bool has_non_ws = std::any_of(name.begin(), name.end(), [](unsigned char ch) {
        return !std::isspace(ch);
    });
    if (!has_non_ws) {
        throw ValidationError("Macro name cannot be empty");
    }
    if (repeat != "once" && repeat != "while_pressed" && repeat != "toggle" && repeat != "count") {
        throw ValidationError("Unsupported repeat mode: " + repeat);
    }
    if (repeat_count < 1 || repeat_count > 255) {
        throw ValidationError("Repeat count must be from 1 to 255");
    }
    for (const auto& ev : events) {
        ev.validate();
    }
}

std::array<ButtonBinding, kButtonCount> default_bindings() {
    return {{
        {ActionKind::Mouse, "left", "Left click"},
        {ActionKind::Mouse, "right", "Right click"},
        {ActionKind::Mouse, "middle", "Middle click"},
        {ActionKind::Mouse, "back", "Back"},
        {ActionKind::Mouse, "forward", "Forward"},
        {ActionKind::Dpi, "cycle_up", "DPI cycle"},
    }};
}

Profile::Profile() : Profile("Desktop") {}

Profile::Profile(std::string profile_name) : name(std::move(profile_name)) {
    buttons = default_bindings();
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        dpi_stages[i] = DpiStage{true, kDefaultDpi[i], std::string(kDefaultDpiColors[i])};
    }
}

void Profile::validate() const {
    bool any_enabled = false;
    for (const auto& stage : dpi_stages) {
        stage.validate();
        if (stage.enabled) {
            any_enabled = true;
        }
    }
    if (!any_enabled) {
        throw ValidationError("At least one DPI stage must be enabled");
    }
    if (active_dpi_stage < 0 || active_dpi_stage >= static_cast<int>(kDpiStageCount)) {
        throw ValidationError("Invalid active DPI stage");
    }
    if (!dpi_stages[static_cast<std::size_t>(active_dpi_stage)].enabled) {
        throw ValidationError("The active DPI stage must be enabled");
    }
    if (std::find(kPollingRates.begin(), kPollingRates.end(), polling_rate) == kPollingRates.end()) {
        throw ValidationError("Unsupported polling rate");
    }
    if (scroll_speed < 1 || scroll_speed > 10) {
        throw ValidationError("Scroll speed must be from 1 to 10");
    }
    if (double_click_ms < kDoubleClickMinMs || double_click_ms > kDoubleClickMaxMs) {
        throw ValidationError("Double-click interval must be from " +
                              std::to_string(kDoubleClickMinMs) + " to " +
                              std::to_string(kDoubleClickMaxMs) + " ms");
    }
    if (fire_interval_ms < 10 || fire_interval_ms > 1000) {
        throw ValidationError("Fire interval must be from 10 to 1000 ms");
    }
    for (const auto& c : custom_colors) {
        if (!is_valid_hex_color(c)) {
            throw ValidationError("Invalid custom sequence color: " + c);
        }
    }
    if (custom_color_style != "morph" && custom_color_style != "step" &&
        custom_color_style != "pulse") {
        throw ValidationError("Unsupported custom color sequence style: " + custom_color_style);
    }
    if (custom_color_order != "forward" && custom_color_order != "reverse" &&
        custom_color_order != "pingpong" && custom_color_order != "lr_split") {
        throw ValidationError("Unsupported custom color order: " + custom_color_order);
    }
    lighting.validate();
}

Configuration::Configuration()
    : profiles{{Profile("Desktop"), Profile("FPS"), Profile("MOBA"), Profile("Work")}} {}

void Configuration::validate() const {
    if (schema_version != 1) {
        throw ValidationError("Unsupported configuration schema: " + std::to_string(schema_version));
    }
    if (active_profile < 0 || active_profile >= static_cast<int>(kProfileCount)) {
        throw ValidationError("Invalid active profile");
    }
    if (mouse_finish != "white" && mouse_finish != "red" && mouse_finish != "black") {
        throw ValidationError("Unsupported mouse colorway: " + mouse_finish);
    }
    if (app_theme != "blue" && app_theme != "crimson" && app_theme != "amber" &&
        app_theme != "emerald" && app_theme != "violet" && app_theme != "mono") {
        throw ValidationError("Unsupported app theme: " + app_theme);
    }
    if (macros.size() > kMacroLimit) {
        throw ValidationError("At most " + std::to_string(kMacroLimit) + " macros are supported");
    }
    for (const auto& p : profiles) {
        p.validate();
    }
    for (const auto& m : macros) {
        m.validate();
    }
}

const std::vector<PresetInfo>& builtin_presets() {
    static const std::vector<PresetInfo> presets = {
        {PresetKind::OfficialBaseline, "baseline", "Official Factory Baseline",
         "Identity buttons, 6 stages (600–12800 DPI), Stage 2 (1200 DPI), 1000 Hz, direct onboard control"},
        {PresetKind::Desktop, "desktop", "Desktop Balanced",
         "Everyday profile with 600–12800 DPI stages, 3x scroll speed, and Cycle Color RGB"},
        {PresetKind::Fps, "fps", "FPS Precision",
         "Low-sensitivity 400–3200 DPI ladder, 800 DPI active, Back mapped to Precision Hold, DPI static color"},
        {PresetKind::Moba, "moba", "MOBA / Arena",
         "Responsive 800–4800 DPI ladder, 1600 DPI active, 1000 Hz polling, Flowing Water RGB"},
        {PresetKind::Work, "work", "Work / Productivity",
         "800–4000 DPI, 500 Hz polling, 4x scroll speed, Back=Copy, Forward=Paste"},
        {PresetKind::HighDpi, "high_dpi", "High-DPI Speed (800–12800)",
         "Wide 800, 1600, 3200, 6400, 9600, 12800 DPI stages with Neon Spectrum RGB"},
    };
    return presets;
}

Profile make_preset_profile(PresetKind kind) {
    Profile p;
    switch (kind) {
        case PresetKind::OfficialBaseline:
            p = Profile("Baseline");
            p.scroll_speed = 1;
            p.double_click_ms = kDefaultDoubleClickMs;
            p.lighting.mode = LightingMode::Ambilight;
            p.lighting.speed = 2;
            p.lighting.brightness = 7;
            p.lighting.symmetry = true;
            break;
        case PresetKind::Desktop:
            p = Profile("Desktop");
            p.scroll_speed = 3;
            p.double_click_ms = kDefaultDoubleClickMs;
            p.lighting.mode = LightingMode::CycleBreathing;
            break;
        case PresetKind::Fps: {
            p = Profile("FPS");
            constexpr std::array<int, 6> dpis = {400, 800, 1200, 1600, 2400, 3200};
            for (std::size_t i = 0; i < kDpiStageCount; ++i) {
                p.dpi_stages[i].value = dpis[i];
                p.dpi_stages[i].enabled = true;
            }
            p.active_dpi_stage = 1;
            p.polling_rate = 1000;
            p.scroll_speed = 1;
            p.double_click_ms = kDefaultDoubleClickMs;
            p.buttons[3] = {ActionKind::Dpi, "precision", "Precision hold"};
            p.lighting.mode = LightingMode::DpiStatic;
            p.lighting.brightness = 6;
            break;
        }
        case PresetKind::Moba: {
            p = Profile("MOBA");
            constexpr std::array<int, 6> dpis = {800, 1200, 1600, 2400, 3200, 4800};
            for (std::size_t i = 0; i < kDpiStageCount; ++i) {
                p.dpi_stages[i].value = dpis[i];
                p.dpi_stages[i].enabled = true;
            }
            p.active_dpi_stage = 2;
            p.polling_rate = 1000;
            p.scroll_speed = 2;
            p.double_click_ms = kDefaultDoubleClickMs;
            p.lighting.mode = LightingMode::FlowingWater;
            break;
        }
        case PresetKind::Work: {
            p = Profile("Work");
            constexpr std::array<int, 6> dpis = {800, 1200, 1600, 2400, 3200, 4000};
            for (std::size_t i = 0; i < kDpiStageCount; ++i) {
                p.dpi_stages[i].value = dpis[i];
                p.dpi_stages[i].enabled = true;
            }
            p.active_dpi_stage = 1;
            p.polling_rate = 500;
            p.scroll_speed = 4;
            p.double_click_ms = kDefaultDoubleClickMs;
            p.buttons[3] = {ActionKind::Keyboard, "copy", "Copy"};
            p.buttons[4] = {ActionKind::Keyboard, "paste", "Paste"};
            p.lighting.mode = LightingMode::CycleBreathing;
            p.lighting.user_colors[0] = "#0077ff";
            p.lighting.user_color_mask = 0x01;
            p.lighting.color = "#0077ff";
            break;
        }
        case PresetKind::HighDpi: {
            p = Profile("High DPI");
            constexpr std::array<int, 6> dpis = {800, 1600, 3200, 6400, 9600, 12800};
            for (std::size_t i = 0; i < kDpiStageCount; ++i) {
                p.dpi_stages[i].value = dpis[i];
                p.dpi_stages[i].enabled = true;
            }
            p.active_dpi_stage = 3;
            p.polling_rate = 1000;
            p.scroll_speed = 2;
            p.double_click_ms = kDefaultDoubleClickMs;
            p.lighting.mode = LightingMode::Neon;
            break;
        }
    }
    p.validate();
    return p;
}

PresetKind preset_from_string(std::string_view id) {
    for (const auto& info : builtin_presets()) {
        if (info.id == id) {
            return info.kind;
        }
    }
    throw ValidationError("Unknown preset profile: " + std::string(id));
}

nlohmann::json to_json(const ButtonBinding& b) {
    return nlohmann::json{
        {"kind", to_string(b.kind)},
        {"action", b.action},
        {"label", b.label},
    };
}

ButtonBinding button_binding_from_json(const nlohmann::json& j) {
    return ButtonBinding{
        action_kind_from_string(j.at("kind").get<std::string>()),
        j.at("action").get<std::string>(),
        j.at("label").get<std::string>(),
    };
}

nlohmann::json to_json(const DpiStage& s) {
    return nlohmann::json{
        {"enabled", s.enabled},
        {"value", s.value},
        {"color", s.color},
    };
}

DpiStage dpi_stage_from_json(const nlohmann::json& j) {
    return DpiStage{
        j.at("enabled").get<bool>(),
        j.at("value").get<int>(),
        j.at("color").get<std::string>(),
    };
}

nlohmann::json to_json(const LightingSettings& l) {
    return nlohmann::json{
        {"mode", to_string(l.mode)},
        {"color", l.color},
        {"brightness", l.brightness},
        {"speed", l.speed},
        {"direction", l.direction},
        {"symmetry", l.symmetry},
        {"user_colors", l.user_colors},
        {"user_color_mask", static_cast<int>(l.user_color_mask)},
        {"react_button_mask", static_cast<int>(l.react_button_mask)},
    };
}

LightingSettings lighting_from_json(const nlohmann::json& j) {
    LightingSettings l;
    l.mode = lighting_mode_from_string(j.at("mode").get<std::string>());
    l.color = j.at("color").get<std::string>();
    l.brightness = j.at("brightness").get<int>();
    l.speed = j.at("speed").get<int>();
    l.direction = j.value("direction", 0);
    l.symmetry = j.value("symmetry", false);
    if (j.contains("user_colors") && j["user_colors"].is_array()) {
        std::size_t n = std::min(kUserColorCount, j["user_colors"].size());
        for (std::size_t i = 0; i < n; ++i) {
            if (j["user_colors"][i].is_string()) {
                l.user_colors[i] = j["user_colors"][i].get<std::string>();
            }
        }
    }
    if (j.contains("user_color_mask")) {
        int raw_mask = j["user_color_mask"].get<int>();
        l.user_color_mask = (raw_mask >= 0 && raw_mask <= 0xFF)
                                ? static_cast<std::uint8_t>(raw_mask & 0x7F)
                                : 0;
    }
    if (j.contains("react_button_mask")) {
        int raw_react = j["react_button_mask"].get<int>();
        l.react_button_mask = (raw_react >= 0 && raw_react <= 0x3F)
                                  ? static_cast<std::uint8_t>(raw_react)
                                  : kDefaultReactButtonMask;
    }
    return l;
}

nlohmann::json to_json(const MacroEvent& e) {
    return nlohmann::json{
        {"kind", e.kind},
        {"value", e.value},
        {"delay_ms", e.delay_ms},
    };
}

MacroEvent macro_event_from_json(const nlohmann::json& j) {
    MacroEvent e;
    e.kind = j.at("kind").get<std::string>();
    e.value = j.at("value").get<std::string>();
    e.delay_ms = j.value("delay_ms", 20);
    return e;
}

nlohmann::json to_json(const Macro& m) {
    nlohmann::json events = nlohmann::json::array();
    for (const auto& ev : m.events) {
        events.push_back(to_json(ev));
    }
    return nlohmann::json{
        {"name", m.name},
        {"events", events},
        {"repeat", m.repeat},
        {"repeat_count", m.repeat_count},
    };
}

Macro macro_from_json(const nlohmann::json& j) {
    Macro m;
    m.name = j.at("name").get<std::string>();
    if (j.contains("events") && j["events"].is_array()) {
        for (const auto& item : j["events"]) {
            m.events.push_back(macro_event_from_json(item));
        }
    }
    m.repeat = j.value("repeat", std::string("once"));
    m.repeat_count = j.value("repeat_count", 1);
    return m;
}

nlohmann::json to_json(const Profile& p) {
    nlohmann::json buttons = nlohmann::json::array();
    for (const auto& b : p.buttons) {
        buttons.push_back(to_json(b));
    }
    nlohmann::json stages = nlohmann::json::array();
    for (const auto& s : p.dpi_stages) {
        stages.push_back(to_json(s));
    }
    return nlohmann::json{
        {"name", p.name},
        {"buttons", buttons},
        {"dpi_stages", stages},
        {"active_dpi_stage", p.active_dpi_stage},
        {"polling_rate", p.polling_rate},
        {"scroll_speed", p.scroll_speed},
        {"double_click_ms", p.double_click_ms},
        {"fire_interval_ms", p.fire_interval_ms},
        {"lighting", to_json(p.lighting)},
        {"custom_colors", p.custom_colors},
        {"custom_color_style", p.custom_color_style},
        {"custom_color_order", p.custom_color_order},
        {"custom_color_active", p.custom_color_active},
    };
}

Profile profile_from_json(const nlohmann::json& j) {
    Profile p;
    p.name = j.at("name").get<std::string>();
    const auto& btns = j.at("buttons");
    if (!btns.is_array() || btns.size() != kButtonCount) {
        throw ValidationError("A Phantom Air profile must have six button bindings");
    }
    for (std::size_t i = 0; i < kButtonCount; ++i) {
        p.buttons[i] = button_binding_from_json(btns.at(i));
    }
    const auto& stgs = j.at("dpi_stages");
    if (!stgs.is_array() || stgs.size() != kDpiStageCount) {
        throw ValidationError("A Phantom Air profile must have six DPI stages");
    }
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        p.dpi_stages[i] = dpi_stage_from_json(stgs.at(i));
    }
    p.active_dpi_stage = j.value("active_dpi_stage", 1);
    p.polling_rate = j.value("polling_rate", 1000);
    p.scroll_speed = j.value("scroll_speed", 3);
    p.double_click_ms = j.value("double_click_ms", kDefaultDoubleClickMs);
    p.fire_interval_ms = j.value("fire_interval_ms", 80);
    p.lighting = lighting_from_json(j.at("lighting"));
    if (j.contains("custom_colors") && j["custom_colors"].is_array()) {
        std::vector<std::string> cols;
        for (const auto& item : j["custom_colors"]) {
            if (item.is_string()) cols.push_back(item.get<std::string>());
        }
        if (!cols.empty()) p.custom_colors = std::move(cols);
    }
    p.custom_color_style = j.value("custom_color_style", std::string("morph"));
    p.custom_color_order = j.value("custom_color_order", std::string("forward"));
    p.custom_color_active = j.value("custom_color_active", false);

    if (p.active_dpi_stage >= 0 && p.active_dpi_stage < static_cast<int>(kDpiStageCount) &&
        !p.dpi_stages[static_cast<std::size_t>(p.active_dpi_stage)].enabled) {
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            if (p.dpi_stages[i].enabled) {
                p.active_dpi_stage = static_cast<int>(i);
                break;
            }
        }
    }
    return p;
}

nlohmann::json to_json(const Configuration& c) {
    nlohmann::json profs = nlohmann::json::array();
    for (const auto& p : c.profiles) {
        profs.push_back(to_json(p));
    }
    nlohmann::json macros = nlohmann::json::array();
    for (const auto& m : c.macros) {
        macros.push_back(to_json(m));
    }
    return nlohmann::json{
        {"schema_version", c.schema_version},
        {"device_id", c.device_id},
        {"active_profile", c.active_profile},
        {"mouse_finish", c.mouse_finish},
        {"app_theme", c.app_theme},
        {"profiles", profs},
        {"macros", macros},
    };
}

Configuration configuration_from_json(const nlohmann::json& j) {
    Configuration c;
    c.schema_version = j.value("schema_version", 1);
    c.device_id = j.value("device_id", std::string("evofox_phantom_air"));
    c.active_profile = j.value("active_profile", 0);
    c.mouse_finish = j.value("mouse_finish", std::string("white"));
    c.app_theme = j.value("app_theme", std::string("blue"));
    const auto& profs = j.at("profiles");
    if (!profs.is_array() || profs.size() != kProfileCount) {
        throw ValidationError("Phantom Air Control uses exactly four Linux profiles");
    }
    for (std::size_t i = 0; i < kProfileCount; ++i) {
        c.profiles[i] = profile_from_json(profs.at(i));
    }
    if (j.contains("macros") && j["macros"].is_array()) {
        for (const auto& item : j["macros"]) {
            c.macros.push_back(macro_from_json(item));
        }
    }
    c.validate();
    return c;
}

}  // namespace phantom_air
