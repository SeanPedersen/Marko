// Reads LaTeX math into a tree. The nodes lie in one array; children and siblings are indices into it.
#pragma once
#include "math_tables.h"

#include <string>
#include <string_view>
#include <vector>

enum class MathClass : uint8_t { Ord, Op, Bin, Rel, Open, Close, Punct, Inner, None }; // decides the space between neighbours
enum class MathStyle : uint8_t { Display, DisplayCramped, Text, TextCramped, Script, ScriptCramped, ScriptScript, ScriptScriptCramped }; // as in TeX; cramped: exponents are raised less

enum class MathKind : uint8_t {
    Row,       // `first`; as an operator it is centred if it is a single letter, unless `level` is set
    Symbol,    // `cp` in `font`
    BigOp,     // `cp`, grows in displayed formulas unless `level` is set
    Name,      // `first`: the letters, as in \sin
    Fraction,  // `first` over `second`, between `cp` and `right`; `level`: \cfrac
    Root,      // `first`; `second`: the index
    Scripts,   // `first` with `second` above and `third` below
    Fenced,    // `first` between `cp` and `right`, which grow with it
    Middle,    // `cp`, as high as the fences around it
    Delimiter, // `cp` in the fixed size `level`
    Accent,    // `cp` above `first`
    Overline, Underline, // `first`
    Space,     // `length`
    Array,     // number `second` of MathTree::arrays; `first`: its rows, whose children are the cells
    Arrow,     // `stretch` with `first` above and `second` below
    Wide,      // `stretch` as wide as `first`, above it or, with `below`, under it
    Box,       // `first` with some of its measurements changed, see MathBox
    Enclosed,  // `first` in or under what `enclosure` says
    Choice,    // one of the four siblings from `first` on, by style
    Rule,      // a filled area of `length` by `height`, raised by `raise`
    // These hold for the rest of the row.
    Style,     // `style`
    Size,      // `level`, from \tiny = 1 to \Huge = 11
    Paint,     // `color`
};

enum class MathStretch : uint8_t { // what grows sideways
    Right, Left, LeftRight, DoubleRight, DoubleLeft, DoubleLeftRight, HarpoonRightUp, HarpoonRightDown, HarpoonLeftUp, HarpoonLeftDown, TwoHeadRight, TwoHeadLeft, MapsTo, LongEqual,
    RightLeftHarpoons, LeftRightHarpoons, RightLeftArrows, ToFrom, RightEquilibrium, LeftEquilibrium,
    OverBrace, UnderBrace, OverBracket, UnderBracket, LineSegment, Hat, Tilde,
};

enum class MathEnclosure : uint8_t { Cancel, BackCancel, CrossCancel, Strike, Frame, Fill }; // Frame: with a line around; both have `color` behind them

namespace MathBox { // bits of MathNode::level
constexpr uint8_t kNoHeight = 1, kNoDepth = 2, kNoWidth = 4, kToTheLeft = 8, kToBothSides = 16, kOnAxis = 32; // the last but one say where something without width stands
}

constexpr uint32_t kInheritColor = 0, kHiddenColor = 1; // others are 0xFFRRGGBB

struct MathLength { enum Unit : uint8_t { Em, Ex, Mu, Pt } unit = Em; float amount = 0; }; // Mu: shrinks in exponents

using MathIndex = uint16_t;
constexpr MathIndex kNoMath = 0xFFFF;

struct MathNode {
    MathKind kind = MathKind::Row;
    MathClass cls = MathClass::Ord;
    MathFont font = MathFont::Main;
    MathStyle style = MathStyle::Display;
    MathStretch stretch = MathStretch::Right;
    MathEnclosure enclosure = MathEnclosure::Cancel;
    uint8_t level = 0;
    bool limits = false;       // scripts go above and below in displayed formulas
    bool always_limits = false; // and in all others
    bool bar = false;          // Fraction
    bool own_style = false;    // Fraction: in `style` instead of that around it
    bool upright = false;      // Symbol: without the lean of slanted letters, as in text
    bool overlaps = false;     // Symbol: takes no room, like the stroke of \not
    bool below = false;        // Wide
    bool spliced = false;      // Row: its children belong to the row around it
    char16_t cp = 0, right = 0; // 0: none
    MathIndex first = kNoMath, second = kNoMath, third = kNoMath, next = kNoMath;
    uint32_t color = kInheritColor, line_color = kInheritColor;
    MathLength length, height, raise;
};

struct MathArray {
    enum class Gaps : uint8_t { Around, Between, Narrow, Pairs, None, Cases } gaps = Gaps::Between; // Pairs: only between every second column
    float stretch = 1;                // of the distance between lines
    bool loose = false;               // a little more space between the rows
    std::string columns;              // "l", "c" and "r", with "|" and ":" for lines; the last one is repeated
    std::vector<std::string> lines;   // above each row and below the last: "-" or, dashed, ":"
    std::vector<MathLength> row_gaps; // below each row
};

struct MathTree {
    std::vector<MathNode> nodes; // empty if the source could not be read
    std::vector<MathArray> arrays;
    MathIndex root = kNoMath;
};

MathTree parse_math(std::string_view latex);
