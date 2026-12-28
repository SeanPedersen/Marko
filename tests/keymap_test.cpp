// Checks the keymap reader (German layout) against named (`xkbcli compile-keymap --layout de`) and numeric (keymap_numeric.txt) input on stdin.
#include "../src/platform/linux/keymap.h"

#include <cstdio>
#include <iterator>
#include <string>

int main() {
    std::string text;
    for (int c; (c = getchar()) != EOF;) text += (char)c;
    Keymap keymap;
    keymap.parse(text);
    struct Case { const char *name; uint32_t code; Modifiers mods; char32_t expected; };
    const Case cases[] = {
        {"f", 33, {}, 'f'}, {"F", 33, {.shift = true}, 'F'}, {"caps f", 33, {.caps = true}, 'F'}, {"z on y key", 21, {}, 'z'}, {"udiaeresis", 26, {}, U'ü'},
        {"Udiaeresis", 26, {.shift = true}, U'Ü'}, {"at via AltGr", 16, {.level3 = true}, '@'}, {"plus", 27, {}, '+'}, {"slash", 8, {.shift = true}, '/'}, {"escape", 1, {}, kKeyEscape},
        {"shift return", 28, {.shift = true}, kKeyReturn}, {"home", 102, {}, kKeyHome}, {"end", 107, {}, kKeyEnd}, {"page down", 109, {}, kKeyPageDown}, {"F3", 61, {}, kKeyF3}, {"space", 57, {}, ' '}, {"zero", 11, {}, '0'}};
    int failures = 0;
    for (const Case &c : cases) {
        const char32_t got = keymap.lookup(c.code, c.mods, 0);
        if (got != c.expected) { failures++; printf("FAIL %s: got U+%04X, expected U+%04X\n", c.name, (unsigned)got, (unsigned)c.expected); }
    }
    printf("keymap: %zu of %zu passed\n", std::size(cases) - failures, std::size(cases));
    return failures != 0;
}
