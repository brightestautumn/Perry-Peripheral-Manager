use std::collections::HashMap;
use std::sync::OnceLock;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedKeyAction {
    pub is_sequence: bool,
    pub codes: Vec<i32>,
}

const CODE_TABLE: &[(&str, i32)] = &[
    // Letters
    ("KEY_A", 30), ("KEY_B", 48), ("KEY_C", 46), ("KEY_D", 32), ("KEY_E", 18),
    ("KEY_F", 33), ("KEY_G", 34), ("KEY_H", 35), ("KEY_I", 23), ("KEY_J", 36),
    ("KEY_K", 37), ("KEY_L", 38), ("KEY_M", 50), ("KEY_N", 49), ("KEY_O", 24),
    ("KEY_P", 25), ("KEY_Q", 16), ("KEY_R", 19), ("KEY_S", 31), ("KEY_T", 20),
    ("KEY_U", 22), ("KEY_V", 47), ("KEY_W", 17), ("KEY_X", 45), ("KEY_Y", 21),
    ("KEY_Z", 44),
    // Digits
    ("KEY_0", 11), ("KEY_1", 2), ("KEY_2", 3), ("KEY_3", 4), ("KEY_4", 5),
    ("KEY_5", 6), ("KEY_6", 7), ("KEY_7", 8), ("KEY_8", 9), ("KEY_9", 10),
    // Function keys
    ("KEY_F1", 59), ("KEY_F2", 60), ("KEY_F3", 61), ("KEY_F4", 62),
    ("KEY_F5", 63), ("KEY_F6", 64), ("KEY_F7", 65), ("KEY_F8", 66),
    ("KEY_F9", 67), ("KEY_F10", 68), ("KEY_F11", 87), ("KEY_F12", 88),
    ("KEY_F13", 183), ("KEY_F14", 184), ("KEY_F15", 185), ("KEY_F16", 186),
    ("KEY_F17", 187), ("KEY_F18", 188), ("KEY_F19", 189), ("KEY_F20", 190),
    ("KEY_F21", 191), ("KEY_F22", 192), ("KEY_F23", 193), ("KEY_F24", 194),
    // Modifiers
    ("KEY_LEFTCTRL", 29), ("KEY_RIGHTCTRL", 97),
    ("KEY_LEFTSHIFT", 42), ("KEY_RIGHTSHIFT", 54),
    ("KEY_LEFTALT", 56), ("KEY_RIGHTALT", 100),
    ("KEY_LEFTMETA", 125), ("KEY_RIGHTMETA", 126),
    // Navigation & editing
    ("KEY_ESC", 1), ("KEY_TAB", 15), ("KEY_CAPSLOCK", 58), ("KEY_ENTER", 28),
    ("KEY_SPACE", 57), ("KEY_BACKSPACE", 14), ("KEY_INSERT", 110), ("KEY_DELETE", 111),
    ("KEY_HOME", 102), ("KEY_END", 107), ("KEY_PAGEUP", 104), ("KEY_PAGEDOWN", 109),
    ("KEY_UP", 103), ("KEY_DOWN", 108), ("KEY_LEFT", 105), ("KEY_RIGHT", 106),
    ("KEY_PRINT", 210), ("KEY_SYSRQ", 99), ("KEY_SCROLLLOCK", 70), ("KEY_PAUSE", 119),
    ("KEY_MENU", 139), ("KEY_COMPOSE", 127),
    // Punctuation
    ("KEY_MINUS", 12), ("KEY_EQUAL", 13), ("KEY_LEFTBRACE", 26), ("KEY_RIGHTBRACE", 27),
    ("KEY_BACKSLASH", 43), ("KEY_SEMICOLON", 39), ("KEY_APOSTROPHE", 40),
    ("KEY_GRAVE", 41), ("KEY_COMMA", 51), ("KEY_DOT", 52), ("KEY_SLASH", 53),
    // Numpad
    ("KEY_NUMLOCK", 69), ("KEY_KPSLASH", 98), ("KEY_KPASTERISK", 55),
    ("KEY_KPMINUS", 74), ("KEY_KPPLUS", 78), ("KEY_KPENTER", 96), ("KEY_KPDOT", 83),
    ("KEY_KP0", 82), ("KEY_KP1", 79), ("KEY_KP2", 80), ("KEY_KP3", 81),
    ("KEY_KP4", 75), ("KEY_KP5", 76), ("KEY_KP6", 77), ("KEY_KP7", 71),
    ("KEY_KP8", 72), ("KEY_KP9", 73),
    // Media & system
    ("KEY_MUTE", 113), ("KEY_VOLUMEDOWN", 114), ("KEY_VOLUMEUP", 115),
    ("KEY_POWER", 116), ("KEY_PLAYPAUSE", 164), ("KEY_STOPCD", 166),
    ("KEY_PREVIOUSSONG", 165), ("KEY_NEXTSONG", 163), ("KEY_PLAY", 207),
    ("KEY_PAUSECD", 201), ("KEY_CALC", 140), ("KEY_WWW", 150),
    ("KEY_BACK", 158), ("KEY_FORWARD", 159),
    ("KEY_BRIGHTNESSDOWN", 224), ("KEY_BRIGHTNESSUP", 225),
    ("KEY_MICMUTE", 248), ("KEY_COPY", 133), ("KEY_PASTE", 135),
    ("KEY_CUT", 137), ("KEY_UNDO", 131), ("KEY_REDO", 182),
    // Mouse buttons
    ("BTN_LEFT", 272), ("BTN_RIGHT", 273), ("BTN_MIDDLE", 274),
    ("BTN_SIDE", 275), ("BTN_EXTRA", 276), ("BTN_FORWARD", 277),
    ("BTN_BACK", 278), ("BTN_TASK", 279),
];

