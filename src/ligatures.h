// Glyphs that replace several others, from a font's "GSUB" table. Used for emoji made of several characters, such as flags.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

struct Ligature {
    uint16_t glyph = 0;
    size_t length = 0; // how many of the glyphs it replaces, 0 if there is none
};

// The longest ligature that `glyphs` starts with. `table` is where the GSUB table starts in `file`.
Ligature find_ligature(std::span<const uint8_t> file, size_t table, std::span<const uint16_t> glyphs);
