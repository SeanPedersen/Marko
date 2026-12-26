// Draws a Kanban board, the card being dragged and the window with a card's details.
#include "app.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kBoardPadding = 24, kColumnGap = 12, kCardGap = 6, kColumnHeader = 38, kFooter = 40, kMinListHeight = 40, kFieldHeight = 34, kPreviewHeight = 22;
constexpr float kPreviewTextSize = 11, kColumnTextSize = 12, kDropBar = 3, kButton = 20;
constexpr Color kDim = 0x59000000, kShadow = 0x20000000;

Rect intersection(const Rect &a, const Rect &b) {
    const float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(0.0f, std::min(a.x + a.w, b.x + b.w) - x), std::max(0.0f, std::min(a.y + a.h, b.y + b.h) - y)};
}

} // namespace

void App::add_clipped_hit(Action action, uint32_t index, const Rect &area, const Rect &visible, std::string_view tip) {
    if (const Rect r = intersection(area, visible); r.w > 0 && r.h > 0) hits_.push_back({action, index, r, tip});
}

void App::draw_outlined(Canvas &canvas, const Rect &r, float radius, Color border, Color fill) {
    const float line = std::max(1.0f, std::round(px(1)));
    canvas.fill_round(r, radius, border);
    canvas.fill_round({r.x + line, r.y + line, r.w - 2 * line, r.h - 2 * line}, radius - line, fill);
}

float App::card_height(size_t column, size_t card) const {
    const CardView &view = board_.columns[column].cards[card];
    const bool edited = board_.open && !board_.open->window && board_.open->place == CardPlace{column, card};
    return std::round(2 * card_px(kCardPaddingY) + (edited ? board_.layout : view.layout).height + (view.preview.empty() ? 0 : card_px(kPreviewHeight)));
}

void App::draw_board(Canvas &canvas) {
    const Rect area{content_left(), content_top(), content_right() - content_left(), viewport_height()};
    const size_t count = board_.columns.size();
    const float padding = card_px(kBoardPadding), width = card_px(kColumnWidth), step = width + card_px(kColumnGap);
    // The columns are centered in the window, whether the sidebar is open or not, as long as nothing is covered.
    const float centered = ((float)width_ - (float)count * step + card_px(kColumnGap)) / 2, all = (float)(count + 1) * step - card_px(kColumnGap);
    const float start = std::max(area.x + padding, std::min(centered, area.x + area.w - padding - all));
    board_.overflow = std::max(0.0f, start + all + padding - area.x - area.w);
    board_.scroll = std::clamp(board_.scroll, 0.0f, board_.overflow);
    board_.links.clear();
    canvas.set_clip(area);
    float x = std::round(start - board_.scroll);
    for (size_t c = 0; c < count; c++, x += step) draw_column(canvas, c, {std::round(x), area.y + padding, std::round(width), area.h - 2 * padding}, area);

    const Rect add{std::round(x), area.y + padding, std::round(width), card_px(50)};
    canvas.set_clip(area);
    draw_outlined(canvas, add, card_px(8), theme()[Role::Border], theme()[hovered(add) ? Role::Hover : Role::Canvas]);
    const Rect inside{add.x + card_px(14), add.y, add.w - card_px(28), add.h};
    if (field_ == Field::NewColumn) draw_field(canvas, Field::NewColumn, inside, "Column name");
    else {
        draw_label_in(canvas, "+ Add column", inside, Face::Sans, card_px(kCardTextSize), theme()[Role::Muted]);
        add_clipped_hit(Action::NewColumn, 0, add, area);
    }
    if (board_.drag && board_.drag->moving) draw_dragged_card(canvas);
    canvas.reset_clip();
    if (board_.open && board_.open->window) return;
    if (board_.overflow <= 0) return;
    const float share = area.w / (area.w + board_.overflow), bar = area.w * share;
    canvas.fill_round({area.x + board_.scroll / board_.overflow * (area.w - bar), area.y + area.h - px(6), bar, px(4)}, px(2), theme()[Role::BorderStrong]);
}

