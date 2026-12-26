// Places the nodes of a parsed formula. The rule numbers are those of appendix G of The TeXbook.
#include "math.h"
#include "math_delimiter.h"
#include "math_parse.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace {

struct FontParameters { // of TeX's symbol and extension fonts, for text, exponents and exponents of exponents
    float quad, num1, num2, num3, denom1, denom2, sup1, sup2, sup3, sub1, sub2, sup_drop, sub_drop, delim1, delim2, rule, limit1, limit2, limit3, limit4, limit5;
};
constexpr FontParameters kParameters[] = {
    {1.000f, 0.677f, 0.394f, 0.444f, 0.686f, 0.345f, 0.413f, 0.363f, 0.289f, 0.150f, 0.247f, 0.386f, 0.050f, 2.390f, 1.010f, 0.040f, 0.111f, 0.166f, 0.2f, 0.600f, 0.100f},
    {1.171f, 0.732f, 0.384f, 0.471f, 0.752f, 0.344f, 0.503f, 0.431f, 0.286f, 0.143f, 0.286f, 0.353f, 0.071f, 1.700f, 1.157f, 0.049f, 0.111f, 0.166f, 0.2f, 0.611f, 0.143f},
    {1.472f, 0.925f, 0.387f, 0.504f, 1.025f, 0.532f, 0.504f, 0.404f, 0.294f, 0.200f, 0.400f, 0.494f, 0.100f, 1.980f, 1.420f, 0.049f, 0.111f, 0.166f, 0.2f, 0.611f, 0.143f}};
constexpr float kAxis = 0.25f, kXHeight = 0.431f, kMuPerQuad = 18;
constexpr char16_t kVector = 0x20D7;
constexpr float kNullDelimiter = 0.12f, kScriptSpace = 0.05f;

// ---- Styles ----

using enum MathStyle;
int level_of(MathStyle s) { return std::max(0, (int)s / 2 - 1); } // 0: display and text, 1: script, 2: scriptscript
bool is_display(MathStyle s) { return s <= DisplayCramped; }
bool is_cramped(MathStyle s) { return (int)s & 1; }
MathStyle cramped(MathStyle s) { return (MathStyle)((int)s | 1); }
float size_of(MathStyle s) { constexpr float kSizes[] = {1, 0.7f, 0.5f}; return kSizes[level_of(s)]; }
const FontParameters &parameters(MathStyle s) { return kParameters[level_of(s)]; }
MathStyle above(MathStyle s) { return (MathStyle)((s < Script ? (int)Script : (int)ScriptScript) | (int)is_cramped(s)); }
MathStyle below(MathStyle s) { return cramped(above(s)); }
MathStyle numerator(MathStyle s) { return is_display(s) ? (MathStyle)((int)s + 2) : above(s); }
MathStyle denominator(MathStyle s) { return cramped(numerator(s)); }

// ---- Space between neighbours, in mu ----

constexpr uint8_t kSpaces[8][8] = { // [left][right]: Ord Op Bin Rel Open Close Punct Inner
    {0, 3, 4, 5, 0, 0, 0, 3}, {3, 3, 0, 5, 0, 0, 0, 3}, {4, 4, 0, 0, 4, 0, 0, 4}, {5, 5, 0, 0, 5, 0, 0, 5}, {0, 0, 0, 0, 0, 0, 0, 0}, {0, 3, 4, 5, 0, 0, 0, 3}, {3, 3, 0, 5, 3, 3, 3, 3}, {3, 3, 4, 5, 3, 0, 3, 3}};
constexpr uint8_t kTightSpaces[8][8] = {{0, 3}, {3, 3}, {}, {}, {}, {0, 3}, {}, {0, 3}};

float space_between(MathClass left, MathClass right, MathStyle style) {
    if (left == MathClass::None || right == MathClass::None) return 0;
    const auto &table = level_of(style) ? kTightSpaces : kSpaces;
    return table[(size_t)left][(size_t)right] / kMuPerQuad * parameters(style).quad * size_of(style);
}

struct Mark { size_t glyphs = 0, bars = 0; };
struct Placed { // what one node became; everything drawn since `from` belongs to it
    float width = 0, height = 0, depth = 0;
    float italic = 0, skew = 0; // of single letters
    Mark from, to;
};

class Setter {
public:
    explicit Setter(const MathTree &tree) : tree_(tree) {}

