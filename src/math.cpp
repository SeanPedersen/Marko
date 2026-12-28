// Places the nodes of a parsed formula. The rule numbers are those of appendix G of The TeXbook.
#include "math_setter.h"

#include <cmath>
#include <span>

namespace {

constexpr char16_t kVector = 0x20D7, kCedilla = 0xB8;
constexpr float kNullDelimiter = 0.12f, kScriptSpace = 0.05f;

// ---- Space between neighbours, in mu ----

constexpr uint8_t kSpaces[8][8] = { // [left][right]: Ord Op Bin Rel Open Close Punct Inner
    {0, 3, 4, 5, 0, 0, 0, 3}, {3, 3, 0, 5, 0, 0, 0, 3}, {4, 4, 0, 0, 4, 0, 0, 4}, {5, 5, 0, 0, 5, 0, 0, 5}, {0, 0, 0, 0, 0, 0, 0, 0}, {0, 3, 4, 5, 0, 0, 0, 3}, {3, 3, 0, 5, 3, 3, 3, 3}, {3, 3, 4, 5, 3, 0, 3, 3}};
constexpr uint8_t kTightSpaces[8][8] = {{0, 3}, {3, 3}, {}, {}, {}, {0, 3}, {}, {0, 3}};


// A plus or minus sign without something on both sides is no operation but a sign.
bool ends_operation(MathClass left) { return left == MathClass::None || left == MathClass::Bin || left == MathClass::Open || left == MathClass::Rel || left == MathClass::Op || left == MathClass::Punct; }

bool forbids_operation(MathClass right) { return right == MathClass::None || right == MathClass::Rel || right == MathClass::Close || right == MathClass::Punct; }

} // namespace

std::optional<Formula> Setter::run(bool display) {
    const Placed all = node(tree_.root, display ? MathStyle::Display : MathStyle::Text);
    if (failed_) return {};
    out_.width = all.width;
    out_.height = all.height;
    out_.depth = all.depth;
    out_.display = display;
    return std::move(out_);
}

// ---- What is drawn ----

void Setter::move(const Placed &p, float right, float down) {
    for (MathGlyph &g : std::span(out_.glyphs).subspan(p.from.glyphs, p.to.glyphs - p.from.glyphs)) { g.x += right; g.y += down; }
    for (MathBar &b : std::span(out_.bars).subspan(p.from.bars, p.to.bars - p.from.bars)) { b.x += right; b.y += down; }
    for (MathLine &l : std::span(out_.lines).subspan(p.from.lines, p.to.lines - p.from.lines)) { l.x0 += right; l.x1 += right; l.y0 += down; l.y1 += down; }
}

void Setter::erase(const Mark &from) {
    out_.glyphs.resize(from.glyphs);
    out_.bars.resize(from.bars);
    out_.lines.resize(from.lines);
}

void Setter::paint(const Mark &from, uint32_t color) {
    const auto apply = [color](auto items) { for (auto &item : items) if (item.color == kInheritColor) item.color = color; };
    apply(std::span(out_.glyphs).subspan(from.glyphs));
    apply(std::span(out_.bars).subspan(from.bars));
    apply(std::span(out_.lines).subspan(from.lines));
}

// ---- Sizes ----

// How KaTeX makes exponents smaller: by steps through the sizes from \tiny to \Huge.
static int size_index(uint8_t text_size, MathStyle s) {
    constexpr uint8_t kSmaller[][3] = {{1, 1, 1}, {2, 1, 1}, {3, 1, 1}, {4, 2, 1}, {5, 2, 1}, {6, 3, 1}, {7, 4, 2}, {8, 6, 3}, {9, 7, 6}, {10, 8, 7}, {11, 10, 9}};
    return kSmaller[text_size - 1][level_of(s)];
}

float Setter::size_of(MathStyle s) const {
    constexpr float kSizes[] = {0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1, 1.2f, 1.44f, 1.728f, 2.074f, 2.488f};
    return kSizes[size_index(text_size_, s) - 1];
}

const FontParameters &Setter::parameters(MathStyle s) const {
    constexpr int kSmallestOfText = 5, kSmallestOfScript = 3;
    const int size = size_index(text_size_, s);
    return kParameters[size >= kSmallestOfText ? 0 : size >= kSmallestOfScript ? 1 : 2];
}

