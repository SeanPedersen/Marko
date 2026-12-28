// See math_delimiter.h. The numbers are those of KaTeX's delimiter.ts and svgGeometry.ts.
#include "math_delimiter.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

constexpr float kAxis = 0.25f;
constexpr float kScriptScript = 0.5f, kScript = 0.7f;
constexpr float kOverlap = 0.05f; // of bars with the letters they continue, whose ends are just as straight
constexpr std::u16string_view kStacksWhenLarge = u"()[]{}⌊⌋⌈⌉√", kNeverStacks = u"⟨⟩/\\";
constexpr float kLargeHeights[] = {1.2f, 1.8f, 2.4f, 3.0f};

struct Stroke { float left = 0, right = 0; };
struct Pieces { char16_t cp, top, middle, bottom, repeat; MathFont font; Stroke stroke, second; }; // 0: only bars there

constexpr Stroke kBracketLeft{0.319f, 0.403f}, kBracketRight{0.263f, 0.347f}, kBrace{0.384f, 0.504f}, kArrow{0.312f, 0.355f}, kDoubleArrow{0.257f, 0.300f}, kDoubleArrowRight{0.478f, 0.521f};
constexpr Pieces kPieces[] = {
    {u'(', u'⎛', 0, u'⎝', u'⎜', MathFont::Size4, {0.291f, 0.417f}, {}}, {u')', u'⎞', 0, u'⎠', u'⎟', MathFont::Size4, {0.457f, 0.583f}, {}},
    {u'[', u'⎡', 0, u'⎣', u'⎢', MathFont::Size4, kBracketLeft, {}}, {u']', u'⎤', 0, u'⎦', u'⎥', MathFont::Size4, kBracketRight, {}},
    {u'⌊', 0, 0, u'⎣', u'⎢', MathFont::Size4, kBracketLeft, {}}, {u'⌋', 0, 0, u'⎦', u'⎥', MathFont::Size4, kBracketRight, {}},
    {u'⌈', u'⎡', 0, 0, u'⎢', MathFont::Size4, kBracketLeft, {}}, {u'⌉', u'⎤', 0, 0, u'⎥', MathFont::Size4, kBracketRight, {}},
    {u'{', u'⎧', u'⎨', u'⎩', u'⎪', MathFont::Size4, kBrace, {}}, {u'}', u'⎫', u'⎬', u'⎭', u'⎪', MathFont::Size4, kBrace, {}},
    {u'⟮', u'⎧', 0, u'⎩', u'⎪', MathFont::Size4, kBrace, {}}, {u'⟯', u'⎫', 0, u'⎭', u'⎪', MathFont::Size4, kBrace, {}},
    {u'⎰', u'⎧', 0, u'⎭', u'⎪', MathFont::Size4, kBrace, {}}, {u'⎱', u'⎫', 0, u'⎩', u'⎪', MathFont::Size4, kBrace, {}},
    {u'∣', 0, 0, 0, u'∣', MathFont::Size1, {0.145f, 0.188f}, {}}, {u'∥', 0, 0, 0, u'∥', MathFont::Size1, {0.145f, 0.188f}, {0.367f, 0.410f}},
    {u'↑', u'↑', 0, 0, u'⏐', MathFont::Size1, kArrow, {}}, {u'↓', 0, 0, u'↓', u'⏐', MathFont::Size1, kArrow, {}}, {u'↕', u'↑', 0, u'↓', u'⏐', MathFont::Size1, kArrow, {}},
    {u'⇑', u'⇑', 0, 0, u'‖', MathFont::Size1, kDoubleArrow, kDoubleArrowRight}, {u'⇓', 0, 0, u'⇓', u'‖', MathFont::Size1, kDoubleArrow, kDoubleArrowRight}, {u'⇕', u'⇑', 0, u'⇓', u'‖', MathFont::Size1, kDoubleArrow, kDoubleArrowRight}};

struct Choice { enum Kind : uint8_t { Small, Large, Stacked } kind = Stacked; float size = 1; MathFont font = MathFont::Main; int level = 0; };

Choice choose(char16_t cp, float least_height, float size) {
    constexpr float kSmall[] = {kScriptScript, kScript, 1};
    for (size_t i = size >= 1 ? 2 : size >= kScript ? 1 : 0; i < std::size(kSmall); i++)
        if (const auto m = math_metrics(MathFont::Main, cp); m && (m->height + m->depth) * kSmall[i] > least_height) return {Choice::Small, kSmall[i], MathFont::Main, 0};
    const bool never = kNeverStacks.contains(cp);
    if (!never && !kStacksWhenLarge.contains(cp)) return {};
    for (int level = 1; level <= 4; level++) {
        const auto font = (MathFont)((int)MathFont::Size1 + level - 1);
        const auto m = math_metrics(font, cp);
        if (m && (m->height + m->depth > least_height || (never && level == 4))) return {Choice::Large, 1, font, level};
    }
    return {};
}