void App::draw_column(Canvas &canvas, size_t index, const Rect &space, const Rect &visible) {
    const BoardColumn &column = board_model_->columns[index];
    ColumnView &view = board_.columns[index];
    const auto id = (uint32_t)index;
    const float header = card_px(kColumnHeader), footer = card_px(kFooter), padding = card_px(kColumnPadding), gap = card_px(kCardGap), bar = card_px(kDropBar);
    const bool adding = field_ == Field::NewCard && board_.new_card_column == index, dragging = board_.drag && board_.drag->moving;
    const bool dropping = dragging && board_.drag->before && board_.drag->before->column == index;
    float content = 2 * padding + (adding ? card_px(kFieldHeight) + gap : 0) + (dropping ? bar + gap : 0) - gap;
    for (size_t i = 0; i < view.cards.size(); i++) content += card_height(index, i) + gap;
    content = std::max(content, card_px(kMinListHeight));
    const float list_height = column.collapsed ? 0 : std::max(card_px(kMinListHeight), std::min(content, space.h - header - footer));
    view.area = {space.x, space.y, space.w, std::round(header + (column.collapsed ? 0 : list_height + footer))};
    view.overflow = column.collapsed ? 0 : std::max(0.0f, content - list_height);
    view.scroll = std::clamp(view.scroll, 0.0f, view.overflow);
    if (view.area.x > visible.x + visible.w || view.area.x + view.area.w < visible.x) return;

    canvas.set_clip(visible);
    draw_outlined(canvas, view.area, card_px(8), theme()[dropping && column.collapsed ? Role::Accent : Role::Border], theme()[Role::Sidebar]);
    const float side = card_px(kButton), y = view.area.y + (header - side) / 2;
    float left = view.area.x + card_px(12), right = view.area.x + view.area.w - card_px(8) - side;
    const auto button = [&](float at, const IconButton &b) {
        const Rect r{std::round(at), std::round(y), side, side};
        if (hovered(r)) canvas.fill_round(r, card_px(4), theme()[Role::Hover]);
        draw_icon(canvas, b.icon, r, card_px(12), theme()[!hovered(r) ? Role::Muted : b.danger ? Role::Danger : Role::Text]);
        add_clipped_hit(b.action, id, r, visible, b.tip);
    };
    button(right, {.icon = Icon::Cross, .action = Action::DeleteColumn, .tip = "Delete column", .danger = true});
    right -= side + card_px(2);
    button(right, {.icon = column.collapsed ? Icon::ChevronRight : Icon::ChevronDown, .action = Action::CollapseColumn, .tip = column.collapsed ? "Expand" : "Collapse"});
    if (!column.collapsed) {
        button(left - card_px(4), {.icon = Icon::Plus, .action = Action::NewCardOnTop, .tip = "Add card to top"});
        left += side + card_px(2);
    }
    const std::string number = std::to_string(column.cards.size());
    const float badge = label_width(number, Face::Sans, card_px(kPreviewTextSize)) + card_px(14);
    right -= badge + card_px(6);
    canvas.fill_round({right, view.area.y + (header - card_px(18)) / 2, badge, card_px(18)}, card_px(9), theme()[Role::Hover]);
    draw_label_in(canvas, number, {right + card_px(7), view.area.y, badge, header}, Face::Sans, card_px(kPreviewTextSize), theme()[Role::Secondary]);
    draw_label_in(canvas, column.name, {left, view.area.y, right - left - card_px(6), header}, Face::Bold, card_px(kColumnTextSize), theme()[Role::Secondary]);
    if (column.collapsed) return;

    canvas.fill({view.area.x, view.area.y + header - 1, view.area.w, 1}, theme()[Role::Border]);
    const Rect list = intersection({view.area.x + 1, view.area.y + header, view.area.w - 2, list_height}, visible);
    canvas.set_clip(list);
    const float x = view.area.x + padding, width = view.area.w - 2 * padding;
    float at = view.area.y + header + padding - view.scroll;
    const auto input = [&] {
        const Rect box{x, std::round(at), width, card_px(kFieldHeight)};
        draw_outlined(canvas, box, card_px(6), theme()[Role::Accent], theme()[Role::Surface]);
        draw_field(canvas, Field::NewCard, {box.x + card_px(10), box.y, box.w - card_px(20), box.h}, "Card title");
        at += box.h + gap;
    };
    const auto drop_mark = [&](size_t before) {
        if (!dropping || board_.drag->before->card != before) return;
        canvas.fill_round({x + card_px(2), std::round(at), width - card_px(4), bar}, bar / 2, theme()[Role::Accent]);
        at += bar + gap;
    };
    if (adding && board_.new_card_on_top) input();
    for (size_t i = 0; i < view.cards.size(); i++) {
        drop_mark(i);
        const Rect area{x, std::round(at), width, card_height(index, i)};
        view.cards[i].area = area;
        if (area.y < list.y + list.h && area.y + area.h > list.y) draw_card(canvas, {index, i}, area, list);
        at += area.h + gap;
    }
    drop_mark(view.cards.size());
    if (adding && !board_.new_card_on_top) input();
    canvas.set_clip(visible);
    if (view.overflow > 0) {
        const float thumb = list_height * list_height / (list_height + view.overflow);
        canvas.fill_round({view.area.x + view.area.w - px(5), view.area.y + header + view.scroll / view.overflow * (list_height - thumb), px(3), thumb}, px(1.5f), theme()[Role::BorderStrong]);
    }
    const Rect add{x, view.area.y + header + list_height + card_px(2), width, footer - card_px(10)};
    draw_outlined(canvas, add, card_px(6), theme()[Role::Border], theme()[hovered(add) && !dragging ? Role::Hover : Role::Sidebar]);
    draw_label_in(canvas, "+ Add card", {add.x + card_px(10), add.y, add.w, add.h}, Face::Sans, card_px(kColumnTextSize), theme()[Role::Muted]);
    add_clipped_hit(Action::NewCard, id, add, visible);
}

