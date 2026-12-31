// Draws what differs from the last commit: bars beside the text, marks along the scrollbar and the window that shows one change.
// Each kind has a shape of its own, so nobody has to tell colours apart: additions are solid, edits dashed, deletions an arrow.
#include "app.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kBarDistance = 10, kBarWidth = 4, kBarWidthHovered = 6, kArrowSize = 6; // left of the text
constexpr float kDash = 4, kDashGap = 3;
constexpr float kScrollbarMarkWidth = 3, kScrollbarArrowSize = 3;
constexpr float kClickMargin = 4;
constexpr float kPeekHeader = 34, kPeekButton = 26, kPeekGap = 6;
constexpr float kMaxPeekShare = 0.5f; // of the height of the document's area
constexpr float kPeekSignSize = 15;
constexpr float kLineTint = 0.13f, kPartTint = 0.32f;

Color change_color(ChangeKind kind) {
    constexpr Color kAdded = 0xFF2188D9, kModified = 0xFFE69F00, kDeleted = 0xFFD55E00; // blue and orange differ for every common kind of colour blindness
    return kind == ChangeKind::Added ? kAdded : kind == ChangeKind::Modified ? kModified : kDeleted;
}

std::string_view change_name(ChangeKind kind) { return kind == ChangeKind::Added ? "added" : kind == ChangeKind::Modified ? "edited" : "deleted"; }

std::string_view change_tip(ChangeKind kind) { return kind == ChangeKind::Added ? "Added  Alt+F3" : kind == ChangeKind::Modified ? "Edited  Alt+F3" : "Deleted  Alt+F3"; }

void draw_dashes(Canvas &canvas, const Rect &bar, float dash, float gap, Color color) {
    for (float y = bar.y; y < bar.y + bar.h; y += dash + gap) canvas.fill({bar.x, y, bar.w, std::min(dash, bar.y + bar.h - y)}, color);
}

void draw_arrow(Canvas &canvas, float x, float y, float size, Color color) { // points to the right
    for (float row = -size; row <= size; row++) canvas.fill({x, y + row, size + 1 - std::abs(row), 1}, color);
}

} // namespace

void App::draw_change_marks(Canvas &canvas, const Rect &viewport, float y) {
    const float left = columns().text_x - px(kBarDistance), arrow = std::round(px(kArrowSize)), margin = px(kClickMargin);
    for (uint32_t i = 0; i < change_marks_.size(); i++) {
        const ChangeMark &mark = change_marks_[i];
        const float top = std::round(y + mark.top), bottom = std::round(y + mark.bottom), reach = mark.between() ? arrow : 0;
        if (bottom + reach < viewport.y) continue;
        if (top - reach > viewport.y + viewport.h) break;
        const Rect area{left - margin, top - reach, px(kBarWidthHovered) + 2 * margin, bottom - top + 2 * reach};
        const bool lit = hovered(area) || (peek_ && peek_->change == i);
        const Color color = change_color(mark.kind);
        if (mark.between()) draw_arrow(canvas, left, top, lit ? arrow + std::round(px(1)) : arrow, color);
        else {
            const Rect bar{left, top, std::round(px(lit ? kBarWidthHovered : kBarWidth)), bottom - top};
            if (mark.kind == ChangeKind::Modified) draw_dashes(canvas, bar, std::round(px(kDash)), std::round(px(kDashGap)), color);
            else canvas.fill(bar, color);
        }
        add_clipped_hit(Action::ShowChange, i, area, viewport, change_tip(mark.kind));
    }
}

void App::draw_scrollbar_marks(Canvas &canvas) {
    const float share = viewport_height() / (viewport_height() + max_scroll()), left = content_right() - px(kScrollbarWidth), least = px(3);
    for (const ChangeMark &mark : change_marks_) {
        const float top = content_top() + (mark.top + px(kPagePadding)) * share;
        if (mark.kind == ChangeKind::Deleted) draw_arrow(canvas, left, std::round(top), std::round(px(kScrollbarArrowSize)), change_color(mark.kind));
        else canvas.fill({left, std::round(top), px(kScrollbarMarkWidth), std::max(least, std::round((mark.bottom - mark.top) * share))}, change_color(mark.kind));
    }
}

