// Characters that a font stores as PNG pictures: in an "sbix" table, as Apple's emoji font does, or in "CBLC" and "CBDT" tables, as Noto Color Emoji does.
#pragma once
#include "canvas.h"

#include <cstddef>
#include <cstdint>
#include <span>

struct PictureGlyph {
    std::span<const uint8_t> png; // empty if the font has no picture for the glyph
    Rect box;                     // in units of the text size, from the pen position on the baseline; y grows downwards
};

struct PictureTables { // where they start in the file, 0 if missing
    size_t sbix = 0, cblc = 0, cbdt = 0;
    bool any() const { return sbix || (cblc && cbdt); }
};

// Picks the smallest picture that is sharp at `size` pixels, or the largest there is.
PictureGlyph find_picture_glyph(std::span<const uint8_t> file, const PictureTables &tables, uint32_t glyph, uint32_t glyph_count, float size);