void App::draw_card(Canvas &canvas, CardPlace place, const Rect &area, const Rect &visible) {
    const CardView &card = board_.columns[place.column].cards[place.card];
    const bool edited = board_.open && !board_.open->window && board_.open->place == place, dragged = board_.drag && board_.drag->moving && board_.drag->card == place;
    const bool over = hovered(area) && hovered(visible) && !board_.drag;
    const uint32_t id = card_id(place);
    draw_outlined(canvas, area, card_px(6), theme()[edited ? Role::Accent : over ? Role::BorderStrong : Role::Border], theme()[Role::Surface]);
    const float x = std::round(area.x + card_px(kCardPadding)), y = area.y + card_px(kCardPaddingY), text_width = area.w - 2 * card_px(kCardPadding);
    add_clipped_hit(edited ? Action::CardText : Action::Card, id, area, visible);
    if (edited) draw_open_card(canvas, x, y, text_width, visible);
    else draw_text(canvas, {.doc = card.doc, .layout = card.layout, .x = x, .y = y, .width = text_width, .visible = visible, .board_links = true});
    if (!card.preview.empty()) {
        const Rect preview{area.x, area.y + area.h - card_px(kPreviewHeight + 3), area.w, card_px(kPreviewHeight + 3)};
        canvas.fill({x, preview.y, text_width, 1}, theme()[Role::Border]);
        draw_label_in(canvas, card.preview, {x, preview.y, text_width, preview.h}, Face::Sans, card_px(kPreviewTextSize), theme()[over && hovered(preview) ? Role::Text : Role::Muted]);
        add_clipped_hit(Action::CardDetails, id, preview, visible, "Open details");
    }
    if (dragged) canvas.fill_round(area, card_px(6), with_alpha(theme()[Role::Sidebar], 0.65f));
    if (!over || edited) return;
    const float side = card_px(kButton);
    float right = area.x + area.w - side - card_px(5);
    canvas.fill_round({right - side - card_px(2), area.y + card_px(5), 2 * side + card_px(4), side + card_px(2)}, card_px(4), theme()[Role::Surface]);
    for (const IconButton &b : {IconButton{.icon = Icon::Cross, .action = Action::DeleteCard, .tip = "Delete card", .danger = true}, {.icon = Icon::Outline, .action = Action::CardDetails, .tip = "Open details"}}) {
        const Rect r{right, area.y + card_px(6), side, side};
        if (hovered(r)) canvas.fill_round(r, card_px(4), theme()[Role::Hover]);
        draw_icon(canvas, b.icon, r, card_px(12), theme()[!hovered(r) ? Role::Muted : b.danger ? Role::Danger : Role::Accent]);
        add_clipped_hit(b.action, id, r, visible, b.tip);
        right -= side + card_px(2);
    }
}

