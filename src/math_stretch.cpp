// See math_stretch.h. The proportions are those of KaTeX's stretchy.ts and svgGeometry.ts.
#include "math_stretch.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float kAxis = 0.25f, kStroke = 0.04f;
constexpr float kPairDistance = 0.097f; // of each of two parallel strokes from the middle
constexpr float kArrowDistance = 0.19f; // the same for whole arrows

struct Pen { // draws in units of `size`
    float width, size;
    Formula &out;

    void bar(float left, float top, float right, float bottom) const { if (right > left) out.bars.push_back({left * size, top * size, (right - left) * size, (bottom - top) * size}); }
    void stroke(float left, float right, float y) const { bar(left, y - kStroke / 2, right, y + kStroke / 2); }

    // The letter gives the head; `left` and `right` are the ends of the whole arrow.
    void arrow(char16_t cp, bool to_the_right, float left, float right, float y, bool twofold = false, MathFont font = MathFont::Main) const {
        const float length = right - left, scale = std::min(1.0f, length), middle = left + length / 2;
        out.glyphs.push_back({cp, font, (to_the_right ? right - scale : left) * size, (y + kAxis * scale) * size, scale * size});
        const float from = to_the_right ? left : std::min(middle, left + scale / 2), to = to_the_right ? std::max(middle, right - scale / 2) : right;
        if (!twofold) return stroke(from, to, y);
        for (const float side : {-kPairDistance, kPairDistance}) stroke(from, to, y + side * scale);
    }

    void brace(bool over) const {
        constexpr float kPiece = 0.45f, kPieces = 4, kThickness = 0.12f, kReach = 0.333f, kTail = 0.213f;
        constexpr char16_t kFallingLeft = 0xE150, kFallingRight = 0xE151, kRisingLeft = 0xE152, kRisingRight = 0xE153; // by where their thin ends are
        const float scale = std::min(1.0f, width / (kPieces * kPiece)), piece = kPiece * scale, middle = width / 2;
        const float baseline = (kReach - kTail) / 2 * scale; // the letters reach further up than down
        const auto put = [&](char16_t cp, float x) { out.glyphs.push_back({cp, MathFont::Size4, x * size, baseline * size, scale * size}); };
        put(over ? kFallingLeft : kRisingLeft, 0);
        put(over ? kRisingRight : kFallingRight, middle - piece);
        put(over ? kRisingLeft : kFallingLeft, middle);
        put(over ? kFallingRight : kRisingRight, width - piece);
        const float top = baseline - kThickness * scale;
        bar(piece, top, middle - piece, baseline);
        bar(middle + piece, top, width - piece, baseline);
    }

    void bracket(bool over) const {
        constexpr float kThickness = 0.12f, kLeg = 0.41f;
        const float top = over ? -kLeg / 2 : kLeg / 2 - kThickness;
        bar(0, top, width, top + kThickness);
        const float from = over ? top + kThickness : -kLeg / 2, to = over ? kLeg / 2 : top;
        bar(0, from, kThickness, to);
        bar(width - kThickness, from, width, to);
    }

    void hat(char16_t cp, float ink_middle) const { // the widest letter that is not wider than what it covers
        const std::pair<MathFont, float> kLetters[] = {{MathFont::Size4, 1.8889f}, {MathFont::Size3, 1.4445f}, {MathFont::Size2, 1.0f}, {MathFont::Size1, 0.5556f}};
        const auto fits = std::ranges::find_if(kLetters, [&](const auto &l) { return l.second <= width; });
        const auto &[font, letter_width] = fits == std::end(kLetters) ? kLetters[std::size(kLetters) - 1] : *fits;
        out.glyphs.push_back({cp, font, (width + letter_width) / 2 * size, ink_middle * size, size}); // these letters lie left of their origin
    }
};

} // namespace

StretchShape stretch_shape(MathStretch kind, int covered_symbols) {
    constexpr float kLeast = 0.888f, kLeastPair = 1.75f;
    constexpr int kManySymbols = 5;
    using enum MathStretch;
    switch (kind) {
        case Right:
        case Left: return {0.522f, 1.469f};
        case LeftRight: return {0.522f, kLeastPair};
        case DoubleRight:
        case DoubleLeft: return {0.56f, 1.526f};
        case DoubleLeftRight: return {0.56f, kLeastPair};
        case HarpoonRightUp:
        case HarpoonRightDown:
        case HarpoonLeftUp:
        case HarpoonLeftDown:
        case LineSegment: return {0.522f, kLeast};
        case TwoHeadRight:
        case TwoHeadLeft:
        case LongEqual: return {0.334f, kLeast};
        case MapsTo: return {0.522f, 1.5f};
        case RightLeftHarpoons:
        case LeftRightHarpoons:
        case RightEquilibrium:
        case LeftEquilibrium: return {0.716f, kLeastPair};
        case RightLeftArrows: return {0.901f, kLeastPair};
        case ToFrom: return {0.528f, kLeastPair};
        case OverBrace:
        case UnderBrace: return {0.548f, 1.6f};
        case OverBracket: return {0.44f, 1.6f};
        case UnderBracket: return {0.41f, 1.6f};
        case Hat: return {covered_symbols > kManySymbols ? 0.42f : covered_symbols > 1 ? 0.3f : 0.24f, 0};
        case Tilde: return {covered_symbols > kManySymbols ? 0.34f : covered_symbols > 3 ? 0.3f : covered_symbols > 1 ? 0.286f : 0.26f, 0};
    }
    return {};
}

