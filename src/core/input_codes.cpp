#include "phantom_air/input_codes.hpp"

#include <algorithm>
#include <cctype>
#include <linux/input-event-codes.h>
#include <unordered_map>

namespace phantom_air {

namespace {

struct CodeEntry {
    const char* name;
    int code;
};

#define ENTRY(x) {#x, x}

constexpr CodeEntry kCodeTable[] = {
    // Letters
    ENTRY(KEY_A), ENTRY(KEY_B), ENTRY(KEY_C), ENTRY(KEY_D), ENTRY(KEY_E),
    ENTRY(KEY_F), ENTRY(KEY_G), ENTRY(KEY_H), ENTRY(KEY_I), ENTRY(KEY_J),
    ENTRY(KEY_K), ENTRY(KEY_L), ENTRY(KEY_M), ENTRY(KEY_N), ENTRY(KEY_O),
    ENTRY(KEY_P), ENTRY(KEY_Q), ENTRY(KEY_R), ENTRY(KEY_S), ENTRY(KEY_T),
    ENTRY(KEY_U), ENTRY(KEY_V), ENTRY(KEY_W), ENTRY(KEY_X), ENTRY(KEY_Y),
    ENTRY(KEY_Z),

    // Digits
    ENTRY(KEY_0), ENTRY(KEY_1), ENTRY(KEY_2), ENTRY(KEY_3), ENTRY(KEY_4),
    ENTRY(KEY_5), ENTRY(KEY_6), ENTRY(KEY_7), ENTRY(KEY_8), ENTRY(KEY_9),

    // Function keys
    ENTRY(KEY_F1), ENTRY(KEY_F2), ENTRY(KEY_F3), ENTRY(KEY_F4), ENTRY(KEY_F5),
    ENTRY(KEY_F6), ENTRY(KEY_F7), ENTRY(KEY_F8), ENTRY(KEY_F9), ENTRY(KEY_F10),
    ENTRY(KEY_F11), ENTRY(KEY_F12), ENTRY(KEY_F13), ENTRY(KEY_F14), ENTRY(KEY_F15),
    ENTRY(KEY_F16), ENTRY(KEY_F17), ENTRY(KEY_F18), ENTRY(KEY_F19), ENTRY(KEY_F20),
    ENTRY(KEY_F21), ENTRY(KEY_F22), ENTRY(KEY_F23), ENTRY(KEY_F24),

    // Modifiers
    ENTRY(KEY_LEFTCTRL), ENTRY(KEY_RIGHTCTRL),
    ENTRY(KEY_LEFTSHIFT), ENTRY(KEY_RIGHTSHIFT),
    ENTRY(KEY_LEFTALT), ENTRY(KEY_RIGHTALT),
    ENTRY(KEY_LEFTMETA), ENTRY(KEY_RIGHTMETA),

    // Navigation & editing
    ENTRY(KEY_ESC), ENTRY(KEY_TAB), ENTRY(KEY_CAPSLOCK), ENTRY(KEY_ENTER),
    ENTRY(KEY_SPACE), ENTRY(KEY_BACKSPACE), ENTRY(KEY_INSERT), ENTRY(KEY_DELETE),
    ENTRY(KEY_HOME), ENTRY(KEY_END), ENTRY(KEY_PAGEUP), ENTRY(KEY_PAGEDOWN),
    ENTRY(KEY_UP), ENTRY(KEY_DOWN), ENTRY(KEY_LEFT), ENTRY(KEY_RIGHT),
    ENTRY(KEY_PRINT), ENTRY(KEY_SYSRQ), ENTRY(KEY_SCROLLLOCK), ENTRY(KEY_PAUSE),
    ENTRY(KEY_MENU), ENTRY(KEY_COMPOSE),

    // Punctuation
    ENTRY(KEY_MINUS), ENTRY(KEY_EQUAL), ENTRY(KEY_LEFTBRACE), ENTRY(KEY_RIGHTBRACE),
    ENTRY(KEY_BACKSLASH), ENTRY(KEY_SEMICOLON), ENTRY(KEY_APOSTROPHE),
    ENTRY(KEY_GRAVE), ENTRY(KEY_COMMA), ENTRY(KEY_DOT), ENTRY(KEY_SLASH),

    // Numpad
    ENTRY(KEY_NUMLOCK), ENTRY(KEY_KPSLASH), ENTRY(KEY_KPASTERISK),
    ENTRY(KEY_KPMINUS), ENTRY(KEY_KPPLUS), ENTRY(KEY_KPENTER), ENTRY(KEY_KPDOT),
    ENTRY(KEY_KP0), ENTRY(KEY_KP1), ENTRY(KEY_KP2), ENTRY(KEY_KP3),
    ENTRY(KEY_KP4), ENTRY(KEY_KP5), ENTRY(KEY_KP6), ENTRY(KEY_KP7),
    ENTRY(KEY_KP8), ENTRY(KEY_KP9),

    // Media & system
    ENTRY(KEY_MUTE), ENTRY(KEY_VOLUMEDOWN), ENTRY(KEY_VOLUMEUP),
    ENTRY(KEY_POWER), ENTRY(KEY_PLAYPAUSE), ENTRY(KEY_STOPCD),
    ENTRY(KEY_PREVIOUSSONG), ENTRY(KEY_NEXTSONG),
    ENTRY(KEY_PLAY), ENTRY(KEY_PAUSECD), ENTRY(KEY_CALC),
    ENTRY(KEY_WWW), ENTRY(KEY_BACK), ENTRY(KEY_FORWARD),
    ENTRY(KEY_BRIGHTNESSDOWN), ENTRY(KEY_BRIGHTNESSUP),
    ENTRY(KEY_MICMUTE), ENTRY(KEY_COPY), ENTRY(KEY_PASTE),
    ENTRY(KEY_CUT), ENTRY(KEY_UNDO), ENTRY(KEY_REDO),

    // Mouse buttons
    ENTRY(BTN_LEFT), ENTRY(BTN_RIGHT), ENTRY(BTN_MIDDLE),
    ENTRY(BTN_SIDE), ENTRY(BTN_EXTRA), ENTRY(BTN_FORWARD),
    ENTRY(BTN_BACK), ENTRY(BTN_TASK),
};

#undef ENTRY

const std::unordered_map<std::string, int>& code_lookup_map() {
    static const auto* map = []() {
        auto* m = new std::unordered_map<std::string, int>();
        for (const auto& entry : kCodeTable) {
            (*m)[entry.name] = entry.code;
        }
        // Friendly aliases
        (*m)["KEY_CTRL"] = KEY_LEFTCTRL;
        (*m)["KEY_LCTRL"] = KEY_LEFTCTRL;
        (*m)["KEY_RCTRL"] = KEY_RIGHTCTRL;
        (*m)["KEY_CONTROL"] = KEY_LEFTCTRL;
        (*m)["KEY_SHIFT"] = KEY_LEFTSHIFT;
        (*m)["KEY_LSHIFT"] = KEY_LEFTSHIFT;
        (*m)["KEY_RSHIFT"] = KEY_RIGHTSHIFT;
        (*m)["KEY_ALT"] = KEY_LEFTALT;
        (*m)["KEY_LALT"] = KEY_LEFTALT;
        (*m)["KEY_RALT"] = KEY_RIGHTALT;
        (*m)["KEY_SUPER"] = KEY_LEFTMETA;
        (*m)["KEY_WIN"] = KEY_LEFTMETA;
        (*m)["KEY_META"] = KEY_LEFTMETA;
        (*m)["KEY_RETURN"] = KEY_ENTER;
        (*m)["KEY_ESCAPE"] = KEY_ESC;
        (*m)["KEY_DEL"] = KEY_DELETE;
        (*m)["KEY_INS"] = KEY_INSERT;
        (*m)["KEY_PGUP"] = KEY_PAGEUP;
        (*m)["KEY_PGDN"] = KEY_PAGEDOWN;
        (*m)["KEY_PLAY_PAUSE"] = KEY_PLAYPAUSE;
        (*m)["KEY_NEXT"] = KEY_NEXTSONG;
        (*m)["KEY_PREV"] = KEY_PREVIOUSSONG;
        (*m)["BTN_MOUSE_LEFT"] = BTN_LEFT;
        (*m)["BTN_MOUSE_RIGHT"] = BTN_RIGHT;
        (*m)["BTN_MOUSE_MIDDLE"] = BTN_MIDDLE;
        return m;
    }();
    return *map;
}

std::string normalize_token(std::string_view raw) {
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) raw.remove_prefix(1);
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.remove_suffix(1);
    std::string out;
    out.reserve(raw.size() + 4);
    for (char c : raw) {
        if (c == '-' || c == ' ') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (out.rfind("KEY_", 0) != 0 && out.rfind("BTN_", 0) != 0) {
        out = "KEY_" + out;
    }
    return out;
}

std::vector<std::string_view> split_delimited(std::string_view s, char delim) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (start <= s.size()) {
        std::size_t pos = s.find(delim, start);
        if (pos == std::string_view::npos) {
            auto part = s.substr(start);
            if (!part.empty()) parts.push_back(part);
            break;
        }
        auto part = s.substr(start, pos - start);
        if (!part.empty()) parts.push_back(part);
        start = pos + 1;
    }
    return parts;
}

}  // namespace

