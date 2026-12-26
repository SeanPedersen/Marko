// The five colour themes.
#pragma once
#include "canvas.h"

#include <array>
#include <cstdint>

enum class Role : uint8_t {
    Canvas, Sidebar, Surface, CodeBackground, Hover, Active, Text, Secondary, Muted, Accent, Selection, Match, CurrentMatch, Border, BorderStrong, Danger, CodeText, String, Number, Count
};

struct Theme {
    const char *name;
    float text_size, line_height, column_width; // logical pixels; line_height is a multiple of text_size
    std::array<Color, (size_t)Role::Count> colors;
    Color operator[](Role role) const { return colors[(size_t)role]; }
    bool dark() const { return (colors[(size_t)Role::Canvas] >> 8 & 0xFF) < 0x80; }
};

extern const std::array<Theme, 5> kThemes; // in the order of the settings; the button switches between a light and a dark one
