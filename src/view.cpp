// Draws one frame. Clickable areas are recorded while drawing, so hit testing always matches the picture.
#include "app.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <span>

namespace {

constexpr float kUiTextSize = 13, kButtonSize = 28, kOutlineRowHeight = 28;
constexpr float kChipPadding = 3;
constexpr Color kWhite = 0xFFFFFFFF;

} // namespace

void App::draw(Canvas &canvas) {
    dirty_ = false;
    hits_.clear();
    canvas.reset_clip();
    canvas.fill({0, 0, (float)width_, (float)height_}, theme()[Role::Canvas]);
    draw_document(canvas);
    draw_scrollbar(canvas);
    if (sidebar_width() > 0) draw_outline(canvas);
    draw_title_bar(canvas);
    if (editing()) draw_toolbar(canvas);
    if (find_open_) draw_find_bar(canvas);
    if (notice_until_ms_) draw_notice(canvas);
    if (dialog_ != Dialog::None) draw_dialog(canvas);
}

void App::draw_document(Canvas &canvas) {
    const Rect viewport{sidebar_width(), content_top(), (float)width_ - sidebar_width(), viewport_height()};
    canvas.set_clip(viewport);
    const float origin = std::round(content_top() + px(kPagePadding) - scroll_);
    const float top = content_top() - origin, bottom = (float)height_ - origin; // in document space
    const TextRange selected = editor_.selection();
    for (size_t i = layout_.first_block_below(top); i < layout_.blocks.size() && layout_.blocks[i].y - px(kPagePadding) < bottom; i++) {
        const BlockLayout &place = layout_.blocks[i];
        const Block &block = editor_.doc.blocks[i];
        for (uint32_t b = place.first_box; b < place.last_box; b++) {
            const Box &box = layout_.boxes[b];
            canvas.fill_round({box.rect.x, box.rect.y + origin, box.rect.w, box.rect.h}, box.radius, theme()[box.role]);
        }
        if (block.kind == BlockKind::Image) {
            const ImageRef &image = editor_.doc.images[block.first];
            const float x = std::round(sidebar_width() + ((float)width_ - sidebar_width() - image.width * place.height / image.height) / 2);
            const Bitmap &bitmap = images_.get(image.path, std::max(1, (int)std::lround(image.width * place.height / image.height)), std::max(1, (int)place.height));
            if (!bitmap.argb.empty()) canvas.image(bitmap.argb, bitmap.w, bitmap.h, (int)x, (int)std::lround(place.y + origin));
        }
        if (editing() && block.task != Task::None && place.first_box < place.last_box) {
            const Rect &box = layout_.boxes[place.first_box].rect;
            hits_.push_back({Action::Task, (uint32_t)i, {box.x, box.y + origin, box.w, box.h}});
        }
        for (uint32_t r = place.first_run; r < place.last_run; r++) {
            const Run &run = layout_.runs[r];
            if (run.top + run.height < top || run.top > bottom) continue;
            if (run.chip) {
                const float height = run.size * 1.4f;
                canvas.fill_round({run.x - px(kChipPadding), run.top + origin + (run.height - height) / 2, run.width + 2 * px(kChipPadding), height}, px(4), theme()[Role::CodeBackground]);
            }
            if (selected.end > selected.begin) draw_highlight(canvas, run, selected, Role::Selection, origin);
            const auto first = std::ranges::partition_point(matches_, [&](uint32_t m) { return m + query_.size() <= run.begin; });
            for (auto m = first; m != matches_.end() && *m < run.end; ++m)
                draw_highlight(canvas, run, {*m, *m + (uint32_t)query_.size()}, (size_t)(m - matches_.begin()) == match_ ? Role::CurrentMatch : Role::Match, origin);
            draw_run(canvas, run, origin);
        }
    }
    if (editing()) draw_caret(canvas, origin);
    canvas.reset_clip();
}

void App::draw_highlight(Canvas &canvas, const Run &run, TextRange range, Role role, float origin) {
    const uint32_t begin = std::max(run.begin, range.begin), end = std::min(run.end, range.end);
    if (begin >= end) return;
    const float x0 = text_x(editor_.doc, fonts_, run, begin), x1 = text_x(editor_.doc, fonts_, run, end);
    canvas.fill({x0, run.top + origin, x1 - x0, run.height}, theme()[role]);
}