std::optional<int> resolve_input_code(std::string_view name) {
    std::string norm = normalize_token(name);
    const auto& map = code_lookup_map();
    if (auto it = map.find(norm); it != map.end()) {
        return it->second;
    }
    // Check mouse button aliases if user typed "mouse_left" or "side"
    if (norm.rfind("KEY_", 0) == 0) {
        std::string btn = "BTN_" + norm.substr(4);
        if (auto it = map.find(btn); it != map.end()) {
            return it->second;
        }
    }
    return std::nullopt;
}

std::string input_code_name(int code) {
    for (const auto& entry : kCodeTable) {
        if (entry.code == code) {
            return entry.name;
        }
    }
    return "code " + std::to_string(code);
}

std::optional<ParsedKeyAction> parse_keyboard_action(std::string_view action) {
    if (action == "copy") return ParsedKeyAction{false, {KEY_LEFTCTRL, KEY_C}};
    if (action == "paste") return ParsedKeyAction{false, {KEY_LEFTCTRL, KEY_V}};
    if (action == "undo") return ParsedKeyAction{false, {KEY_LEFTCTRL, KEY_Z}};
    if (action == "redo") return ParsedKeyAction{false, {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}};
    if (action == "select_all") return ParsedKeyAction{false, {KEY_LEFTCTRL, KEY_A}};

    bool is_seq = false;
    std::string_view body = action;
    if (body.rfind("chord:", 0) == 0) {
        body.remove_prefix(6);
    } else if (body.rfind("seq:", 0) == 0) {
        body.remove_prefix(4);
        is_seq = true;
    }

    char delim = is_seq ? ',' : '+';
    auto parts = split_delimited(body, delim);
    if (parts.empty()) {
        return std::nullopt;
    }
    ParsedKeyAction parsed;
    parsed.is_sequence = is_seq;
    for (auto part : parts) {
        auto code = resolve_input_code(part);
        if (!code.has_value()) {
            return std::nullopt;
        }
        parsed.codes.push_back(*code);
    }
    return parsed;
}

