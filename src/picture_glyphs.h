// Characters that a font stores as PNG pictures in an "sbix" table, as Apple's emoji font does.
#pragma once
#include "canvas.h"

#include <cstddef>
#include <cstdint>
#include <span>

struct PictureGlyph {
    std::span<const uint8_t> png; // empty if the font has no picture for the glyph
    Rect box;                     // in units of the text size, from the pen position on the baseline; y grows downwards
};

// `table` is where the sbix table starts in `file`. Picks the smallest picture that is sharp at `size` pixels, or the largest there is.
PictureGlyph find_picture_glyph(std::span<const uint8_t> file, size_t table, uint32_t glyph, uint32_t glyph_count, float size);
