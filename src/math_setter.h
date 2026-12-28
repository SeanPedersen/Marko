// The layout of formulas: turns the tree of a formula into letters and bars. Internal to math*.cpp.
#pragma once
#include "math.h"
#include "math_delimiter.h"
#include "math_parse.h"

#include <algorithm>

struct FontParameters { // of TeX's symbol and extension fonts, for text, exponents and exponents of exponents
    float quad, num1, num2, num3, denom1, denom2, sup1, sup2, sup3, sub1, sub2, sup_drop, sub_drop, delim1, delim2, rule, limit1, limit2, limit3, limit4, limit5;
};
inline constexpr FontParameters kParameters[] = {
    {1.000f, 0.677f, 0.394f, 0.444f, 0.686f, 0.345f, 0.413f, 0.363f, 0.289f, 0.150f, 0.247f, 0.386f, 0.050f, 2.390f, 1.010f, 0.040f, 0.111f, 0.166f, 0.2f, 0.600f, 0.100f},
    {1.171f, 0.732f, 0.384f, 0.471f, 0.752f, 0.344f, 0.503f, 0.431f, 0.286f, 0.143f, 0.286f, 0.353f, 0.071f, 1.700f, 1.157f, 0.049f, 0.111f, 0.166f, 0.2f, 0.611f, 0.143f},
    {1.472f, 0.925f, 0.387f, 0.504f, 1.025f, 0.532f, 0.504f, 0.404f, 0.294f, 0.200f, 0.400f, 0.494f, 0.100f, 1.980f, 1.420f, 0.049f, 0.111f, 0.166f, 0.2f, 0.611f, 0.143f}};
inline constexpr float kAxis = 0.25f, kXHeight = 0.431f, kMuPerQuad = 18, kPointsPerEm = 10;

// ---- Styles ----

inline int level_of(MathStyle s) { return std::max(0, (int)s / 2 - 1); } // 0: display and text, 1: script, 2: scriptscript
inline bool is_display(MathStyle s) { return s <= MathStyle::DisplayCramped; }
inline bool is_cramped(MathStyle s) { return (int)s & 1; }
inline MathStyle cramped(MathStyle s) { return (MathStyle)((int)s | 1); }
inline MathStyle above(MathStyle s) { return (MathStyle)((s < MathStyle::Script ? (int)MathStyle::Script : (int)MathStyle::ScriptScript) | (int)is_cramped(s)); }
inline MathStyle below(MathStyle s) { return cramped(above(s)); }
inline MathStyle numerator(MathStyle s) { return is_display(s) ? (MathStyle)((int)s + 2) : above(s); }
inline MathStyle denominator(MathStyle s) { return cramped(numerator(s)); }

struct Mark { size_t glyphs = 0, bars = 0, lines = 0; };
struct Placed { // what one node became; everything drawn since `from` belongs to it
    float width = 0, height = 0, depth = 0;
    float italic = 0, skew = 0; // of single letters
    Mark from, to;
};

class Setter {
public:
    explicit Setter(const MathTree &tree) : tree_(tree) {}
    std::optional<Formula> run(bool display);

private:
    const MathNode &at(MathIndex i) const { return tree_.nodes[i]; }
    Mark mark() const { return {out_.glyphs.size(), out_.bars.size(), out_.lines.size()}; }
    void finish(Placed &p) const { p.to = mark(); }
    Placed nothing(float width = 0) const { return {.width = width, .from = mark(), .to = mark()}; }
    void move(const Placed &p, float right, float down);
    void erase(const Mark &from);                 // everything drawn since then
    void paint(const Mark &from, uint32_t color); // the same, as far as it has no colour yet

    float size_of(MathStyle s) const;             // of its letters
    const FontParameters &parameters(MathStyle s) const;
    float measure(MathLength length, MathStyle style) const;
    float space_between(MathClass left, MathClass right, MathStyle style) const;

    // math.cpp
    const MathNode *single_letter(MathIndex i) const;
    static bool is_switch(const MathNode &n) { return n.kind == MathKind::Style || n.kind == MathKind::Size || n.kind == MathKind::Paint; }
    static bool is_blank(const MathNode &n) { return is_switch(n) || n.kind == MathKind::Space || (n.kind == MathKind::Symbol && n.cls == MathClass::None); }
    Placed node(MathIndex i, MathStyle style);
    Placed symbol(char16_t cp, MathFont font, float size, bool upright = false, bool overlaps = false);
    MathClass next_class(MathIndex i, MathClass end) const;
    Placed row(MathIndex first, MathStyle style, MathClass before, MathClass after);
    Placed choice(const MathNode &n, MathStyle style);
    Placed fence(char16_t cp, MathStyle style);
    Placed fenced(const MathNode &n, MathStyle style);
    Placed measured_again(const MathNode &n, MathStyle style, const Placed &measured);
    Placed fraction(const MathNode &n, MathStyle style, MathStyle around);
    Placed root(const MathNode &n, MathStyle style);
    bool is_centred(const MathNode &n) const { return n.kind == MathKind::BigOp || (n.kind == MathKind::Row && n.cls == MathClass::Op && !n.level && single_letter(n.first)); }
    Placed big_operator(const MathNode &n, MathStyle style);
    float centering(const Placed &p, MathStyle style) const { return (p.height - p.depth) / 2 - kAxis * size_of(style); }
    Placed scripts(const MathNode &n, MathStyle style);
    Placed beside(const MathNode &n, const Placed &base, bool is_letter, float italic, MathStyle style);
    Placed with_limits(const MathNode &n, const MathNode &base, MathStyle style);
    Placed accent(const MathNode &n, MathStyle style, Placed base, float centre_width = -1);
    Placed line_beside(const MathNode &n, MathStyle style, bool over);

    // math_array.cpp
    Placed array(const MathNode &n, MathStyle style);
    void array_line(float y, float width, float thickness, bool dashed);

    // math_box.cpp
    Placed arrow(const MathNode &n, MathStyle style);
    Placed wide(const MathNode &n, MathStyle style);
    Placed brace(const MathNode &n, MathIndex label, MathStyle style);
    Placed box(const MathNode &n, MathStyle style);
    Placed enclosed(const MathNode &n, MathStyle style);
    Placed rule(const MathNode &n, MathStyle style);

    template <typename Draw> Placed delimiter(Draw draw) {
        const Mark from = mark();
        const MathPiece piece = draw();
        failed_ |= !piece.valid;
        return {.width = piece.width, .height = piece.height, .depth = piece.depth, .from = from, .to = mark()};
    }

    static constexpr int kMaxPasses = 2000;
    static constexpr uint8_t kNormalSize = 6;
    const MathTree &tree_;
    Formula out_;
    float fence_height_ = 0, fence_depth_ = 0; // of what the innermost \left and \right contain
    int passes_ = 0;
    uint8_t text_size_ = kNormalSize; // from \tiny = 1 to \Huge = 11
    bool failed_ = false;
};
