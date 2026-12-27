// Parses `xkb_keycodes` and `xkb_symbols`; key types are approximated by Shift/AltGr levels.
#include "keymap.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>

namespace {

constexpr uint32_t kEvdevOffset = 8, kMaxKeycode = 255;

struct Named { std::string_view name; char32_t code; };

constexpr Named kNames[] = {
    {"Escape", kKeyEscape}, {"Return", kKeyReturn}, {"KP_Enter", kKeyReturn}, {"BackSpace", kKeyBackspace}, {"Tab", kKeyTab},
    {"Home", kKeyHome}, {"End", kKeyEnd}, {"Prior", kKeyPageUp}, {"Page_Up", kKeyPageUp}, {"Next", kKeyPageDown}, {"Page_Down", kKeyPageDown},
    {"Left", kKeyLeft}, {"Right", kKeyRight}, {"Up", kKeyUp}, {"Down", kKeyDown}, {"F3", kKeyF3}, {"Delete", kKeyDelete}, {"Insert", kKeyInsert},
    {"dead_grave", kKeyDeadGrave}, {"dead_acute", kKeyDeadAcute}, {"dead_circumflex", kKeyDeadCircumflex}, {"dead_tilde", kKeyDeadTilde}, {"dead_diaeresis", kKeyDeadDiaeresis},
    {"space", ' '}, {"exclam", '!'}, {"quotedbl", '"'}, {"numbersign", '#'}, {"dollar", '$'}, {"percent", '%'}, {"ampersand", '&'},
    {"apostrophe", '\''}, {"parenleft", '('}, {"parenright", ')'}, {"asterisk", '*'}, {"plus", '+'}, {"comma", ','}, {"minus", '-'},
    {"period", '.'}, {"slash", '/'}, {"colon", ':'}, {"semicolon", ';'}, {"less", '<'}, {"equal", '='}, {"greater", '>'}, {"question", '?'},
    {"at", '@'}, {"bracketleft", '['}, {"backslash", '\\'}, {"bracketright", ']'}, {"asciicircum", '^'}, {"underscore", '_'}, {"grave", '`'},
    {"braceleft", '{'}, {"bar", '|'}, {"braceright", '}'}, {"asciitilde", '~'}, {"KP_Add", '+'}, {"KP_Subtract", '-'},
    {"adiaeresis", U'ä'}, {"odiaeresis", U'ö'}, {"udiaeresis", U'ü'}, {"Adiaeresis", U'Ä'}, {"Odiaeresis", U'Ö'}, {"Udiaeresis", U'Ü'},
    {"ssharp", U'ß'}, {"eacute", U'é'}, {"egrave", U'è'}, {"agrave", U'à'}, {"ccedilla", U'ç'}, {"ntilde", U'ñ'}, {"aring", U'å'}, {"Aring", U'Å'},
    {"ae", U'æ'}, {"AE", U'Æ'}, {"oslash", U'ø'}, {"Oslash", U'Ø'}, {"EuroSign", U'€'}, {"section", U'§'}, {"degree", U'°'}, {"mu", U'µ'},
};

// Newer libxkbcommon versions serialize keysyms as numbers.
char32_t numeric_keysym_code(uint32_t keysym) {
    constexpr uint32_t kUnicodeFlag = 0x01000000, kEuro = 0x20AC, kKeypadZero = 0xFFB0;
    constexpr std::pair<uint32_t, char32_t> kFunctionKeys[] = {
        {0xFF1B, kKeyEscape}, {0xFF0D, kKeyReturn}, {0xFF8D, kKeyReturn}, {0xFF08, kKeyBackspace}, {0xFF09, kKeyTab}, {0xFF50, kKeyHome}, {0xFF57, kKeyEnd},
        {0xFF55, kKeyPageUp}, {0xFF56, kKeyPageDown}, {0xFF51, kKeyLeft}, {0xFF52, kKeyUp}, {0xFF53, kKeyRight}, {0xFF54, kKeyDown}, {0xFFC0, kKeyF3}, {0xFFAB, '+'}, {0xFFAD, '-'}, {0xFFFF, kKeyDelete}, {0xFF63, kKeyInsert}, {0xFFAA, '*'}, {0xFFAF, '/'},
        {0xFE50, kKeyDeadGrave}, {0xFE51, kKeyDeadAcute}, {0xFE52, kKeyDeadCircumflex}, {0xFE53, kKeyDeadTilde}, {0xFE57, kKeyDeadDiaeresis}};
    if ((keysym >= 0x20 && keysym < 0x7F) || (keysym >= 0xA0 && keysym < 0x100) || keysym == kEuro) return keysym;
    if (keysym > kUnicodeFlag && keysym <= kUnicodeFlag + 0x10FFFF) return keysym - kUnicodeFlag;
    if (keysym >= kKeypadZero && keysym < kKeypadZero + 10) return '0' + (keysym - kKeypadZero);
    for (const auto &[value, code] : kFunctionKeys) if (value == keysym) return code;
    return kKeyNone;
}

char32_t keysym_code(std::string_view name) {
    if (name.starts_with("0x")) {
        uint32_t keysym = 0;
        std::from_chars(name.data() + 2, name.data() + name.size(), keysym, 16);
        return numeric_keysym_code(keysym);
    }
    if (name.size() == 1) return (unsigned char)name[0];
    for (const Named &n : kNames) if (n.name == name) return n.code;
    if (name.size() >= 5 && name[0] == 'U') {
        uint32_t code = 0;
        const auto [end, error] = std::from_chars(name.data() + 1, name.data() + name.size(), code, 16);
        if (error == std::errc() && end == name.data() + name.size()) return code;
    }
    return kKeyNone;
}

class Scanner {
public:
    explicit Scanner(std::string_view text) : text_(text) {}

