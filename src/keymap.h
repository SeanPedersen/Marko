// Minimal reader for the resolved XKB keymap text a Wayland compositor sends.
#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

// Keys without a printable character live in the Unicode private-use area.
enum Key : char32_t {
    kKeyNone = 0, kKeyEscape = 0xF0001, kKeyReturn, kKeyBackspace, kKeyTab, kKeyHome, kKeyEnd,
    kKeyPageUp, kKeyPageDown, kKeyLeft, kKeyRight, kKeyUp, kKeyDown, kKeyF3, kKeyDelete,
    kKeyDeadGrave, kKeyDeadAcute, kKeyDeadCircumflex, kKeyDeadTilde, kKeyDeadDiaeresis,
};

struct Modifiers {
    bool shift = false, ctrl = false, alt = false, super = false, caps = false, level3 = false;
    static Modifiers from_mask(uint32_t mask);
};

inline bool is_dead_key(char32_t key) { return key >= kKeyDeadGrave && key <= kKeyDeadDiaeresis; }
char32_t compose(char32_t dead_key, char32_t letter); // kKeyNone if they do not combine

class Keymap {
public:
    void parse(std::string_view text);
    char32_t lookup(uint32_t evdev_code, const Modifiers &mods, uint32_t group) const;

private:
    static constexpr size_t kLevels = 4, kGroups = 4;
    using Levels = std::array<char32_t, kLevels>;
    struct Entry { std::array<Levels, kGroups> groups{}; uint32_t group_count = 0; };
    std::vector<Entry> entries_; // indexed by XKB keycode
};
