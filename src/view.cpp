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
        if (showing_board()) draw_board(canvas);
        else draw_document(canvas);
        draw_scrollbar(canvas);
        draw_outline(canvas);
        draw_header(canvas);
        if (toolbar_visible()) draw_toolbar(canvas);
        if (peek_) draw_peek(canvas);
        if (find_open_) draw_find_bar(canvas);
    } else draw_home(canvas);
    draw_sidebar(canvas);
    draw_title_bar(canvas);
    if (board_.open && board_.open->window) draw_card_window(canvas);
    if (settings_open_) draw_settings(canvas);
    if (picking()) draw_picker(canvas);
    if (field_ == Field::Commit && has_document()) draw_commit(canvas);
    if (field_ == Field::Link && has_document()) draw_link_window(canvas);
    if (suggestions_ && field_ == Field::None) draw_suggestions(canvas);
    if (!menu_.empty()) draw_menu(canvas);
    if (armed(Timer::Notice)) draw_notice(canvas);
    if (dialog_ != Dialog::None) draw_dialog(canvas);
    if (tooltip_shown_) draw_tooltip(canvas);
}

void App::draw_document(Canvas &canvas) {
    const Rect viewport{content_left(), content_top(), content_right() - content_left(), viewport_height()};
    const float y = std::round(content_top() + px(kPagePadding) - scroll_);
    canvas.set_clip(viewport);
    draw_text(canvas, {.doc = editor_.doc, .layout = layout_, .y = y, .left = columns().text_x, .width = columns().text_width, .visible = viewport, .selected = editor_.selection(), .searched = true, .editable = editing()});
    draw_change_marks(canvas, viewport, y);
    if (editing()) draw_caret(canvas, 0, y);
    canvas.reset_clip();
}

void App::draw_text(Canvas &canvas, const TextView &view) {
    const auto query_size = (uint32_t)field(Field::Query).text.size();
    const float top = view.visible.y - view.y, bottom = top + view.visible.h; // relative to the text
    for (size_t i = view.layout.first_block_below(top); i < view.layout.blocks.size() && view.layout.blocks[i].y - px(kPagePadding) < bottom; i++) {
        const BlockLayout &place = view.layout.blocks[i];
        const Block &block = view.doc.blocks[i];
        for (uint32_t b = place.first_box; b < place.last_box; b++) {
            const Box &box = view.layout.boxes[b];
            canvas.fill_round({box.rect.x + view.x, box.rect.y + view.y, box.rect.w, box.rect.h}, box.radius, theme()[box.role]);
        }
        if (block.kind == BlockKind::Image) {
            const ImageRef &image = view.doc.images[block.first];
            const float width = image.width * place.height / image.height;
            draw_picture(canvas, image, {std::round(view.x + view.left + (view.width - width) / 2), place.y + view.y, width, place.height});
        }
        if (view.editable && block.task != Task::None && place.first_box < place.last_box) {
            const Rect &box = view.layout.boxes[place.first_box].rect;
            add_clipped_hit(Action::Task, (uint32_t)i, {box.x + view.x, box.y + view.y, box.w, box.h}, view.visible);
        }
        for (uint32_t r = place.first_run; r < place.last_run; r++) {
            const Run &run = view.layout.runs[r];
            if (run.top + run.height < top || run.top > bottom) continue;
            if (run.chip) {
                const float height = run.size * 1.4f;
                canvas.fill_round({run.x + view.x - px(kChipPadding), run.top + view.y + (run.height - height) / 2, run.width + 2 * px(kChipPadding), height}, px(4), theme()[Role::CodeBackground]);
            }
            if (view.selected.end > view.selected.begin) draw_highlight(canvas, view, run, view.selected, theme()[Role::Selection]);
            if (view.searched) {
                const auto first = std::ranges::partition_point(matches_, [&](uint32_t m) { return m + query_size <= run.begin; });
                for (auto m = first; m != matches_.end() && *m < run.end; ++m)
                    draw_highlight(canvas, view, run, {*m, *m + query_size}, (size_t)(m - matches_.begin()) == match_ ? theme()[Role::CurrentMatch] : theme()[Role::Match]);
            }
            draw_run(canvas, view, run);
        }
    }
}

void App::draw_highlight(Canvas &canvas, const TextView &view, const Run &run, TextRange range, Color color) {
    const uint32_t begin = std::max(run.begin, range.begin), end = std::min(run.end, range.end);
    if (begin >= end) return;
    const float x0 = text_x(view.doc, fonts_, run, begin), x1 = text_x(view.doc, fonts_, run, end);
    canvas.fill({x0 + view.x, run.top + view.y, x1 - x0, run.height}, color);
}