float Setter::measure(MathLength length, MathStyle style) const {
    switch (length.unit) {
        case MathLength::Em: return length.amount * parameters(MathStyle::Text).quad * size_of(MathStyle::Text);
        case MathLength::Ex: return length.amount * kXHeight * size_of(MathStyle::Text);
        case MathLength::Mu: return length.amount / kMuPerQuad * parameters(style).quad * size_of(style);
        case MathLength::Pt: return length.amount / kPointsPerEm;
    }
    return 0;
}

float Setter::space_between(MathClass left, MathClass right, MathStyle style) const {
    if (left == MathClass::None || right == MathClass::None) return 0;
    const auto &table = level_of(style) ? kTightSpaces : kSpaces;
    return table[(size_t)left][(size_t)right] / kMuPerQuad * parameters(style).quad * size_of(style);
}

// ---- Nodes ----

// The single letter that a node consists of, if it does.
const MathNode *Setter::single_letter(MathIndex i) const {
    const auto skip = [&](MathIndex k) { while (k != kNoMath && is_switch(at(k))) k = at(k).next; return k; };
    while (i != kNoMath && at(i).kind == MathKind::Row) {
        i = skip(at(i).first);
        if (i != kNoMath && skip(at(i).next) != kNoMath) return nullptr;
    }
    return i != kNoMath && at(i).kind == MathKind::Symbol ? &at(i) : nullptr;
}

Placed Setter::node(MathIndex i, MathStyle style) {
    if (i == kNoMath) return nothing();
    const MathNode &n = at(i);
    switch (n.kind) {
        case MathKind::Row:
        case MathKind::Name: {
            Placed p = row(n.first, style, MathClass::None, MathClass::None);
            if (is_centred(n)) move(p, 0, centering(p, style));
            return p;
        }
        case MathKind::Symbol: return symbol(n.cp, n.font, size_of(style), n.upright, n.overlaps);
        case MathKind::BigOp: return big_operator(n, style);
        case MathKind::Fraction: return fraction(n, n.own_style ? n.style : style, style);
        case MathKind::Root: return root(n, style);
        case MathKind::Scripts: return scripts(n, style);
        case MathKind::Fenced: return fenced(n, style);
        case MathKind::Middle: return n.cp && fence_height_ + fence_depth_ > 0 ? fence(n.cp, style) : nothing();
        case MathKind::Delimiter: return delimiter([&] { return n.cp ? sized_delimiter(n.cp, n.level, size_of(style), out_) : MathPiece{}; });
        case MathKind::Accent: return accent(n, style, node(n.first, cramped(style)));
        case MathKind::Overline: return line_beside(n, style, true);
        case MathKind::Underline: return line_beside(n, style, false);
        case MathKind::Space: return nothing(measure(n.length, style));
        case MathKind::Array: return array(n, style);
        case MathKind::Arrow: return arrow(n, style);
        case MathKind::Wide: return n.cls == MathClass::Inner ? brace(n, kNoMath, style) : wide(n, style);
        case MathKind::Box: return box(n, style);
        case MathKind::Enclosed: return enclosed(n, style);
        case MathKind::Choice: return choice(n, style);
        case MathKind::Rule: return rule(n, style);
        case MathKind::Style:
        case MathKind::Size:
        case MathKind::Paint: break; // see `row`
    }
    return nothing();
}

Placed Setter::choice(const MathNode &n, MathStyle style) {
    MathIndex chosen = n.first;
    for (int i = (int)style / 2; i > 0; i--) chosen = at(chosen).next;
    return node(chosen, style);
}

Placed Setter::symbol(char16_t cp, MathFont font, float size, bool upright, bool overlaps) {
    Placed p{.from = mark()};
    const auto m = math_metrics(font, cp);
    if (!m) { failed_ = true; p.to = p.from; return p; }
    const float italic = upright ? 0 : m->italic * size;
    out_.glyphs.push_back({cp, font, 0, 0, size});
    p = {.width = overlaps ? 0 : m->width * size + italic, .height = m->height * size, .depth = m->depth * size, .italic = italic, .skew = m->skew * size, .from = p.from, .to = mark()};
    return p;
}

// ---- Rows ----

MathClass Setter::next_class(MathIndex i, MathClass end) const {
    for (i = at(i).next; i != kNoMath; i = at(i).next) if (!is_blank(at(i))) return at(i).kind == MathKind::Middle ? MathClass::Ord : at(i).cls;
    return end;
}