    std::optional<Formula> run(bool display) {
        const Placed all = node(tree_.root, display ? Display : Text);
        if (failed_) return {};
        out_.width = all.width;
        out_.height = all.height;
        out_.depth = all.depth;
        out_.display = display;
        return std::move(out_);
    }

private:
    const MathNode &at(MathIndex i) const { return tree_.nodes[i]; }
    Mark mark() const { return {out_.glyphs.size(), out_.bars.size()}; }
    void finish(Placed &p) const { p.to = mark(); }

    void move(const Placed &p, float right, float down) {
        for (MathGlyph &g : std::span(out_.glyphs).subspan(p.from.glyphs, p.to.glyphs - p.from.glyphs)) { g.x += right; g.y += down; }
        for (MathBar &b : std::span(out_.bars).subspan(p.from.bars, p.to.bars - p.from.bars)) { b.x += right; b.y += down; }
    }

    // The single letter that a node consists of, if it does.
    const MathNode *single_letter(MathIndex i) const {
        while (i != kNoMath && at(i).kind == MathKind::Row && at(i).first != kNoMath && at(at(i).first).next == kNoMath) i = at(i).first;
        return i != kNoMath && at(i).kind == MathKind::Symbol ? &at(i) : nullptr;
    }

    Placed node(MathIndex i, MathStyle style) {
        if (i == kNoMath) return {.from = mark(), .to = mark()};
        const MathNode &n = at(i);
        switch (n.kind) {
            case MathKind::Row: return row(n.first, style, MathClass::None, MathClass::None);
            case MathKind::Name: return row(n.first, style, MathClass::None, MathClass::None);
            case MathKind::Symbol: return symbol(n.cp, n.font, size_of(style), n.upright, n.overlaps);
            case MathKind::BigOp: return big_operator(n, style);
            case MathKind::Fraction: return fraction(n, n.own_style ? n.style : style, style);
            case MathKind::Root: return root(n, style);
            case MathKind::Scripts: return scripts(n, style);
            case MathKind::Fenced: return fenced(n, style);
            case MathKind::Middle: return n.cp && fence_height_ + fence_depth_ > 0 ? fence(n.cp, style) : Placed{.from = mark(), .to = mark()};
            case MathKind::Delimiter: return delimiter([&] { return n.cp ? sized_delimiter(n.cp, n.level, size_of(style), out_) : MathPiece{}; });
            case MathKind::Accent: return accent(n, style, node(n.first, cramped(style)));
            case MathKind::Overline: return line_beside(n, style, true);
            case MathKind::Underline: return line_beside(n, style, false);
            case MathKind::Space: return {.width = n.amount * (n.in_mu ? parameters(style).quad / kMuPerQuad * size_of(style) : 1), .from = mark(), .to = mark()};
            case MathKind::Style: break;
        }
        return {.from = mark(), .to = mark()};
    }

    Placed symbol(char16_t cp, MathFont font, float size, bool upright = false, bool overlaps = false) {
        Placed p{.from = mark()};
        const auto m = math_metrics(font, cp);
        if (!m) { failed_ = true; p.to = p.from; return p; }
        const float italic = upright ? 0 : m->italic * size;
        out_.glyphs.push_back({cp, font, 0, 0, size});
        p = {.width = overlaps ? 0 : m->width * size + italic, .height = m->height * size, .depth = m->depth * size, .italic = italic, .skew = m->skew * size, .from = p.from, .to = mark()};
        return p;
    }

    template <typename Draw> Placed delimiter(Draw draw) {
        const Mark from = mark();
        const MathPiece piece = draw();
        failed_ |= !piece.valid;
        return {.width = piece.width, .height = piece.height, .depth = piece.depth, .from = from, .to = mark()};
    }

    // ---- Rows ----

    // A plus or minus sign without something on both sides is no operation but a sign.
    static bool ends_operation(MathClass left) { return left == MathClass::None || left == MathClass::Bin || left == MathClass::Open || left == MathClass::Rel || left == MathClass::Op || left == MathClass::Punct; }
    static bool forbids_operation(MathClass right) { return right == MathClass::None || right == MathClass::Rel || right == MathClass::Close || right == MathClass::Punct; }

    bool is_blank(const MathNode &n) const { return n.kind == MathKind::Space || n.kind == MathKind::Style || (n.kind == MathKind::Symbol && n.cls == MathClass::None); }

