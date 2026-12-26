// LaTeX math set by TeX's rules, as KaTeX does it. The result is a flat list of letters and bars, independent of the size it is drawn in.
#pragma once
#include "math_tables.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// In units of the text size. The origin is the left end of the baseline; y grows downwards.
struct MathGlyph { char16_t cp = 0; MathFont font = MathFont::Main; float x = 0, y = 0, size = 1; uint32_t color = 0; }; // color: 0xFFRRGGBB, or 0 for that of the text
struct MathBar { float x = 0, y = 0, width = 0, height = 0; uint32_t color = 0; };
struct MathLine { float x0 = 0, y0 = 0, x1 = 0, y1 = 0, thickness = 0; uint32_t color = 0; };

struct Formula {
    std::vector<MathGlyph> glyphs;
    std::vector<MathBar> bars; // drawn first, as some are backgrounds
    std::vector<MathLine> lines;
    float width = 0, height = 0, depth = 0; // height above and depth below the baseline
    bool display = false;                   // stands on a line of its own
    std::string source;                     // as written, with its dollar signs; set by the Markdown parser
};

std::optional<Formula> set_math(std::string_view latex, bool display); // empty if it contains anything that is not supported
