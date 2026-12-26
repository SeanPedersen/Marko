// Draws one frame. Clickable areas are recorded while drawing, so hit testing always matches the picture.
#include "app.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kChipPadding = 3;

} // namespace

void App::draw(Canvas &canvas) {
    dirty_ = false;
    hits_.clear();
    canvas.reset_clip();
    canvas.fill({0, 0, (float)width_, (float)height_}, theme()[Role::Canvas]);
    if (has_document()) {
        draw_document(canvas);
        draw_scrollbar(canvas);
        draw_outline(canvas);
        draw_header(canvas);
        if (settings().toolbar_open && editing()) draw_toolbar(canvas);
        if (find_open_) draw_find_bar(canvas);
    } else draw_home(canvas);
    draw_sidebar(canvas);
    draw_title_bar(canvas);
    if (settings_open_) draw_settings(canvas);
    if (picking()) draw_picker(canvas);
    if (field_ == Field::Commit && has_document()) draw_commit(canvas);
    if (!menu_.empty()) draw_menu(canvas);
    if (armed(Timer::Notice)) draw_notice(canvas);
    if (dialog_ != Dialog::None) draw_dialog(canvas);
    if (tooltip_shown_) draw_tooltip(canvas);
}

void App::draw_document(Canvas &canvas) {
    const Rect viewport{content_left(), content_top(), content_right() - content_left(), viewport_height()};
    const Columns column = columns();
    const auto query_size = (uint32_t)field(Field::Query).text.size();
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
            const float x = std::round(column.text_x + (column.text_width - image.width * place.height / image.height) / 2);
            const Bitmap &bitmap = images_.get(image.path, std::max(1, (int)std::lround(image.width * place.height / image.height)), std::max(1, (int)place.height));
            if (!bitmap.argb.empty()) canvas.image(bitmap.argb, bitmap.w, bitmap.h, (int)x, (int)std::lround(place.y + origin));
        }
        if (editing() && block.task != Task::None && place.first_box < place.last_box) {
            const Rect &box = layout_.boxes[place.first_box].rect;
            add_document_hit(Action::Task, (uint32_t)i, {box.x, box.y + origin, box.w, box.h});
        }
        for (uint32_t r = place.first_run; r < place.last_run; r++) {
            const Run &run = layout_.runs[r];
            if (run.top + run.height < top || run.top > bottom) continue;
            if (run.chip) {
                const float height = run.size * 1.4f;
                canvas.fill_round({run.x - px(kChipPadding), run.top + origin + (run.height - height) / 2, run.width + 2 * px(kChipPadding), height}, px(4), theme()[Role::CodeBackground]);
            }
            if (selected.end > selected.begin) draw_highlight(canvas, run, selected, Role::Selection, origin);
            const auto first = std::ranges::partition_point(matches_, [&](uint32_t m) { return m + query_size <= run.begin; });
            for (auto m = first; m != matches_.end() && *m < run.end; ++m)
                draw_highlight(canvas, run, {*m, *m + query_size}, (size_t)(m - matches_.begin()) == match_ ? Role::CurrentMatch : Role::Match, origin);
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
    add_document_hit(Action::Link, run.link, area);
}

// Only the part that has not scrolled away below the bars can be clicked.
void App::add_document_hit(Action action, uint32_t index, const Rect &area) {
    const float top = std::max(area.y, content_top()), height = area.y + area.h - top;
    if (height > 0) hits_.push_back({action, index, {area.x, top, area.w, height}, {}});
}

void App::draw_scrollbar(Canvas &canvas) {
    if (max_scroll() <= 0) return;
    const float thumb = std::max(px(24), viewport_height() * viewport_height() / (viewport_height() + max_scroll()));
    const float y = content_top() + scroll_ / max_scroll() * (viewport_height() - thumb);
    const bool active = drag_ == Drag::Scrollbar || (mouse_x_ >= content_right() - px(kScrollbarWidth) && mouse_x_ < content_right() && mouse_y_ > content_top());
    const float width = px(active ? 8 : 4);
    canvas.fill_round({content_right() - width - px(2), y + px(2), width, thumb - px(4)}, width / 2, theme()[active ? Role::Muted : Role::BorderStrong]);
}

void App::draw_caret(Canvas &canvas, float origin) {
    if (field_ != Field::None || dialog_ != Dialog::None) return;
    if (const auto caret = caret_rect()) canvas.fill({caret->x, caret->y + origin, caret->w, caret->h}, theme()[Role::Accent]);
}
