// The five colour themes.
#pragma once
#include "canvas.h"

#include <array>
#include <cstdint>

enum class Role : uint8_t {
    Canvas, Sidebar, Surface, CodeBackground, Hover, Active, Text, Secondary, Muted, Accent, Selection, Match, CurrentMatch, Border, BorderStrong, Danger, CodeText, String, Number, Count
};

// The same for every theme, so that switching between them moves nothing. Logical pixels.
constexpr float kTextSize = 17, kTextColumnWidth = 760;
constexpr float kTextLineHeight = 1.8f; // times the text size

struct Theme { // colours only
    const char *name;
    std::array<Color, (size_t)Role::Count> colors;
    Color operator[](Role role) const { return colors[(size_t)role]; }
    bool dark() const { return (colors[(size_t)Role::Canvas] >> 8 & 0xFF) < 0x80; }
};

extern const std::array<Theme, 5> kThemes; // in the order of the settings; the button switches between a light and a dark one