void App::draw_run(Canvas &canvas, const Run &run, float origin) {
    const Color color = theme()[run.role];
    const float baseline = std::round(run.baseline + origin);
    float pen = run.x;
    char32_t previous = 0;
    for (uint32_t at = run.begin; at < run.end;) {
        const Decoded d = decode_utf8(editor_.doc.text, at);
        const float advance = char_advance(fonts_, run.face, run.size, d.cp, previous);
        if (d.cp > ' ' && advance > 0) {
            const float left = std::floor(pen);
            const Glyph &g = fonts_.glyph(run.face, run.size, d.cp, pen - left);
            canvas.mask(g.mask, (int)left + g.offset_x, (int)baseline + g.offset_y, color);
        }
        pen += advance;
        previous = d.cp;
        at += d.length;
    }
    const float line = std::max(1.0f, std::round(px(1)));
    if (run.strike) canvas.fill({run.x, baseline - run.size * 0.3f, run.width, line}, color);
    if (run.link == kNoLink) return;
    const Rect area{run.x, run.top + origin, run.width, run.height};
    canvas.fill({run.x, baseline + run.size * 0.15f, run.width, line}, with_alpha(color, area.contains(mouse_x_, mouse_y_) ? 1.0f : 0.35f));
    if (area.y + area.h > content_top()) hits_.push_back({Action::Link, run.link, area});
}

void App::draw_scrollbar(Canvas &canvas) {
    if (max_scroll() <= 0) return;
    const float thumb = std::max(px(24), viewport_height() * viewport_height() / (viewport_height() + max_scroll()));
    const float y = content_top() + scroll_ / max_scroll() * (viewport_height() - thumb);
    const bool active = drag_ == Drag::Scrollbar || mouse_x_ >= width_ - px(kScrollbarWidth);
    const float width = px(active ? 8 : 4);
    canvas.fill_round({(float)width_ - width - px(2), y + px(2), width, thumb - px(4)}, width / 2, theme()[active ? Role::Muted : Role::BorderStrong]);
}

float App::draw_label(Canvas &canvas, std::string_view text, float x, float baseline, float max_width, Face face, float size, Color color) {
    constexpr char32_t kEllipsis = U'…';
    const float start = x, limit = x + max_width - fonts_.advance(face, size, kEllipsis);
    const auto draw_char = [&](char32_t cp, float advance) {
        const float left = std::floor(x);
        const Glyph &g = fonts_.glyph(face, size, cp, x - left);
        canvas.mask(g.mask, (int)left + g.offset_x, (int)std::lround(baseline) + g.offset_y, color);
        x += advance;
    };
    char32_t previous = 0;
    for (size_t at = 0; at < text.size();) {
        const Decoded d = decode_utf8(text, at);
        const float advance = char_advance(fonts_, face, size, d.cp, previous);
        at += d.length;
        if (x + advance > limit && (at < text.size() || x + advance > start + max_width)) { draw_char(kEllipsis, 0); return max_width; }
        if (advance > 0) draw_char(d.cp, advance);
        previous = d.cp;
    }
    return x - start;
}

void App::draw_outline(Canvas &canvas) {
    const float width = sidebar_width(), row = px(kOutlineRowHeight), size = px(kUiTextSize), top = content_top() + px(8);
    const Rect area{0, content_top(), width, viewport_height()};
    canvas.fill(area, theme()[Role::Sidebar]);
    canvas.fill({width - 1, content_top(), 1, viewport_height()}, theme()[Role::Border]);
    outline_scroll_ = std::clamp(outline_scroll_, 0.0f, std::max(0.0f, headings_.size() * row + px(16) - viewport_height()));
    canvas.set_clip(area);
    const size_t current = current_heading();
    uint8_t shallowest = 6;
    for (const uint32_t h : headings_) shallowest = std::min(shallowest, editor_.doc.blocks[h].level);
    for (size_t i = (size_t)(outline_scroll_ / row); i < headings_.size(); i++) {
        const Rect item{px(8), top + i * row - outline_scroll_, width - px(16), row};
        if (item.y > height_) break;
        const Block &block = editor_.doc.blocks[headings_[i]];
        const bool active = i == current;
        if (active || item.contains(mouse_x_, mouse_y_)) canvas.fill_round(item, px(6), theme()[active ? Role::Active : Role::Hover]);
        const float indent = px(10) + (block.level - shallowest) * px(12);
        const Face face = active ? Face::Bold : Face::Sans;
        draw_label(canvas, editor_.doc.block_text(block), item.x + indent, item.y + fonts_.baseline(face, size, row), item.w - indent - px(8), face, size, theme()[active ? Role::Accent : Role::Secondary]);
        if (item.y + item.h > content_top()) hits_.push_back({Action::Heading, headings_[i], item});
    }
    canvas.reset_clip();
}

