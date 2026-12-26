// Reads LaTeX math into a tree. The nodes lie in one array; children and siblings are indices into it.
#pragma once
#include "math_tables.h"

#include <string_view>
#include <vector>

enum class MathClass : uint8_t { Ord, Op, Bin, Rel, Open, Close, Punct, Inner, None }; // decides the space between neighbours
enum class MathStyle : uint8_t { Display, DisplayCramped, Text, TextCramped, Script, ScriptCramped, ScriptScript, ScriptScriptCramped }; // as in TeX; cramped: exponents are raised less

enum class MathKind : uint8_t {
    Row,       // `first`
    Symbol,    // `cp` in `font`
    BigOp,     // `cp`, grows in displayed formulas
    Name,      // `first`: the letters, as in \sin
    Fraction,  // `first` over `second`, between `cp` and `right`
    Root,      // `first`; `second`: the index
    Scripts,   // `first` with `second` above and `third` below
    Fenced,    // `first` between `cp` and `right`, which grow with it
    Middle,    // `cp`, as high as the fences around it
    Delimiter, // `cp` in the fixed size `level`
    Accent,    // `cp` above `first`
    Overline, Underline, // `first`
    Space,     // `amount`
    Style,     // `style` for the rest of the row
};

using MathIndex = uint16_t;
constexpr MathIndex kNoMath = 0xFFFF;

struct MathNode {
    MathKind kind = MathKind::Row;
    MathClass cls = MathClass::Ord;
    MathFont font = MathFont::Main;
    MathStyle style = MathStyle::Display;
    uint8_t level = 0;
    bool limits = false;       // scripts go above and below in displayed formulas
    bool always_limits = false; // and in all others
    bool bar = false;          // Fraction
    bool own_style = false;    // Fraction: in `style` instead of that around it
    bool upright = false;      // Symbol: without the lean of slanted letters, as in text
    bool overlaps = false;     // Symbol: takes no room, like the stroke of \not
    bool in_mu = false;        // Space: `amount` is in mu, which shrink in exponents
    char16_t cp = 0, right = 0; // 0: none
    float amount = 0;
    MathIndex first = kNoMath, second = kNoMath, third = kNoMath, next = kNoMath;
};

struct MathTree {
    std::vector<MathNode> nodes; // empty if the source could not be read
    MathIndex root = kNoMath;
};

MathTree parse_math(std::string_view latex);