void draw_stretch(MathStretch kind, float width, float size, Formula &out) {
    constexpr float kInset = 0.5f; // of the shorter of two strokes
    constexpr float kHatMiddle = 0.668f, kTildeMiddle = 0.68f;
    const Pen pen{width / size, size, out};
    const float all = pen.width;
    using enum MathStretch;
    switch (kind) {
        case Right: return pen.arrow(u'→', true, 0, all, 0);
        case Left: return pen.arrow(u'←', false, 0, all, 0);
        case LeftRight:
            pen.arrow(u'←', false, 0, all, 0);
            return pen.arrow(u'→', true, 0, all, 0);
        case DoubleRight: return pen.arrow(u'⇒', true, 0, all, 0, true);
        case DoubleLeft: return pen.arrow(u'⇐', false, 0, all, 0, true);
        case DoubleLeftRight: { // whose strokes must not run into the heads
            constexpr float kHead = 0.5f;
            for (const float side : {-kPairDistance, kPairDistance}) pen.stroke(kHead, all - kHead, side);
            out.glyphs.push_back({u'⇐', MathFont::Main, 0, kAxis * size, size});
            out.glyphs.push_back({u'⇒', MathFont::Main, (all - 1) * size, kAxis * size, size});
            return;
        }
        case HarpoonRightUp: return pen.arrow(u'⇀', true, 0, all, 0);
        case HarpoonRightDown: return pen.arrow(u'⇁', true, 0, all, 0);
        case HarpoonLeftUp: return pen.arrow(u'↼', false, 0, all, 0);
        case HarpoonLeftDown: return pen.arrow(u'↽', false, 0, all, 0);
        case TwoHeadRight: return pen.arrow(u'↠', true, 0, all, 0, false, MathFont::Ams);
        case TwoHeadLeft: return pen.arrow(u'↞', false, 0, all, 0, false, MathFont::Ams);
        case MapsTo: {
            constexpr float kFoot = 0.187f;
            pen.bar(0, -kFoot, kStroke, kFoot);
            return pen.arrow(u'→', true, 0, all, 0);
        }
        case LongEqual:
            for (const float side : {-kPairDistance, kPairDistance}) pen.stroke(0, all, side);
            return;
        case RightLeftHarpoons:
            pen.arrow(u'⇀', true, 0, all, -kPairDistance);
            return pen.arrow(u'↽', false, 0, all, kPairDistance);
        case LeftRightHarpoons:
            pen.arrow(u'↼', false, 0, all, -kPairDistance);
            return pen.arrow(u'⇁', true, 0, all, kPairDistance);
        case RightEquilibrium:
            pen.arrow(u'⇀', true, 0, all, -kPairDistance);
            return pen.arrow(u'↽', false, kInset, all - kInset, kPairDistance);
        case LeftEquilibrium:
            pen.arrow(u'⇀', true, kInset, all - kInset, -kPairDistance);
            return pen.arrow(u'↽', false, 0, all, kPairDistance);
        case RightLeftArrows:
        case ToFrom: {
            const float distance = kind == ToFrom ? kPairDistance : kArrowDistance;
            pen.arrow(u'→', true, 0, all, -distance);
            return pen.arrow(u'←', false, 0, all, distance);
        }
        case OverBrace: return pen.brace(true);
        case UnderBrace: return pen.brace(false);
        case OverBracket: return pen.bracket(true);
        case UnderBracket: return pen.bracket(false);
        case LineSegment: {
            constexpr float kFoot = 0.167f;
            pen.bar(0, -kFoot, kStroke, kFoot);
            pen.bar(all - kStroke, -kFoot, all, kFoot);
            return pen.stroke(0, all, 0);
        }
        case Hat: return pen.hat(0x302, kHatMiddle);
        case Tilde: return pen.hat(0x303, kTildeMiddle);
    }
}