    // Identifiers, <KEYNAMES>, "strings" and single punctuation characters; empty at the end.
    std::string_view next() {
        while (pos_ < text_.size() && std::string_view(" \t\r\n").contains(text_[pos_])) pos_++;
        if (pos_ >= text_.size()) return {};
        const size_t start = pos_;
        const char c = text_[pos_++];
        if (c == '<' || c == '"') {
            const char closing = c == '<' ? '>' : '"';
            while (pos_ < text_.size() && text_[pos_] != closing) pos_++;
            pos_ = std::min(pos_ + 1, text_.size());
        } else if (is_word(c)) {
            while (pos_ < text_.size() && is_word(text_[pos_])) pos_++;
        }
        return text_.substr(start, pos_ - start);
    }

    void skip_past(std::string_view token) { for (auto t = next(); !t.empty() && t != token;) t = next(); }

private:
    static bool is_word(char c) { return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    std::string_view text_;
    size_t pos_ = 0;
};

} // namespace

Modifiers modifiers_from_mask(uint32_t mask) {
    return {.shift = (mask & 1) != 0, .ctrl = (mask & 4) != 0, .alt = (mask & 8) != 0, .super = (mask & 64) != 0, .caps = (mask & 2) != 0, .level3 = (mask & 128) != 0};
}

char32_t compose(char32_t dead_key, char32_t letter) {
    constexpr std::u32string_view kLetters = U"aeiouAEIOUnNcCyY ";
    constexpr std::u32string_view kComposed[] = { // one row per dead key, '.' where nothing exists
        U"àèìòùÀÈÌÒÙǹǸ....`", U"áéíóúÁÉÍÓÚńŃćĆýÝ´", U"âêîôûÂÊÎÔÛ..ĉĈŷŶ^", U"ã.ĩõũÃ.ĨÕŨñÑ....~", U"äëïöüÄËÏÖÜ....ÿŸ¨"};
    const size_t column = kLetters.find(letter);
    if (!is_dead_key(dead_key) || column == kLetters.npos) return kKeyNone;
    const char32_t composed = kComposed[dead_key - kKeyDeadGrave][column];
    return composed == '.' ? (char32_t)kKeyNone : composed;
}

void Keymap::parse(std::string_view text) {
    entries_.assign(kMaxKeycode + 1, {});
    std::unordered_map<std::string_view, uint32_t> keycodes;

    const size_t symbols_at = std::min(text.find("xkb_symbols"), text.size());
    Scanner codes(text.substr(0, std::min(text.find("xkb_types"), symbols_at)));
    for (auto t = codes.next(); !t.empty(); t = codes.next()) {
        if (t[0] != '<') continue;
        if (codes.next() != "=") continue; // aliases and indicators use other shapes
        const auto number = codes.next();
        uint32_t code = 0;
        std::from_chars(number.data(), number.data() + number.size(), code);
        if (code > 0 && code <= kMaxKeycode) keycodes[t] = code;
    }

    Scanner s(text.substr(symbols_at));
    for (auto t = s.next(); !t.empty(); t = s.next()) {
        if (t != "key") continue;
        const auto name = s.next();
        if (name.empty() || name[0] != '<') continue;
        const auto found = keycodes.find(name);
        Entry ignored, &entry = found == keycodes.end() ? ignored : entries_[found->second];
        s.next(); // {
        for (t = s.next(); !t.empty() && t != "}"; t = s.next()) {
            if (t == "type" || t == "symbols" || t == "actions" || t == "virtualMods" || t == "vmods") {
                const bool is_symbols = t == "symbols";
                t = s.next();
                if (t == "[") { s.skip_past("]"); t = s.next(); } // group index
                t = s.next();                                     // value after '='
                if (!is_symbols) {
                    if (t == "[") s.skip_past("]");
                    continue;
                }
            }
            if (t != "[") continue;
            Levels levels{};
            size_t level = 0;
            for (t = s.next(); !t.empty() && t != "]"; t = s.next()) {
                if (t == ",") level++;
                else if (level < kLevels) levels[level] = keysym_code(t);
            }
            if (entry.group_count < kGroups) entry.groups[entry.group_count++] = levels;
        }
    }
}

char32_t Keymap::lookup(uint32_t evdev_code, const Modifiers &mods, uint32_t group) const {
    const size_t code = evdev_code + kEvdevOffset;
    if (code >= entries_.size() || !entries_[code].group_count) return kKeyNone;
    const Levels &levels = entries_[code].groups[std::min(group, entries_[code].group_count - 1)];
    const bool letter = levels[0] >= 'a' && levels[0] != levels[1] && levels[0] < kKeyEscape && (levels[0] <= 'z' || levels[0] >= 0xE0);
    const bool shifted = mods.shift != (mods.caps && letter);
    const char32_t symbol = levels[(mods.level3 ? 2 : 0) + (shifted ? 1 : 0)];
    if (symbol) return symbol;
    return levels[0] >= kKeyEscape && !is_dead_key(levels[0]) ? levels[0] : kKeyNone; // Shift+Return is still Return
}