Placed Setter::row(MathIndex first, MathStyle style, MathClass before, MathClass after) {
    Placed all{.from = mark()};
    MathClass previous = before;
    const uint8_t text_size = text_size_;
    uint32_t color = kInheritColor;
    Mark colored_from = all.from;
    const auto end_color = [&] {
        if (color == kHiddenColor) erase(colored_from);
        else if (color != kInheritColor) paint(colored_from, color);
    };
    for (MathIndex i = first; i != kNoMath && !failed_; i = at(i).next) {
        const MathNode &n = at(i);
        if (n.kind == MathKind::Style) { style = n.style; continue; }
        if (n.kind == MathKind::Size) { text_size_ = n.level; continue; }
        if (n.kind == MathKind::Paint) {
            end_color();
            color = n.color;
            colored_from = mark();
            continue;
        }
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
    end_color();
    text_size_ = text_size;
    finish(all);
    return all;
}

// ---- Fences ----

Placed Setter::fence(char16_t cp, MathStyle style) {
    constexpr float kFactor = 0.901f * 2, kShortfall = 0.5f; // how much of the contents has to be covered
    const float size = size_of(style), axis = kAxis * size, reach = std::max(fence_height_ - axis, fence_depth_ + axis);
    if (!cp) return nothing(kNullDelimiter);
    return delimiter([&] { return fit_delimiter(cp, std::max(reach * kFactor, 2 * reach - kShortfall), size, true, out_); });
}

Placed Setter::fenced(const MathNode &n, MathStyle style) {
    const Mark from = mark();
    const float outer_height = fence_height_, outer_depth = fence_depth_;
    fence_height_ = fence_depth_ = 0;
    const Placed measured = row(n.first, style, MathClass::Open, MathClass::Close);
    erase(from);
    fence_height_ = measured.height;
    fence_depth_ = measured.depth;
    const Placed left = fence(n.cp, style), inside = measured_again(n, style, measured), right = fence(n.right, style);
    fence_height_ = outer_height;
    fence_depth_ = outer_depth;
    move(inside, left.width, 0);
    move(right, left.width + inside.width, 0);
    return {.width = left.width + inside.width + right.width, .height = std::max({left.height, inside.height, right.height}), .depth = std::max({left.depth, inside.depth, right.depth}), .from = from, .to = mark()};
}

Placed Setter::measured_again(const MathNode &n, MathStyle style, const Placed &measured) { // now that the size of \middle is known
    if (++passes_ > kMaxPasses) { failed_ = true; return measured; } // each level of fences doubles the work
    return row(n.first, style, MathClass::Open, MathClass::Close);
}

// ---- Fractions, rule 15 ----

Placed Setter::fraction(const MathNode &n, MathStyle style, MathStyle around) {
    const Mark from = mark();
    const float size = size_of(style), axis = kAxis * size;
    const FontParameters &f = parameters(style);
    Placed over = node(n.first, numerator(style));
    if (n.level) { // \cfrac: as high as a line at least
        constexpr float kLineHeight = 0.85f, kLineDepth = 0.35f;
        over.height = std::max(over.height, kLineHeight * size);
        over.depth = std::max(over.depth, kLineDepth * size);
    }
    const Placed under = node(n.second, denominator(style));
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
    const auto side = [&](char16_t cp) { return cp ? delimiter([&] { return fit_delimiter(cp, delimiter_height, size, true, out_); }) : nothing(kNullDelimiter); };
    const Placed left = side(n.cp), right = n.level ? nothing() : side(n.right);
    move(over, left.width + (width - over.width) / 2, -up);
    move(under, left.width + (width - under.width) / 2, down);
    move(right, left.width + width, 0);
    if (n.bar) out_.bars.push_back({left.width, -axis - rule / 2, width, rule});
    return {.width = left.width + width + right.width, .height = std::max({up + over.height, left.height, right.height}), .depth = std::max({down + under.depth, left.depth, right.depth}), .from = from, .to = mark()};
}

// ---- Roots, rule 11 ----

Placed Setter::root(const MathNode &n, MathStyle style) {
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
    const Placed index = node(n.second, MathStyle::ScriptScript);
    const float raise = kIndexRaise * (all.height - all.depth), shift = index.width + (kIndexBefore + kIndexAfter) * size;
    move(all, shift, 0);
    move(index, kIndexBefore * size, -raise);
    all.width += shift;
    all.height = std::max(all.height, raise + index.height);
    finish(all);
    return all;
}

// ---- Operators and scripts, rules 13 and 18 ----

Placed Setter::big_operator(const MathNode &n, MathStyle style) {
    Placed p = symbol(n.cp, is_display(style) && !n.level ? MathFont::Size2 : MathFont::Size1, size_of(style));
    move(p, 0, centering(p, style));
    return p;
}

Placed Setter::scripts(const MathNode &n, MathStyle style) {
    const MathNode *const base = n.first == kNoMath ? nullptr : &at(n.first);
    if (base && (base->always_limits || (base->limits && is_display(style)))) return with_limits(n, *base, style);
    if (base && base->kind == MathKind::Wide && base->cls == MathClass::Inner && (base->below ? n.second : n.third) == kNoMath) return brace(*base, base->below ? n.third : n.second, style);
    if (base && base->kind == MathKind::Wide && base->cls != MathClass::Inner && !base->below) {
        const MathNode *const letter = single_letter(base->first);
        const float italic = letter ? math_metrics(letter->font, letter->cp).value_or(MathMetrics{}).italic * size_of(style) : 0;
        return beside(n, wide(*base, style), letter != nullptr, italic, style);
    }
    if (base && base->kind == MathKind::Accent && single_letter(base->first)) { // the accent does not raise the exponent
        const Placed letter = node(base->first, style);
        return accent(*base, style, beside(n, letter, true, letter.italic, style), letter.width);
    }
    const Placed p = node(n.first, style);
    const bool leans = base && (base->kind == MathKind::Symbol || base->kind == MathKind::BigOp);
    return beside(n, p, single_letter(n.first) != nullptr, leans ? p.italic : 0, style);
}

Placed Setter::beside(const MathNode &n, const Placed &base, bool is_letter, float italic, MathStyle style) {
    const FontParameters &f = parameters(style);
    const float size = size_of(style), x_height = kXHeight * size;
    const MathStyle up_style = above(style), down_style = below(style);
    const bool has_up = n.second != kNoMath, has_down = n.third != kNoMath;
    const Placed up = node(n.second, up_style), down = node(n.third, down_style);
    float raise = is_letter ? 0 : base.height - parameters(up_style).sup_drop * size_of(up_style);
    float drop = is_letter ? 0 : base.depth + parameters(down_style).sub_drop * size_of(down_style);
    const float least_raise = size * (style == MathStyle::Display ? f.sup1 : is_cramped(style) ? f.sup3 : f.sup2);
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

Placed Setter::with_limits(const MathNode &n, const MathNode &base, MathStyle style) {
    const FontParameters &f = parameters(style);
    const float size = size_of(style);
    const Placed middle = node(n.first, style), up = node(n.second, above(style)), down = node(n.third, below(style));
    const bool has_up = n.second != kNoMath, has_down = n.third != kNoMath, is_symbol = is_centred(base);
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

Placed Setter::accent(const MathNode &n, MathStyle style, Placed base, float centre_width) {
    const float size = size_of(style);
    const MathNode *const letter = single_letter(n.first);
    const float letter_height = letter ? math_metrics(letter->font, letter->cp).value_or(MathMetrics{}).height * size : base.height;
    const Placed mark_above = symbol(n.cp, n.font, size, true);
    if (n.cp == kCedilla) {
        move(mark_above, (base.width - mark_above.width) / 2, base.depth);
        base.depth += mark_above.depth;
        finish(base);
        return base;
    }
    const float raise = letter_height - std::min(letter_height, kXHeight * size) + mark_above.depth;
    const float centre = (centre_width < 0 ? base.width : centre_width) / 2 + (letter ? base.skew : 0);
    const float drawn_left = n.cp == kVector ? mark_above.width : 0; // this letter lies left of its origin
    move(mark_above, centre - mark_above.width / 2 + drawn_left, -raise);
    base.height = std::max(base.height, raise + mark_above.height);
    base.italic = 0;
    finish(base);
    return base;
}

Placed Setter::line_beside(const MathNode &n, MathStyle style, bool over) {
    const float rule = parameters(style).rule * size_of(style);
    Placed p = node(n.first, over ? cramped(style) : style);
    out_.bars.push_back({0, over ? -p.height - 4 * rule : p.depth + 3 * rule, p.width, rule});
    (over ? p.height : p.depth) += 5 * rule;
    p.italic = 0;
    finish(p);
    return p;
}

std::optional<Formula> set_math(std::string_view latex, bool display) {
    const MathTree tree = parse_math(latex);
    if (tree.root == kNoMath) return {};
    return Setter(tree).run(display);
}