void App::button(Canvas &canvas, const Rect &r, Action action, bool active) {
    const bool hovered = r.contains(mouse_x_, mouse_y_), closing = action == Action::Close;
    if (hovered || active) canvas.fill_round(r, px(6), theme()[hovered && closing ? Role::Danger : active ? Role::Active : Role::Hover]);
    const Color color = hovered && closing ? kWhite : theme()[active ? Role::Accent : Role::Secondary];
    const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, a = px(5), stroke = px(1.4f);
    hits_.push_back({action, 0, r});
    switch (action) {
        case Action::Outline: for (const float dy : {-a, 0.0f, a}) canvas.line(cx - a - px(1), cy + dy, cx + (dy == 0 ? px(2) : a + px(1)), cy + dy, stroke, color); return;
        case Action::Find: canvas.ring(cx - px(1), cy - px(1), px(4.5f), stroke, color); canvas.line(cx + px(2.5f), cy + px(2.5f), cx + px(6), cy + px(6), stroke, color); return;
        case Action::Edit: // a pencil
            canvas.line(cx - px(5), cy + px(5), cx - px(3.5f), cy + px(1), stroke, color); canvas.line(cx - px(5), cy + px(5), cx - px(1), cy + px(3.5f), stroke, color);
            canvas.line(cx - px(3.5f), cy + px(1), cx + px(3), cy - px(5.5f), stroke, color); canvas.line(cx - px(1), cy + px(3.5f), cx + px(5.5f), cy - px(3), stroke, color);
            canvas.line(cx + px(3), cy - px(5.5f), cx + px(5.5f), cy - px(3), stroke, color);
            return;
        case Action::Theme: canvas.ring(cx, cy, px(5.5f), stroke, color); canvas.fill_round({cx - px(2.5f), cy - px(2.5f), px(5), px(5)}, px(2.5f), color); return;
        case Action::Minimize: canvas.line(cx - a, cy, cx + a, cy, stroke, color); return;
        case Action::Maximize:
            canvas.line(cx - a, cy - a, cx + a, cy - a, stroke, color); canvas.line(cx - a, cy + a, cx + a, cy + a, stroke, color);
            canvas.line(cx - a, cy - a, cx - a, cy + a, stroke, color); canvas.line(cx + a, cy - a, cx + a, cy + a, stroke, color);
            return;
        case Action::Close: canvas.line(cx - a, cy - a, cx + a, cy + a, stroke, color); canvas.line(cx - a, cy + a, cx + a, cy - a, stroke, color); return;
        default: return;
    }
}

void App::draw_title_bar(Canvas &canvas) {
    const float height = px(kTitleBarHeight), side = px(kButtonSize), y = (height - side) / 2, gap = px(4), size = px(kUiTextSize);
    canvas.fill({0, 0, (float)width_, height}, theme()[Role::Sidebar]);
    canvas.fill({0, height - 1, (float)width_, 1}, theme()[Role::Border]);
    button(canvas, {px(8), y, side, side}, Action::Outline, sidebar_width() > 0);
    float right = (float)width_ - px(8);
    for (const Action action : {Action::Close, Action::Maximize, Action::Minimize, Action::Theme, Action::Find, Action::Edit}) {
        right -= side;
        button(canvas, {right, y, side, side}, action, (action == Action::Find && find_open_) || (action == Action::Edit && editing()));
        right -= action == Action::Minimize ? px(14) : gap;
    }
    const float left = px(8) + side + px(10);
    const std::string name = std::filesystem::path(editor_.path()).filename().string() + (editor_.dirty() ? " •" : "");
    draw_label(canvas, name, left, fonts_.baseline(Face::Bold, size, height), std::max(0.0f, right - left), Face::Bold, size, theme()[Role::Secondary]);
}