void App::draw_picture(Canvas &canvas, const ImageRef &image, const Rect &area) {
    const Bitmap &bitmap = images_.get(image.path, std::max(1, (int)std::lround(area.w)), std::max(1, (int)std::lround(area.h)));
    if (!bitmap.argb.empty()) canvas.image(bitmap.argb, bitmap.w, bitmap.h, (int)std::lround(area.x), (int)std::lround(area.y));
}

void App::draw_run(Canvas &canvas, const TextView &view, const Run &run) {
    const Color color = theme()[run.role];
    const float baseline = std::round(run.baseline + view.y), x = run.x + view.x;
    float pen = x;
    char32_t previous = 0;
    if (run.image != kNoImage && run.end > run.begin) {
        const ImageRef &image = view.doc.images[run.image];
        const float height = run.width * (float)image.height / (float)image.width;
        draw_picture(canvas, image, {x, run.top + view.y + (run.height - height) / 2, run.width, height});
    }
    const bool is_formula = run.formula != kNoFormula && run.end > run.begin;
    if (is_formula) draw_formula(canvas, view.doc.formulas[run.formula], run.size, x, baseline, color);
    for (uint32_t at = run.image == kNoImage && !is_formula ? run.begin : run.end; at < run.end;) {
        const Decoded d = fonts_.next_char(std::string_view(view.doc.text).substr(0, run.end), at);
        const float advance = char_advance(fonts_, run.face, run.size, d.cp, previous);
        if (d.cp > ' ' && advance > 0) {
            const float at_x = pen + kerning_shift(fonts_, run.face, run.size, d.cp, previous), left = std::floor(at_x);
            fonts_.glyph(run.face, run.size, d.cp, at_x - left).draw(canvas, (int)left, (int)baseline, color);
        }
        pen += advance;
        previous = d.cp;
        at += d.length;
    }
    const float line = std::max(1.0f, std::round(px(1)));
    if (run.strike) canvas.fill({x, baseline - run.size * 0.3f, run.width, line}, color);
    if (run.link == kNoLink) return;
    const Rect area{x, run.top + view.y, run.width, run.height};
    if (run.image == kNoImage) canvas.fill({x, baseline + run.size * 0.15f, run.width, line}, with_alpha(color, hovered(area) ? 1.0f : 0.35f));
    if (!view.clickable) return;
    if (!view.board_links) return add_clipped_hit(Action::Link, run.link, area, view.visible);
    board_.links.push_back(view.doc.links[run.link]);
    add_clipped_hit(Action::CardLink, (uint32_t)board_.links.size() - 1, area, view.visible);
}

void App::draw_formula(Canvas &canvas, const Formula &formula, float size, float x, float baseline, Color color) {
    const auto shown = [color](uint32_t own) { return own ? own : color; };
    for (const MathBar &bar : formula.bars) { // never thinner than a pixel
        const float left = std::round(x + bar.x * size), top = std::round(baseline + bar.y * size), width = std::max(1.0f, std::round(bar.width * size)), height = std::max(1.0f, std::round(bar.height * size));
        canvas.fill({left, top, width, height}, shown(bar.color));
    }
    for (const MathGlyph &g : formula.glyphs) {
        const float at_x = x + g.x * size, left = std::floor(at_x);
        fonts_.glyph(math_face(g.font), g.size * size, g.cp, at_x - left).draw(canvas, (int)left, (int)std::lround(baseline + g.y * size), shown(g.color));
    }
    for (const MathLine &l : formula.lines) canvas.line(x + l.x0 * size, baseline + l.y0 * size, x + l.x1 * size, baseline + l.y1 * size, std::max(1.0f, l.thickness * size), shown(l.color));
}

void App::draw_scrollbar(Canvas &canvas) {
    if (max_scroll() <= 0) return;
    draw_scrollbar_marks(canvas);
    const float thumb = std::max(px(24), viewport_height() * viewport_height() / (viewport_height() + max_scroll()));
    const float y = content_top() + scroll_ / max_scroll() * (viewport_height() - thumb);
    const bool active = drag_ == Drag::Scrollbar || (mouse_x_ >= content_right() - px(kScrollbarWidth) && mouse_x_ < content_right() && mouse_y_ > content_top());
    const float width = px(active ? 8 : 4);
    canvas.fill_round({content_right() - width - px(2), y + px(2), width, thumb - px(4)}, width / 2, theme()[active ? Role::Muted : Role::BorderStrong]);
}

void App::draw_caret(Canvas &canvas, float x, float y) {
    if (field_ != Field::None || dialog_ != Dialog::None) return;
    if (const auto caret = caret_rect()) canvas.fill({caret->x + x, caret->y + y, caret->w, caret->h}, theme()[Role::Accent]);
}
