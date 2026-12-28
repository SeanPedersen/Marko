// Labels, buttons and text fields shared by all parts of the interface.
#include "app.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kIconSize = 15;
constexpr Color kWhite = 0xFFFFFFFF;

} // namespace

float App::label_width(std::string_view text, Face face, float size) {
    float width = 0;
    char32_t previous = 0;
    for (size_t at = 0; at < text.size();) {
        const Decoded d = fonts_.next_char(text, at);
        width += char_advance(fonts_, face, size, d.cp, previous);
        previous = d.cp;
        at += d.length;
    }
    return width;
}

float App::draw_label(Canvas &canvas, std::string_view text, float x, float baseline, float max_width, Face face, float size, Color color) {
    constexpr char32_t kEllipsis = U'…';
    const float start = x, limit = x + max_width - fonts_.advance(face, size, kEllipsis);
    const auto draw_char = [&](char32_t cp, float advance, float shift = 0) {
        const float left = std::floor(x + shift);
        fonts_.glyph(face, size, cp, x + shift - left).draw(canvas, (int)left, (int)std::lround(baseline), color);
        x += advance;
    };
    char32_t previous = 0;
    float rest = -1; // width of what is left; measured only when the end comes near
    for (size_t at = 0; at < text.size();) {
        const Decoded d = fonts_.next_char(text, at);
        const float advance = char_advance(fonts_, face, size, d.cp, previous);
        if (rest < 0 && x + advance > limit) rest = label_width(text.substr(at), face, size);
        if (rest >= 0 && x + rest > start + max_width + 0.5f) { draw_char(kEllipsis, 0); return max_width; }
        if (rest >= 0) rest = std::max(0.0f, rest - advance);
        at += d.length;
        if (advance > 0) draw_char(d.cp, advance, kerning_shift(fonts_, face, size, d.cp, previous));
        previous = d.cp;
    }
    return x - start;
}

void App::draw_label_in(Canvas &canvas, std::string_view text, const Rect &area, Face face, float size, Color color) {
    draw_label(canvas, text, area.x, area.y + fonts_.baseline(face, size, area.h), area.w, face, size, color);
}

// Returns the right edge, where the next button can start.
float App::text_button(Canvas &canvas, std::string_view label, float x, float y, float height, const Hit &hit, bool active, Face face, bool enabled) {
    const float size = px(kUiTextSize), padding = px(9), text_width = label_width(label, face, size);
    const Rect r{x, y, text_width + 2 * padding, height};
    if (active || (enabled && hovered(r))) canvas.fill_round(r, px(6), theme()[active ? Role::Active : Role::Hover]);
    draw_label(canvas, label, x + padding, y + fonts_.baseline(face, size, height), text_width + padding, face, size, with_alpha(theme()[active ? Role::Accent : Role::Secondary], enabled ? 1 : 0.35f));
    hits_.push_back({enabled ? hit.action : Action::Blocked, hit.index, r, hit.tip});
    return x + r.w;
}

void App::icon_button(Canvas &canvas, const Rect &rect, const IconButton &button) {
    const bool lit = button.enabled && hovered(rect);
    if (lit || button.active) canvas.fill_round(rect, px(6), theme()[lit && button.danger ? Role::Danger : button.active ? Role::Active : Role::Hover]);
    const Color color = lit && button.danger ? kWhite : theme()[button.active ? Role::Accent : lit ? Role::Text : Role::Secondary];
    draw_icon(canvas, button.icon, rect, px(kIconSize), button.enabled ? color : with_alpha(color, 0.35f));
    hits_.push_back({button.enabled ? button.action : Action::Blocked, button.index, rect, button.tip});
}

size_t App::field_offset_at(Field which, float x) {
    const std::string_view content = field(which).text;
    const float size = px(kUiTextSize), target = x + field(which).scroll;
    float left = 0;
    for (size_t at = 0; at < content.size();) {
        const size_t next = next_cluster(content, at);
        const float right = label_width(content.substr(0, next), Face::Sans, size);
        if (target < (left + right) / 2) return at;
        left = right;
        at = next;
    }
    return content.size();
}

// Text that is too long scrolls, but only as far as the caret needs to be visible.
void App::draw_field(Canvas &canvas, Field which, const Rect &area, std::string_view hint) {
    TextField &f = field(which);
    const float size = px(kUiTextSize), line = std::max(1.0f, std::round(px(1))), inset = px(5);
    const auto x_of = [&](size_t offset) { return label_width(std::string_view(f.text).substr(0, offset), Face::Sans, size); };
    const float caret = x_of(f.caret), room = area.w - 2 * line, longest = std::max(0.0f, x_of(f.text.size()) - room);
    f.scroll = std::clamp(std::clamp(f.scroll, std::max(0.0f, caret - room), std::max(caret, 0.0f)), 0.0f, longest);
    const float left = area.x - f.scroll;
    const Canvas clip = canvas;
    hits_.push_back({Action::FocusField, (uint32_t)which, {area.x - px(kFieldMargin), area.y, area.w + 2 * px(kFieldMargin), area.h}, {}});
    canvas.set_clip({std::max(area.x, (float)clip.clip_x0), std::max(area.y, (float)clip.clip_y0), area.w, std::min(area.h, (float)clip.clip_y1 - area.y)});
    if (f.text.empty()) draw_label_in(canvas, hint, area, Face::Sans, size, theme()[Role::Muted]);
    if (field_ == which && f.caret != f.anchor) {
        const float a = left + x_of(f.anchor), b = left + caret;
        canvas.fill({std::min(a, b), area.y + inset, std::abs(b - a), area.h - 2 * inset}, theme()[Role::Selection]);
    }
    draw_label(canvas, f.text, left, area.y + fonts_.baseline(Face::Sans, size, area.h), 1e6f, Face::Sans, size, theme()[Role::Text]);
    if (field_ == which) canvas.fill({std::round(left + caret), area.y + inset, line, area.h - 2 * inset}, theme()[Role::Accent]);
    canvas = clip;
}

Color App::git_color(GitState state) const {
    constexpr Color kChanged = 0xFFD29922, kNew = 0xFF3FB950, kProblem = 0xFFF85149;
    switch (state) {
        case GitState::None: return theme()[Role::Secondary];
        case GitState::Modified: return kChanged;
        case GitState::Deleted:
        case GitState::Conflicted: return kProblem;
        default: return kNew;
    }
}

void App::draw_popup(Canvas &canvas, const Rect &area, float radius) {
    constexpr Color kShadow = 0x18000000;
    for (const float spread : {6.0f, 3.0f}) canvas.fill_round({area.x - px(spread), area.y - px(spread) + px(3), area.w + 2 * px(spread), area.h + 2 * px(spread)}, radius + px(spread), kShadow);
    canvas.fill_round({area.x - 1, area.y - 1, area.w + 2, area.h + 2}, radius + 1, theme()[Role::BorderStrong] | 0xFF000000);
    canvas.fill_round(area, radius, theme()[Role::Surface]);
}

void App::cover(Action when_clicked) {
    hits_.clear();
    hits_.push_back({when_clicked, 0, {0, 0, (float)width_, (float)height_}, {}});
}
