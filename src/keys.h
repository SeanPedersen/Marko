// Keys as the application sees them, independent of the keyboard layout and the operating system.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

// Keys without a printable character live in the Unicode private-use area.
enum Key : char32_t {
    kKeyNone = 0, kKeyEscape = 0xF0001, kKeyReturn, kKeyBackspace, kKeyTab, kKeyHome, kKeyEnd,
    kKeyPageUp, kKeyPageDown, kKeyLeft, kKeyRight, kKeyUp, kKeyDown, kKeyF3, kKeyDelete, kKeyInsert,
    kKeyDeadGrave, kKeyDeadAcute, kKeyDeadCircumflex, kKeyDeadTilde, kKeyDeadDiaeresis,
};

struct Modifiers { // on macOS `ctrl` is the Command key
    bool shift = false, ctrl = false, alt = false, super = false, caps = false, level3 = false;
};

struct KeyPress { char32_t key = kKeyNone; Modifiers mods; };
KeyPress usual_clipboard_key(KeyPress press); // Ctrl+C, X and V for Ctrl+Insert, Shift+Delete and Shift+Insert, which older programs taught

std::string shortcut_label(std::string_view text); // names the keys in a text such as "Find  Ctrl+F" as this system does