// Below the change if there is room, else above it; always inside the window.
Rect App::peek_area() const {
    const ChangeMark &mark = change_marks_[peek_->change];
    const Columns column = columns();
    const float origin = content_top() + px(kPagePadding) - scroll_, gap = px(kPeekGap);
    const float height = px(kPeekHeader) + std::min(peek_->layout.height, viewport_height() * kMaxPeekShare) + px(kPeekPadding);
    const float below = origin + mark.bottom + gap, above = origin + mark.top - gap - height, lowest = (float)height_ - gap - height;
    const float y = below > lowest && above >= content_top() ? above : below;
    return {column.text_x, std::round(std::clamp(y, content_top() + gap, std::max(content_top() + gap, lowest))), column.text_width, std::round(height)};
}

void App::draw_peek(Canvas &canvas) {
    Peek &peek = *peek_;
    const Rect box = peek_area();
    const float header = px(kPeekHeader), side = px(kPeekButton), size = px(kUiTextSize);
    draw_popup(canvas, box, px(8));
    hits_.push_back({Action::Blocked, 0, box, {}});
    float right = box.x + box.w - px(4);
    const bool several = changes_.size() > 1;
    for (const IconButton &b : {IconButton{.icon = Icon::Cross, .action = Action::ClosePeek, .tip = "Close  Escape"}, {.icon = Icon::Revert, .action = Action::RevertChange, .tip = "Revert this change"},
                                {.icon = Icon::ArrowDown, .action = Action::NextChange, .tip = "Next change  Alt+F3", .enabled = several}, {.icon = Icon::ArrowUp, .action = Action::PreviousChange, .tip = "Previous change  Shift+Alt+F3", .enabled = several}}) {
        right -= side;
        icon_button(canvas, {right, box.y + (header - side) / 2, side, side}, b);
    }
    draw_label_in(canvas, "Change " + std::to_string(peek.change + 1) + " of " + std::to_string(changes_.size()) + ": " + std::string(change_name(change_marks_[peek.change].kind)), {box.x + px(12), box.y, right - box.x - px(16), header}, Face::Bold, size, theme()[Role::Text]);

    const Rect body{box.x, box.y + header, box.w, box.h - header - px(kPeekPadding)};
    peek.scroll = std::clamp(peek.scroll, 0.0f, std::max(0.0f, peek.layout.height - body.h));
    const float y = std::round(body.y - peek.scroll), text_x = body.x + px(kPeekSignWidth);
    const TextView view{.doc = peek.doc, .layout = peek.layout, .x = text_x, .y = y, .visible = body, .clickable = false};
    canvas.set_clip(body);
    for (size_t i = peek.layout.first_block_below(peek.scroll); i < peek.layout.blocks.size() && y + peek.layout.blocks[i].y < body.y + body.h; i++) {
        const BlockLayout &place = peek.layout.blocks[i];
        const bool removed = i < peek.removed;
        const Color color = change_color(removed ? ChangeKind::Deleted : ChangeKind::Added);
        canvas.fill({body.x, y + place.y, body.w, place.height}, with_alpha(color, kLineTint));
        const Run &first = peek.layout.runs[place.first_run];
        draw_label(canvas, removed ? "−" : "+", body.x + px(8), std::round(y + first.baseline), px(kPeekSignWidth), Face::Bold, px(kPeekSignSize), theme()[Role::Text]);
        for (uint32_t r = place.first_run; r < place.last_run; r++) for (const TextRange &part : peek.changed) draw_highlight(canvas, view, peek.layout.runs[r], part, with_alpha(color, kPartTint));
    }
    draw_text(canvas, view);
    canvas.reset_clip();
}