    MathClass next_class(MathIndex i, MathClass end) const {
        for (i = at(i).next; i != kNoMath; i = at(i).next) if (!is_blank(at(i))) return at(i).kind == MathKind::Middle ? MathClass::Ord : at(i).cls;
        return end;
    }

    Placed row(MathIndex first, MathStyle style, MathClass before, MathClass after) {
        Placed all{.from = mark()};
        MathClass previous = before;
        for (MathIndex i = first; i != kNoMath && !failed_; i = at(i).next) {
            const MathNode &n = at(i);
            if (n.kind == MathKind::Style) { style = n.style; continue; }
            if (!is_blank(n)) {
                MathClass cls = n.cls;
                if (cls == MathClass::Bin && (ends_operation(previous) || forbids_operation(next_class(i, after)))) cls = MathClass::Ord;
                all.width += space_between(previous, cls, style);
                previous = cls;
            }
            const Placed p = node(i, style);
            move(p, all.width, 0);
            all.width += p.width;
            all.height = std::max(all.height, p.height);
            all.depth = std::max(all.depth, p.depth);
        }
        all.width += space_between(previous, after, style);
        finish(all);
        return all;
    }

    // ---- Fences ----

    Placed fence(char16_t cp, MathStyle style) {
        constexpr float kFactor = 0.901f * 2, kShortfall = 0.5f; // how much of the contents has to be covered
        const float size = size_of(style), axis = kAxis * size, reach = std::max(fence_height_ - axis, fence_depth_ + axis);
        if (!cp) return {.width = kNullDelimiter, .from = mark(), .to = mark()};
        return delimiter([&] { return fit_delimiter(cp, std::max(reach * kFactor, 2 * reach - kShortfall), size, true, out_); });
    }

    Placed fenced(const MathNode &n, MathStyle style) {
        const Mark from = mark();
        const float outer_height = fence_height_, outer_depth = fence_depth_;
        fence_height_ = fence_depth_ = 0;
        const Placed measured = row(n.first, style, MathClass::Open, MathClass::Close);
        out_.glyphs.resize(from.glyphs);
        out_.bars.resize(from.bars);
        fence_height_ = measured.height;
        fence_depth_ = measured.depth;
        const Placed left = fence(n.cp, style), inside = measured_again(n, style, measured), right = fence(n.right, style);
        fence_height_ = outer_height;
        fence_depth_ = outer_depth;
        move(inside, left.width, 0);
        move(right, left.width + inside.width, 0);
        return {.width = left.width + inside.width + right.width, .height = std::max({left.height, inside.height, right.height}), .depth = std::max({left.depth, inside.depth, right.depth}), .from = from, .to = mark()};
    }

    Placed measured_again(const MathNode &n, MathStyle style, const Placed &measured) { // now that the size of \middle is known
        if (++passes_ > kMaxPasses) { failed_ = true; return measured; } // each level of fences doubles the work
        return row(n.first, style, MathClass::Open, MathClass::Close);
    }

    // ---- Fractions, rule 15 ----

    Placed fraction(const MathNode &n, MathStyle style, MathStyle around) {
        const Mark from = mark();
        const float size = size_of(style), axis = kAxis * size;
        const FontParameters &f = parameters(style);
        const Placed over = node(n.first, numerator(style)), under = node(n.second, denominator(style));
        const float rule = n.bar ? parameters(around).rule * size : 0;
        float up = size * (is_display(style) ? f.num1 : n.bar ? f.num2 : f.num3), down = size * (is_display(style) ? f.denom1 : f.denom2);
        if (n.bar) {
            const float clearance = is_display(style) ? 3 * rule : rule;
            up = std::max(up, clearance + axis + rule / 2 + over.depth);
            down = std::max(down, clearance - axis + rule / 2 + under.height);
        } else {
            const float clearance = f.rule * size * (is_display(style) ? 7 : 3), gap = up - over.depth - (under.height - down);
            if (gap < clearance) { up += (clearance - gap) / 2; down += (clearance - gap) / 2; }
        }
        const float width = std::max(over.width, under.width), delimiter_height = is_display(style) ? f.delim1 : level_of(style) == 2 ? kParameters[1].delim2 : f.delim2;
        const auto side = [&](char16_t cp) { return cp ? delimiter([&] { return fit_delimiter(cp, delimiter_height, size, true, out_); }) : Placed{.width = kNullDelimiter, .from = mark(), .to = mark()}; };
        const Placed left = side(n.cp), right = side(n.right);
        move(over, left.width + (width - over.width) / 2, -up);
        move(under, left.width + (width - under.width) / 2, down);
        move(right, left.width + width, 0);
        if (n.bar) out_.bars.push_back({left.width, -axis - rule / 2, width, rule});
        return {.width = left.width + width + right.width, .height = std::max({up + over.height, left.height, right.height}), .depth = std::max({down + under.depth, left.depth, right.depth}), .from = from, .to = mark()};
    }