MathPiece letter(char16_t cp, MathFont font, float size, float down, Formula &out) {
    const auto m = math_metrics(font, cp);
    if (!m) return {.valid = false};
    out.glyphs.push_back({cp, font, 0, down, size});
    return {.width = m->width * size, .height = m->height * size - down, .depth = m->depth * size + down};
}

MathPiece stack(char16_t cp, float least_height, float axis, Formula &out) {
    const Pieces *const p = std::ranges::find(kPieces, cp, &Pieces::cp);
    if (p == std::end(kPieces)) return {.valid = false};
    const auto measured = [&](char16_t piece) { return math_metrics(p->font, piece ? piece : p->repeat).value_or(MathMetrics{}); };
    const auto high = [](const MathMetrics &m) { return m.height + m.depth; };
    const MathMetrics top = measured(p->top), bottom = measured(p->bottom), repeat = measured(p->repeat), middle = p->middle ? measured(p->middle) : MathMetrics{};
    const float fixed = high(top) + high(bottom) + high(middle), step = high(repeat) * (p->middle ? 2.0f : 1.0f);
    const float total = fixed + std::max(0.0f, std::ceil((least_height - fixed) / step)) * step;
    const float depth = total / 2 - axis, upper = depth - total; // the ends, below the baseline

    const auto bars = [&](float from, float to) {
        for (const Stroke &s : {p->stroke, p->second}) if (s.right > 0 && to > from) out.bars.push_back({s.left, from, s.right - s.left, to - from});
    };
    if (p->top) out.glyphs.push_back({p->top, p->font, 0, upper + top.height, 1});
    if (p->bottom) out.glyphs.push_back({p->bottom, p->font, 0, depth - bottom.depth, 1});
    const float from = p->top ? upper + high(top) - kOverlap : upper, to = p->bottom ? depth - high(bottom) + kOverlap : depth;
    if (p->middle) {
        const float middle_top = (upper + high(top) + depth - high(bottom) - high(middle)) / 2;
        out.glyphs.push_back({p->middle, p->font, 0, middle_top + middle.height, 1});
        bars(from, middle_top + kOverlap);
        bars(middle_top + high(middle) - kOverlap, to);
    } else bars(from, to);
    return {.width = std::max({top.width, bottom.width, repeat.width}), .height = -upper, .depth = depth};
}

} // namespace

MathPiece fit_delimiter(char16_t cp, float least_height, float size, bool centered, Formula &out) {
    const Choice choice = choose(cp, least_height, size);
    if (choice.kind == Choice::Stacked) return stack(cp, least_height, centered ? kAxis * size : kAxis, out);
    return letter(cp, choice.font, choice.size, centered ? (choice.size - size) * kAxis : 0, out);
}

MathPiece sized_delimiter(char16_t cp, int level, float, Formula &out) {
    if (kNeverStacks.contains(cp) || kStacksWhenLarge.contains(cp)) return letter(cp, (MathFont)((int)MathFont::Size1 + level - 1), 1, 0, out);
    return stack(cp, kLargeHeights[level - 1], kAxis, out);
}

RootSign fit_root_sign(float least_height, float size, Formula &out) {
    constexpr char16_t kRoot = u'√';
    constexpr float kRule = 0.04f, kTallWidth = 1.056f, kTallStroke = 0.702f;
    const Choice choice = choose(kRoot, least_height, size);
    if (choice.kind == Choice::Stacked) { // the lower end is a letter, the rest a bar
        constexpr char16_t kLowerEnd = u'⎷';
        const MathMetrics end = math_metrics(MathFont::Size4, kLowerEnd).value_or(MathMetrics{});
        const float height = least_height;
        out.glyphs.push_back({kLowerEnd, MathFont::Size4, 0, height - end.depth, 1});
        out.bars.push_back({kTallStroke, 0, kRule, height - end.depth - end.height + kOverlap});
        return {{.width = kTallWidth, .depth = height}, kRule * size, kRule, kTallStroke};
    }
    float letter_size = 1, scale = size;
    if (choice.kind == Choice::Small) {
        const float relative = least_height / size;
        scale = relative < 1 ? 1 : relative < 1.4f ? kScript : size;
        letter_size = size / scale;
    }
    const MathMetrics m = math_metrics(choice.font, kRoot).value_or(MathMetrics{});
    out.glyphs.push_back({kRoot, choice.font, 0, m.height * letter_size, letter_size});
    return {{.width = m.width * letter_size, .depth = (m.height + m.depth) * letter_size}, kRule * scale * size, kRule * letter_size, (m.width - kRule / 2) * letter_size};
}
