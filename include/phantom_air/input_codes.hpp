#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phantom_air {

// Resolve a Linux input key/button name (e.g. "A", "KEY_A", "CTRL",
// "KEY_LEFTCTRL", "BTN_LEFT", "PLAYPAUSE") into its <linux/input-event-codes.h> code.
std::optional<int> resolve_input_code(std::string_view name);

// Format a Linux input code back into its canonical KEY_*/BTN_* name.
std::string input_code_name(int code);

// Parse a chord or sequence specification such as:
// - "copy" / "paste" / "undo" / "redo" / "select_all"
// - "chord:LEFTCTRL+LEFTSHIFT+T" or "Ctrl+Shift+T"
// - "seq:A,B,ENTER"
struct ParsedKeyAction {
    bool is_sequence = false;  // false = simultaneous chord; true = sequential taps
    std::vector<int> codes;
};

std::optional<ParsedKeyAction> parse_keyboard_action(std::string_view action);

// Return sorted list of common human-friendly key names for UI dropdowns/autocomplete.
const std::vector<std::string>& common_key_names();
const std::vector<std::string>& common_mouse_button_names();

}  // namespace phantom_air
