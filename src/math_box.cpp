// What is not in Appendix G: arrows with labels, braces, boxes, strokes and room.
#include "math_setter.h"
#include "math_stretch.h"

#include <utility>

namespace {

uint32_t readable_on(uint32_t fill) { // black or white
    constexpr uint32_t kBlack = 0xFF000000, kWhite = 0xFFFFFFFF, kRedWeight = 299, kGreenWeight = 587, kBlueWeight = 114, kMiddle = 128 * 1000;
    const uint32_t brightness = (fill >> 16 & 0xFF) * kRedWeight + (fill >> 8 & 0xFF) * kGreenWeight + (fill & 0xFF) * kBlueWeight;
    return brightness < kMiddle ? kWhite : kBlack;
}

} // namespace

Placed Setter::arrow(const MathNode &n, MathStyle style) {
    constexpr float kPadding = 0.5f, kGap = 0.111f, kFreeDepth = 0.25f; // labels that reach less far down need not go higher
    const Mark from = mark();
    const float size = size_of(style), axis = kAxis * size;
    const Placed up = node(n.first, above(style)), down = node(n.second, below(style));
    const bool has_down = n.second != kNoMath;
    const StretchShape shape = stretch_shape(n.stretch, 0);
    const float half = shape.height * size / 2, width = std::max({shape.least_width * size, up.width + 2 * kPadding * size_of(above(style)), has_down ? down.width + 2 * kPadding * size_of(below(style)) : 0});
    const float raise = axis + half + kGap * size + (up.depth > kFreeDepth * size || n.stretch == MathStretch::LeftEquilibrium ? up.depth : 0), drop = half - axis + kGap * size + down.height;
    move(up, (width - up.width) / 2, -raise);
    move(down, (width - down.width) / 2, drop);
    Placed drawn{.from = mark()};
    draw_stretch(n.stretch, width, size, out_);
    finish(drawn);
    move(drawn, 0, -axis);
    return {.width = width, .height = std::max(raise + up.height, axis + half), .depth = std::max(half - axis, has_down ? drop + down.depth : 0), .from = from, .to = mark()};
}

Placed Setter::brace(const MathNode &n, MathIndex label_node, MathStyle style) {
    constexpr float kGap = 0.1f, kLabelGap = 0.2f;
    const Mark from = mark();
    const float size = size_of(style);
    const uint8_t text_size = std::exchange(text_size_, kNormalSize); // as in KaTeX, whatever is around
    const Placed inside = node(n.first, MathStyle::Display);
    text_size_ = text_size;
    const Placed label = node(label_node, n.below ? below(style) : above(style));
    const StretchShape shape = stretch_shape(n.stretch, 0);
    const float height = shape.height * size, brace_width = std::max(inside.width, shape.least_width * size), width = std::max(brace_width, label.width);
    Placed drawn{.from = mark()};
    draw_stretch(n.stretch, brace_width, size, out_);
    finish(drawn);
    const float middle = kGap * size + height / 2, reach = kGap * size + height, label_reach = label_node == kNoMath ? 0 : kLabelGap * size + label.height + label.depth;
    move(inside, (width - inside.width) / 2, 0);
    move(drawn, (width - brace_width) / 2, n.below ? inside.depth + middle : -inside.height - middle);
    move(label, (width - label.width) / 2, n.below ? inside.depth + reach + kLabelGap * size + label.height : -inside.height - reach - kLabelGap * size - label.depth);
    return {.width = width, .height = inside.height + (n.below ? 0 : reach + label_reach), .depth = inside.depth + (n.below ? reach + label_reach : 0), .from = from, .to = mark()};
}