void App::draw_find_bar(Canvas &canvas) {
    const float size = px(kUiTextSize), row = px(36), width = std::min(px(360), (float)width_ - px(32)), padding = px(12), count_width = px(84);
    const Rect bar{(float)width_ - width - px(20), content_top() + px(10), width, editing() ? 2 * row : row};
    canvas.fill_round({bar.x - 1, bar.y - 1, bar.w + 2, bar.h + 2}, px(9), theme()[Role::BorderStrong]);
    canvas.fill_round(bar, px(8), theme()[Role::Surface]);
    const auto field = [&](std::string_view text, std::string_view hint, float y, float available, bool focused) {
        const float baseline = y + fonts_.baseline(Face::Sans, size, row);
        const float used = draw_label(canvas, text.empty() ? hint : text, bar.x + padding, baseline, available, Face::Sans, size, theme()[text.empty() ? Role::Muted : Role::Text]);
        if (focused) canvas.fill({bar.x + padding + (text.empty() ? 0 : used), y + px(9), std::max(1.0f, std::round(px(1))), row - px(18)}, theme()[Role::Accent]);
    };
    const float query_width = width - count_width - 2 * padding;
    hits_.push_back({Action::FindField, 0, {bar.x, bar.y, bar.w, row}});
    field(query_, "Find", bar.y, query_width, field_ == Field::Query);
    const std::string count = query_.empty() ? "" : matches_.empty() ? "no matches" : std::to_string(match_ == kNone ? 0 : match_ + 1) + " / " + std::to_string(matches_.size());
    draw_label(canvas, count, bar.x + width - count_width, bar.y + fonts_.baseline(Face::Sans, size, row), count_width - px(8), Face::Sans, size, theme()[Role::Muted]);
    if (!editing()) return;
    const float buttons = label_width("Replace", Face::Sans, size) + label_width("All", Face::Sans, size) + px(40), y = bar.y + row, height = row - px(10);
    hits_.push_back({Action::ReplaceField, 0, {bar.x, y, bar.w - buttons, row}});
    canvas.fill({bar.x + padding, y, bar.w - 2 * padding, 1}, theme()[Role::Border]);
    field(replacement_, "Replace with", y, width - buttons - 2 * padding, field_ == Field::Replacement);
    const float next = text_button(canvas, "Replace", bar.x + bar.w - buttons, y + px(5), height, {.action = Action::Replace}, false);
    text_button(canvas, "All", next, y + px(5), height, {.action = Action::ReplaceAll}, false);
}

float App::label_width(std::string_view text, Face face, float size) {
    float width = 0;
    char32_t previous = 0;
    for (size_t at = 0; at < text.size();) {
        const Decoded d = decode_utf8(text, at);
        width += char_advance(fonts_, face, size, d.cp, previous);
        previous = d.cp;
        at += d.length;
    }
    return width;
}

// Returns the right edge, where the next button can start.
float App::text_button(Canvas &canvas, std::string_view label, float x, float y, float height, const Hit &hit, bool active, Face face) {
    const float size = px(kUiTextSize), padding = px(9), text_width = label_width(label, face, size);
    const Rect r{x, y, text_width + 2 * padding, height};
    if (active || r.contains(mouse_x_, mouse_y_)) canvas.fill_round(r, px(6), theme()[active ? Role::Active : Role::Hover]);
    draw_label(canvas, label, x + padding, y + fonts_.baseline(face, size, height), text_width + padding, face, size, theme()[active ? Role::Accent : Role::Secondary]);
    hits_.push_back({hit.action, hit.index, r});
    return x + r.w;
}

void App::draw_caret(Canvas &canvas, float origin) {
    if (field_ != Field::None || dialog_ != Dialog::None) return;
    if (const auto caret = caret_rect()) canvas.fill({caret->x, caret->y + origin, caret->w, caret->h}, theme()[Role::Accent]);
}