    // ---- Roots, rule 11 ----

    Placed root(const MathNode &n, MathStyle style) {
        constexpr float kIndexRaise = 0.6f, kIndexBefore = 5 / kMuPerQuad, kIndexAfter = -10 / kMuPerQuad;
        const Mark from = mark();
        const float size = size_of(style), rule = parameters(style).rule * size;
        Placed inside = node(n.first, cramped(style));
        if (inside.height == 0) inside.height = kXHeight * size;
        float clearance = rule + (is_display(style) ? kXHeight * size : rule) / 4;
        const float contents = inside.height + inside.depth;
        const Mark sign_from = mark();
        const RootSign sign = fit_root_sign(contents + clearance + rule, size, out_);
        const Placed drawn{.from = sign_from, .to = mark()};
        const float below_rule = sign.piece.depth - sign.rule;
        if (below_rule > contents + clearance) clearance = (clearance + below_rule - contents) / 2;
        const float top = inside.height + clearance + sign.rule;
        move(drawn, 0, -top);
        move(inside, sign.piece.width, 0);
        out_.bars.push_back({sign.bar_from, -top, sign.piece.width + inside.width - sign.bar_from, sign.bar});
        Placed all{.width = sign.piece.width + inside.width, .height = top + sign.rule, .depth = std::max(inside.depth, sign.piece.depth - top), .from = from, .to = mark()};
        if (n.second == kNoMath) return all;
        const Placed index = node(n.second, ScriptScript);
        const float raise = kIndexRaise * (all.height - all.depth), shift = index.width + (kIndexBefore + kIndexAfter) * size;
        move(all, shift, 0);
        move(index, kIndexBefore * size, -raise);
        all.width += shift;
        all.height = std::max(all.height, raise + index.height);
        finish(all);
        return all;
    }

    // ---- Operators and scripts, rules 13 and 18 ----

    Placed big_operator(const MathNode &n, MathStyle style) {
        Placed p = symbol(n.cp, is_display(style) ? MathFont::Size2 : MathFont::Size1, size_of(style));
        move(p, 0, centering(p, style));
        return p;
    }
    static float centering(const Placed &p, MathStyle style) { return (p.height - p.depth) / 2 - kAxis * size_of(style); }

    Placed scripts(const MathNode &n, MathStyle style) {
        const MathNode *const base = n.first == kNoMath ? nullptr : &at(n.first);
        if (base && (base->always_limits || (base->limits && is_display(style)))) return with_limits(n, *base, style);
        if (base && base->kind == MathKind::Accent && single_letter(base->first)) { // the accent does not raise the exponent
            const Placed letter = node(base->first, style);
            return accent(*base, style, beside(n, letter, true, letter.italic, style), letter.width);
        }
        const Placed p = node(n.first, style);
        const bool leans = base && (base->kind == MathKind::Symbol || base->kind == MathKind::BigOp);
        return beside(n, p, single_letter(n.first) != nullptr, leans ? p.italic : 0, style);
    }