fn lookup_map() -> &'static HashMap<String, i32> {
    static MAP: OnceLock<HashMap<String, i32>> = OnceLock::new();
    MAP.get_or_init(|| {
        let mut m = HashMap::new();
        for &(name, code) in CODE_TABLE {
            m.insert(name.to_string(), code);
        }
        let aliases = [
            ("KEY_CTRL", 29), ("KEY_LCTRL", 29), ("KEY_RCTRL", 97), ("KEY_CONTROL", 29),
            ("KEY_SHIFT", 42), ("KEY_LSHIFT", 42), ("KEY_RSHIFT", 54),
            ("KEY_ALT", 56), ("KEY_LALT", 56), ("KEY_RALT", 100),
            ("KEY_SUPER", 125), ("KEY_WIN", 125), ("KEY_META", 125),
            ("KEY_RETURN", 28), ("KEY_ESCAPE", 1), ("KEY_DEL", 111), ("KEY_INS", 110),
            ("KEY_PGUP", 104), ("KEY_PGDN", 109), ("KEY_PLAY_PAUSE", 164),
            ("KEY_NEXT", 163), ("KEY_PREV", 165),
            ("BTN_MOUSE_LEFT", 272), ("BTN_MOUSE_RIGHT", 273), ("BTN_MOUSE_MIDDLE", 274),
        ];
        for (name, code) in aliases {
            m.insert(name.to_string(), code);
        }
        m
    })
}

fn normalize_token(raw: &str) -> String {
    let trimmed = raw.trim();
    let mut out = String::with_capacity(trimmed.len() + 4);
    for ch in trimmed.chars() {
        if ch == '-' || ch == ' ' {
            out.push('_');
        } else {
            out.push(ch.to_ascii_uppercase());
        }
    }
    if !out.starts_with("KEY_") && !out.starts_with("BTN_") {
        format!("KEY_{out}")
    } else {
        out
    }
}

pub fn resolve_input_code(name: &str) -> Option<i32> {
    let norm = normalize_token(name);
    let map = lookup_map();
    if let Some(&c) = map.get(&norm) {
        return Some(c);
    }
    if let Some(rest) = norm.strip_prefix("KEY_") {
        let btn = format!("BTN_{rest}");
        if let Some(&c) = map.get(&btn) {
            return Some(c);
        }
    }
    None
}

pub fn input_code_name(code: i32) -> String {
    for &(name, c) in CODE_TABLE {
        if c == code {
            return name.to_string();
        }
    }
    format!("code {code}")
}

pub fn parse_keyboard_action(action: &str) -> Option<ParsedKeyAction> {
    match action {
        "copy" => {
            return Some(ParsedKeyAction {
                is_sequence: false,
                codes: vec![29, 46],
            });
        }
        "paste" => {
            return Some(ParsedKeyAction {
                is_sequence: false,
                codes: vec![29, 47],
            });
        }
        "undo" => {
            return Some(ParsedKeyAction {
                is_sequence: false,
                codes: vec![29, 44],
            });
        }
        "redo" => {
            return Some(ParsedKeyAction {
                is_sequence: false,
                codes: vec![29, 42, 44],
            });
        }
        "select_all" => {
            return Some(ParsedKeyAction {
                is_sequence: false,
                codes: vec![29, 30],
            });
        }
        _ => {}
    }

    let (is_sequence, body) = if let Some(rest) = action.strip_prefix("chord:") {
        (false, rest)
    } else if let Some(rest) = action.strip_prefix("seq:") {
        (true, rest)
    } else {
        (false, action)
    };
    let delim = if is_sequence { ',' } else { '+' };
    let mut codes = Vec::new();
    for part in body.split(delim).filter(|p| !p.trim().is_empty()) {
        codes.push(resolve_input_code(part)?);
    }
    if codes.is_empty() {
        None
    } else {
        Some(ParsedKeyAction { is_sequence, codes })
    }
}

pub fn common_key_names() -> &'static [&'static str] {
    &[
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
    ]
}

pub fn common_mouse_button_names() -> &'static [&'static str] {
    &["BTN_LEFT", "BTN_RIGHT", "BTN_MIDDLE", "BTN_SIDE", "BTN_EXTRA"]
}