void App::draw_toolbar(Canvas &canvas) {
    struct Item { Command command; std::string_view label; Face face = Face::Sans; };
    static constexpr Item kText[] = {
        {Command::Bold, "B", Face::Bold}, {Command::Italic, "I", Face::Italic}, {Command::Strike, "S"}, {Command::Code, "<>", Face::Mono},
        {Command::Heading1, "H1"}, {Command::Heading2, "H2"}, {Command::Heading3, "H3"}, {Command::Bullet, "List"}, {Command::Numbered, "1."}, {Command::Task, "Task"},
        {Command::Quote, "Quote"}, {Command::CodeBlock, "Code"}, {Command::Table, "Table"}, {Command::Rule, "Line"}};
    static constexpr Item kTable[] = {
        {Command::Bold, "B", Face::Bold}, {Command::Italic, "I", Face::Italic}, {Command::Strike, "S"}, {Command::Code, "<>", Face::Mono},
        {Command::RowAbove, "+ Row above"}, {Command::RowBelow, "+ Row below"}, {Command::DeleteRow, "Delete row"}, {Command::ColumnLeft, "+ Col left"}, {Command::ColumnRight, "+ Col right"},
        {Command::DeleteColumn, "Delete col"}, {Command::AlignLeft, "Left"}, {Command::AlignCenter, "Center"}, {Command::AlignRight, "Right"}};
    const float top = px(kTitleBarHeight), height = px(kToolbarHeight);
    canvas.fill({0, top, (float)width_, height}, theme()[Role::Sidebar]);
    canvas.fill({0, top + height - 1, (float)width_, 1}, theme()[Role::Border]);
    if (editor_.doc.plain) {
        draw_label(canvas, "Plain text", px(18), top + fonts_.baseline(Face::Sans, px(kUiTextSize), height), px(200), Face::Sans, px(kUiTextSize), theme()[Role::Muted]);
        return;
    }
    uint16_t style = 0;
    for (const Span &s : editor_.doc.spans) if (s.begin < editor_.focus && s.end >= editor_.focus) style = s.style;
    const auto active = [&](Command c) { return (c == Command::Bold && style & kBold) || (c == Command::Italic && style & kItalic) || (c == Command::Strike && style & kStrike) || (c == Command::Code && style & kCode); };
    const bool in_table = cell_at(editor_.doc, editor_.focus).has_value();
    float x = px(8);
    for (const Item &item : in_table ? std::span<const Item>(kTable) : std::span<const Item>(kText)) {
        if (x + label_width(item.label, item.face, px(kUiTextSize)) + px(26) > width_) break; // no room; the shortcut still works
        x = text_button(canvas, item.label, x, top + px(4), height - px(9), {.action = Action::Command, .index = (uint32_t)item.command}, active(item.command), item.face) + px(2);
        if (item.command == Command::Code || item.command == Command::Heading3 || item.command == Command::DeleteRow || item.command == Command::DeleteColumn) x += px(10);
    }
}

void App::draw_notice(Canvas &canvas) {
    const float size = px(kUiTextSize), height = px(34), width = std::min(label_width(notice_, Face::Sans, size) + px(32), (float)width_ - px(20));
    const Rect box{std::round(((float)width_ - width) / 2), (float)height_ - height - px(20), width, height};
    canvas.fill_round(box, px(8), theme()[Role::Text]);
    draw_label(canvas, notice_, box.x + px(16), box.y + fonts_.baseline(Face::Sans, size, height), width - px(20), Face::Sans, size, theme()[Role::Canvas]);
}

void App::draw_dialog(Canvas &canvas) {
    const bool conflict = dialog_ == Dialog::Conflict;
    const std::string_view title = conflict ? "The file changed on disk" : "Save your changes?";
    const std::string_view body = conflict ? "Another program changed it, and you have unsaved edits." : "Your edits will be lost if you don't save them.";
    const std::string_view labels[] = {conflict ? "Keep mine" : "Save", conflict ? "Load from disk" : "Discard", "Cancel"};
    const float size = px(kUiTextSize), width = std::min(px(430), (float)width_ - px(20)), height = px(150);
    const Rect box{std::round(((float)width_ - width) / 2), std::round(((float)height_ - height) / 2), width, height};
    hits_.clear(); // nothing behind the dialog can be clicked
    canvas.fill({0, 0, (float)width_, (float)height_}, 0x66000000);
    canvas.fill_round({box.x - 1, box.y - 1, box.w + 2, box.h + 2}, px(11), theme()[Role::BorderStrong]);
    canvas.fill_round(box, px(10), theme()[Role::Surface]);
    draw_label(canvas, title, box.x + px(20), box.y + px(34), width - px(40), Face::Bold, px(15), theme()[Role::Text]);
    draw_label(canvas, body, box.x + px(20), box.y + px(64), width - px(40), Face::Sans, size, theme()[Role::Secondary]);
    float x = box.x + px(16);
    for (uint32_t i = 0; i < 3; i++) x = text_button(canvas, labels[i], x, box.y + height - px(46), px(30), {.action = Action::DialogButton, .index = i}, i == 0) + px(8);
}