// Puts the caret where the click was that opened the card, now that the place of its text is known.
void App::draw_open_card(Canvas &canvas, float x, float y, float width, const Rect &visible) {
    board_.x = x;
    board_.y = y;
    board_.visible = visible;
    if (const auto click = std::exchange(board_.open->click, {})) {
        board_.editor.set_caret(offset_at(board_.editor.doc, board_.layout, fonts_, click->first - x, click->second - y), false);
        sync_card(false);
    }
    draw_text(canvas, {.doc = board_.editor.doc, .layout = board_.layout, .x = x, .y = y, .width = width, .visible = visible, .selected = board_.editor.selection(), .editable = true});
    draw_caret(canvas, x, y);
}

void App::draw_dragged_card(Canvas &canvas) {
    const CardDrag &drag = *board_.drag;
    const CardView &card = board_.columns[drag.card.column].cards[drag.card.card];
    const float spread = card_px(4);
    const Rect area{std::round(card.area.x + mouse_x_ - drag.start_x), std::round(card.area.y + mouse_y_ - drag.start_y), card.area.w, card.area.h};
    for (const float s : {2 * spread, spread}) canvas.fill_round({area.x - s, area.y - s + spread, area.w + 2 * s, area.h + 2 * s}, card_px(6) + s, kShadow);
    draw_outlined(canvas, area, card_px(6), theme()[Role::BorderStrong], theme()[Role::Surface]);
    const float x = std::round(area.x + card_px(kCardPadding));
    draw_text(canvas, {.doc = card.doc, .layout = card.layout, .x = x, .y = area.y + card_px(kCardPaddingY), .width = area.w - 2 * card_px(kCardPadding), .visible = {0, 0, (float)width_, (float)height_}, .clickable = false});
}

void App::draw_card_window(Canvas &canvas) {
    const Rect box = card_window();
    const float header = card_px(46), padding = card_px(kCardWindowPadding), side = card_px(26);
    cover(Action::CloseCard);
    canvas.fill({0, 0, (float)width_, (float)height_}, kDim);
    draw_popup(canvas, box, px(10));
    hits_.push_back({Action::Blocked, 0, box, {}});
    draw_field(canvas, Field::CardTitle, {box.x + padding, box.y + card_px(8), box.w - 2 * padding - side, header - card_px(16)}, "Card title");
    icon_button(canvas, {box.x + box.w - side - card_px(12), box.y + (header - side) / 2, side, side}, {.icon = Icon::Cross, .action = Action::CloseCard, .tip = "Close  Esc"});
    canvas.fill({box.x, box.y + header, box.w, 1}, theme()[Role::Border]);
    const Rect body{box.x, box.y + header + 1, box.w, box.h - header - card_px(8)};
    hits_.push_back({Action::CardText, 0, body, {}});
    board_.window_scroll = std::clamp(board_.window_scroll, 0.0f, std::max(0.0f, board_.layout.height + 2 * padding - body.h));
    canvas.set_clip(body);
    const float x = box.x + padding, y = std::round(body.y + padding - board_.window_scroll);
    if (board_.editor.source().empty()) draw_label_in(canvas, "Details", {x, y, box.w, board_.layout.height}, Face::Sans, card_px(15), theme()[Role::Muted]);
    draw_open_card(canvas, x, y, box.w - 2 * padding, body);
    canvas.reset_clip();
}