const std::vector<std::string>& common_key_names() {
    static const std::vector<std::string> names = {
        "KEY_A", "KEY_B", "KEY_C", "KEY_D", "KEY_E", "KEY_F", "KEY_G", "KEY_H",
        "KEY_I", "KEY_J", "KEY_K", "KEY_L", "KEY_M", "KEY_N", "KEY_O", "KEY_P",
        "KEY_Q", "KEY_R", "KEY_S", "KEY_T", "KEY_U", "KEY_V", "KEY_W", "KEY_X",
        "KEY_Y", "KEY_Z", "KEY_0", "KEY_1", "KEY_2", "KEY_3", "KEY_4", "KEY_5",
        "KEY_6", "KEY_7", "KEY_8", "KEY_9", "KEY_F1", "KEY_F2", "KEY_F3", "KEY_F4",
        "KEY_F5", "KEY_F6", "KEY_F7", "KEY_F8", "KEY_F9", "KEY_F10", "KEY_F11", "KEY_F12",
        "KEY_LEFTCTRL", "KEY_LEFTSHIFT", "KEY_LEFTALT", "KEY_LEFTMETA",
        "KEY_SPACE", "KEY_ENTER", "KEY_TAB", "KEY_ESC", "KEY_BACKSPACE", "KEY_DELETE",
        "KEY_UP", "KEY_DOWN", "KEY_LEFT", "KEY_RIGHT", "KEY_HOME", "KEY_END",
        "KEY_PAGEUP", "KEY_PAGEDOWN", "KEY_PLAYPAUSE", "KEY_VOLUMEUP", "KEY_VOLUMEDOWN", "KEY_MUTE",
    };
    return names;
}

const std::vector<std::string>& common_mouse_button_names() {
    static const std::vector<std::string> names = {
        "BTN_LEFT", "BTN_RIGHT", "BTN_MIDDLE", "BTN_SIDE", "BTN_EXTRA",
    };
    return names;
}

}  // namespace phantom_air