Placed Setter::wide(const MathNode &n, MathStyle style) {
    constexpr float kLeastWidth = 0.888f, kTildeGap = 0.12f;
    const Mark from = mark();
    const float size = size_of(style);
    const Placed inside = node(n.first, n.below ? style : cramped(style));
    const bool is_hat = n.stretch == MathStretch::Hat || n.stretch == MathStretch::Tilde;
    int symbols = 1;
    if (at(n.first).kind == MathKind::Row) {
        symbols = 0;
        for (MathIndex i = at(n.first).first; i != kNoMath; i = at(i).next) symbols++;
    }
    const float height = stretch_shape(n.stretch, symbols).height * size, gap = n.below && is_hat ? kTildeGap * size : 0;
    const float lean = is_hat && !n.below && single_letter(n.first) ? 2 * inside.skew : 0; // room left free on the left
    const float width = is_hat ? inside.width : std::max(inside.width, kLeastWidth * size);
    Placed drawn{.from = mark()};
    draw_stretch(n.stretch, width - lean, size, out_);
    finish(drawn);
    move(inside, (width - inside.width) / 2, 0);
    move(drawn, lean, n.below ? inside.depth + gap + height / 2 : -inside.height - height / 2);
    return {.width = width, .height = inside.height + (n.below ? 0 : height), .depth = inside.depth + (n.below ? gap + height : 0), .from = from, .to = mark()};
}

Placed Setter::box(const MathNode &n, MathStyle style) {
    const float axis = kAxis * size_of(style);
    Placed p = node(n.first, style);
    const float raise = n.level & MathBox::kOnAxis ? axis - (p.height - p.depth) / 2 : measure(n.raise, style);
    const float shift = n.level & MathBox::kToTheLeft ? -p.width : n.level & MathBox::kToBothSides ? -p.width / 2 : 0;
    move(p, shift, -raise);
    p.height += raise;
    p.depth -= raise;
    if (n.level & MathBox::kNoWidth) p.width = 0;
    if (n.level & MathBox::kNoHeight) p.height = 0;
    if (n.level & MathBox::kNoDepth) p.depth = 0;
    p.italic = p.skew = 0;
    return p;
}

Placed Setter::enclosed(const MathNode &n, MathStyle style) {
    constexpr float kPadding = 0.3f, kLine = 0.04f, kStroke = 0.046f, kStrikeThickness = 0.08f, kReach = 0.2f; // of strokes beyond what they cancel
    const float size = size_of(style);
    const Mark from = mark();
    const bool boxed = n.enclosure == MathEnclosure::Frame || n.enclosure == MathEnclosure::Fill, filled = n.color != kInheritColor;
    if (filled) out_.bars.push_back({.color = n.color}); // measured below, but drawn first
    Placed p = node(n.first, style);
    if (filled) paint(from, readable_on(n.color)); // the text of a dark theme would be lost on yellow
    if (boxed) {
        const float line = n.enclosure == MathEnclosure::Frame ? kLine * size : 0, side = kPadding * size, end = side + line;
        move(p, side, 0);
        const float width = p.width + 2 * side, height = p.height + end, depth = p.depth + end;
        if (filled) out_.bars[from.bars] = {0, -height, width, height + depth, n.color};
        if (line > 0) for (const MathBar &b : {MathBar{0, -height, width, line}, {0, depth - line, width, line}, {0, -height, line, height + depth}, {width - line, -height, line, height + depth}}) out_.bars.push_back({b.x, b.y, b.width, b.height, n.line_color});
        return {.width = width, .height = height, .depth = depth, .from = from, .to = mark()};
    }
    if (n.enclosure == MathEnclosure::Strike) out_.bars.push_back({0, -(kXHeight / 2 + kStrikeThickness / 2) * size, p.width, kStrikeThickness * size});
    else {
        const bool letter = single_letter(n.first) != nullptr;
        const float beside = letter ? 0 : kReach * size, beyond = letter ? kReach * size : 0, left = -beside, right = p.width + beside, top = -p.height - beyond, bottom = p.depth + beyond;
        if (n.enclosure != MathEnclosure::BackCancel) out_.lines.push_back({left, bottom, right, top, kStroke * size});
        if (n.enclosure != MathEnclosure::Cancel) out_.lines.push_back({left, top, right, bottom, kStroke * size});
    }
    p.italic = 0;
    finish(p);
    return p;
}

Placed Setter::rule(const MathNode &n, MathStyle style) {
    const Mark from = mark();
    const float width = measure(n.length, style), height = measure(n.height, style), raise = measure(n.raise, style);
    if (width > 0 && height > 0) out_.bars.push_back({0, -raise - height, width, height});
    return {.width = width, .height = height + raise, .depth = -raise, .from = from, .to = mark()};
}