    Placed beside(const MathNode &n, const Placed &base, bool is_letter, float italic, MathStyle style) {
        const FontParameters &f = parameters(style);
        const float size = size_of(style), x_height = kXHeight * size;
        const MathStyle up_style = above(style), down_style = below(style);
        const bool has_up = n.second != kNoMath, has_down = n.third != kNoMath;
        const Placed up = node(n.second, up_style), down = node(n.third, down_style);
        float raise = is_letter ? 0 : base.height - parameters(up_style).sup_drop * size_of(up_style);
        float drop = is_letter ? 0 : base.depth + parameters(down_style).sub_drop * size_of(down_style);
        const float least_raise = size * (style == Display ? f.sup1 : is_cramped(style) ? f.sup3 : f.sup2);
        raise = std::max({raise, least_raise, up.depth + x_height / 4});
        if (has_up && has_down) {
            drop = std::max(drop, f.sub2 * size);
            const float gap = 4 * f.rule * size;
            if (raise - up.depth - (down.height - drop) < gap) {
                drop = gap - (raise - up.depth) + down.height;
                if (const float lift = 0.8f * x_height - (raise - up.depth); lift > 0) { raise += lift; drop -= lift; }
            }
        } else drop = std::max({drop, f.sub1 * size, down.height - 0.8f * x_height});
        move(up, base.width, -raise);
        move(down, base.width - italic, drop);
        Placed all{.width = base.width + std::max(has_up ? up.width : 0, has_down ? down.width - italic : 0) + kScriptSpace, .height = base.height, .depth = base.depth, .skew = base.skew, .from = base.from, .to = mark()};
        if (has_up) { all.height = std::max(all.height, raise + up.height); all.depth = std::max(all.depth, up.depth - raise); }
        if (has_down) { all.height = std::max(all.height, down.height - drop); all.depth = std::max(all.depth, drop + down.depth); }
        return all;
    }

    Placed with_limits(const MathNode &n, const MathNode &base, MathStyle style) {
        const FontParameters &f = parameters(style);
        const float size = size_of(style);
        const Placed middle = node(n.first, style), up = node(n.second, above(style)), down = node(n.third, below(style));
        const bool has_up = n.second != kNoMath, has_down = n.third != kNoMath, is_symbol = base.kind == MathKind::BigOp;
        const float shift = is_symbol ? centering(middle, style) : 0, lean = is_symbol ? middle.italic : 0;
        float top = middle.height - shift, bottom = middle.depth + shift;
        const float width = std::max({middle.width, has_up ? up.width + lean : 0, has_down ? down.width - lean : 0});
        const float left = has_down && !single_letter(n.third) ? lean : 0;
        move(middle, left + (width - middle.width) / 2, 0);
        if (has_up) {
            top += std::max(f.limit1 * size, f.limit3 * size - up.depth) + up.depth;
            move(up, left + (width - up.width + lean) / 2, -top);
            top += up.height + f.limit5 * size;
        }
        if (has_down) {
            bottom += std::max(f.limit2 * size, f.limit4 * size - down.height) + down.height;
            move(down, left + (width - down.width - lean) / 2, bottom);
            bottom += down.depth + f.limit5 * size;
        }
        return {.width = left + width, .height = top, .depth = bottom, .from = middle.from, .to = mark()};
    }

    // ---- Accents and lines, rules 9, 10 and 12 ----

    Placed accent(const MathNode &n, MathStyle style, Placed base, float centre_width = -1) {
        const float size = size_of(style);
        const MathNode *const letter = single_letter(n.first);
        const float letter_height = letter ? math_metrics(letter->font, letter->cp).value_or(MathMetrics{}).height * size : base.height;
        const Placed mark_above = symbol(n.cp, MathFont::Main, size, true);
        const float raise = letter_height - std::min(letter_height, kXHeight * size) + mark_above.depth;
        const float centre = (centre_width < 0 ? base.width : centre_width) / 2 + (letter ? base.skew : 0);
        const float drawn_left = n.cp == kVector ? mark_above.width : 0; // this letter lies left of its origin
        move(mark_above, centre - mark_above.width / 2 + drawn_left, -raise);
        base.height = std::max(base.height, raise + mark_above.height);
        base.italic = 0;
        finish(base);
        return base;
    }

    Placed line_beside(const MathNode &n, MathStyle style, bool over) {
        const float rule = parameters(style).rule * size_of(style);
        Placed p = node(n.first, over ? cramped(style) : style);
        out_.bars.push_back({0, over ? -p.height - 4 * rule : p.depth + 3 * rule, p.width, rule});
        (over ? p.height : p.depth) += 5 * rule;
        p.italic = 0;
        finish(p);
        return p;
    }

    static constexpr int kMaxPasses = 2000;
    const MathTree &tree_;
    Formula out_;
    float fence_height_ = 0, fence_depth_ = 0; // of what the innermost \left and \right contain
    int passes_ = 0;
    bool failed_ = false;
};

} // namespace

std::optional<Formula> set_math(std::string_view latex, bool display) {
    const MathTree tree = parse_math(latex);
    if (tree.root == kNoMath) return {};
    return Setter(tree).run(display);
}
