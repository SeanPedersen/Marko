// Pointer, keyboard shortcuts and text fields.
#include "app.h"
#include "paths.h"
#include "platform/system.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr uint32_t kDoubleClickMs = 400, kMaxClicks = 3;
constexpr int64_t kTooltipDelayMs = 600;
constexpr float kWheelLines = 5;
constexpr float kZoomStep = 1.1f;
constexpr float kDragThreshold = 5;

TextRange word_around(std::string_view text, size_t offset) {
    size_t begin = offset, end = offset;
    while (begin > 0 && is_word_char(decode_utf8(text, previous_char(text, begin)).cp)) begin = previous_char(text, begin);
    while (end < text.size() && is_word_char(decode_utf8(text, end).cp)) end += decode_utf8(text, end).length;
    return {(uint32_t)begin, (uint32_t)end};
}

struct Selected { uint32_t anchor, focus; };

// From what was selected first to what is under the pointer, on either side of it.
Selected span_of(TextRange origin, TextRange reached) {
    if (reached.begin < origin.begin) return {origin.end, reached.begin};
    return {origin.begin, std::max(origin.end, reached.end)};
}

} // namespace

// ---- Pointer ----

const Hit *App::hit_at(float x, float y) const {
    for (auto hit = hits_.rbegin(); hit != hits_.rend(); ++hit) if (hit->rect.contains(x, y)) return &*hit; // topmost first
    return nullptr;
}

uint32_t App::resize_edge(float x, float y) const {
    if (!window_ || window_->maximized() || window_->system_buttons_width() > 0) return kEdgeNone;
    const float border = px(kResizeBorder);
    return (y < border ? kEdgeTop : y >= height_ - border ? kEdgeBottom : 0u) | (x < border ? kEdgeLeft : x >= width_ - border ? kEdgeRight : 0u);
}

void App::hide_tooltip() {
    disarm(Timer::Tooltip);
    if (tooltip_shown_) dirty_ = true;
    tooltip_shown_ = false;
}

void App::hover(const Event &e) {
    const Hit *before = hit_at(mouse_x_, mouse_y_);
    const Hit *now = hit_at(e.x, e.y);
    mouse_x_ = e.x;
    mouse_y_ = e.y;
    if (before != now) {
        dirty_ = true;
        hide_tooltip();
        if (now && !now->tip.empty()) arm(Timer::Tooltip, kTooltipDelayMs);
    }
    if (!window_) return;
    constexpr std::pair<uint32_t, Cursor> kEdgeCursors[] = {
        {kEdgeTop, Cursor::ResizeN}, {kEdgeBottom, Cursor::ResizeS}, {kEdgeLeft, Cursor::ResizeW}, {kEdgeRight, Cursor::ResizeE}, {kEdgeTop | kEdgeLeft, Cursor::ResizeNW},
        {kEdgeTop | kEdgeRight, Cursor::ResizeNE}, {kEdgeBottom | kEdgeLeft, Cursor::ResizeSW}, {kEdgeBottom | kEdgeRight, Cursor::ResizeSE}};
    const uint32_t edge = resize_edge(e.x, e.y);
    for (const auto &[mask, cursor] : kEdgeCursors) if (mask == edge) return window_->set_cursor(cursor);
    if (drag_ == Drag::Sidebar || (now && now->action == Action::SidebarEdge)) return window_->set_cursor(Cursor::ResizeColumn);
    if (now && now->action == Action::FocusField) return window_->set_cursor(Cursor::Text);
    if (now && now->action == Action::CardText) return window_->set_cursor(Cursor::Text);
    if (now && (now->action != Action::Link || opens_link(*now, e.mods.ctrl))) return window_->set_cursor(now->action == Action::Blocked || now->action == Action::SidebarArea ? Cursor::Default : Cursor::Pointer);
    const bool over_text = has_document() && !showing_board() && e.y > content_top() && e.x > content_left() && e.x < content_right() - px(kScrollbarWidth);
    window_->set_cursor(over_text ? Cursor::Text : Cursor::Default);
}

void App::handle(const Event &e) {
    using Kind = Event::Kind;
    switch (e.kind) {
        case Kind::Resize: if (window_) resize(window_->width(), window_->height(), window_->scale()); return;
        case Kind::Close: return leave_document([this] { quit_ = true; }, true);
        case Kind::FocusGained: arm(Timer::FolderRefresh, 0); return;
        case Kind::FocusLost: if ((editor_.dirty() || card_changed()) && dialog_ == Dialog::None) save(false, false); return;
        case Kind::Key: hide_tooltip(); return key(e);
        case Kind::PointerMove: hover(e); if (drag_ != Drag::None) drag(e); return;
        case Kind::PointerLeave: mouse_x_ = mouse_y_ = -1; hide_tooltip(); dirty_ = true; return;
        case Kind::PointerDown: hide_tooltip(); return press(e);
        case Kind::PointerUp:
            if (dragged_sidebar_width_ > 0) change_settings([width = dragged_sidebar_width_](Settings &s) { s.sidebar_width = width; });
            dragged_sidebar_width_ = 0;
            if (std::exchange(drag_, Drag::None) == Drag::Select) finish_click(e);
            drop_card();
            dirty_ = true;
            if (const std::string link = std::exchange(pressed_link_, {}); !link.empty() && text().selection().empty()) follow_link(link, e.mods.ctrl);
            return;
        case Kind::Scroll: return wheel(e);
        case Kind::OpenFile: requested_.push_back(e.path); return open_requested();
    }
}

void App::wheel(const Event &e) {
    const float line = kTextSize * kTextLineHeight;
    const float amount = px(e.smooth_device ? e.delta * kTouchpadSpeed : e.delta / kWheelStep * kWheelLines * line);
    dirty_ = true;
    if (dialog_ != Dialog::None || settings_open_ || !menu_.empty() || field_ == Field::Commit) return;
    if (picking()) { if (!e.horizontal) picker_scroll_ += amount; return; }
    if (e.y > px(kTitleBarHeight) && (e.x < content_left() || e.x >= content_right())) { if (!e.horizontal) sidebar_scroll_ += amount; return; }
    if (has_document() && showing_board() && board_wheel(e, amount)) return;
    if (e.horizontal) return;
    if (peek_ && peek_area().contains(e.x, e.y)) { peek_->scroll += amount; return; } // limited when drawing
    const Columns column = columns();
    if (!has_document()) { home_scroll_ += amount; return; } // limited when drawing
    if (column.outline_width > 0 && e.x >= column.outline_x && e.x < column.outline_x + column.outline_width && e.y > content_top()) { outline_scroll_ += amount; return; }
    scroll_to(scroll_target_ + amount, !e.smooth_device);
}

// Quick clicks in one place count up to three, then start again.
uint32_t App::count_click(const Event &e) {
    const bool again = e.time_ms - last_click_.time_ms < kDoubleClickMs && std::hypot(e.x - last_click_.x, e.y - last_click_.y) <= px(kDragThreshold);
    last_click_ = {e.time_ms, again && last_click_.count < kMaxClicks ? last_click_.count + 1 : 1, e.x, e.y};
    return last_click_.count;
}

void App::press(const Event &e) {
    dirty_ = true;
    pressed_link_.clear();
    if (e.button == kSideButton || e.button == kExtraButton) return dialog_ == Dialog::None && !picking() && !settings_open_ && menu_.empty() ? run({.action = e.button == kSideButton ? Action::Back : Action::Forward}) : (void)0;
    const Hit *const under = hit_at(e.x, e.y);
    const Hit hit = under ? *under : Hit{}; // running it may redraw and invalidate the list
    if (hit.action != Action::Suggestion && hit.action != Action::Blocked) close_suggestions();
    if (hit.action < Action::ShowChange && hit.action != Action::Blocked) peek_.reset();
    if (e.button == kMiddleButton) {
        if (hit.action == Action::SelectTab || hit.action == Action::CloseTab) close_tab(hit.index);
        if (hit.action == Action::TreeRow) open_tree_row(hit.index, true);
        if (hit.action == Action::Link) follow_link(std::string(text().doc.links[hit.index]), true);
        if (hit.action == Action::CardLink) follow_link(std::string(board_.links[hit.index]), true);
        if (hit.action == Action::FoundName) open_path(std::string(search_.by_name()[hit.index].path), true);
        if (hit.action == Action::FoundContent) open_path(std::string(search_.by_content()[hit.index].path), true);
        return;
    }
    if (e.button == kRightButton) {
        menu_.clear();
        if (field_ != Field::None && !picking()) blur();
        return open_context_menu(hit);
    }
    if (e.button != kLeftButton) return;

    const uint32_t clicks = count_click(e);
    const bool double_click = clicks == 2;
    const auto unit = (SelectUnit)(clicks - 1);
    if (const uint32_t edge = resize_edge(e.x, e.y)) return window_->start_resize(edge);
    const bool keeps_field = picking() || field_ == Field::Commit || hit.action == Action::FocusField || (field_ == Field::Link && (hit.action == Action::SaveLink || hit.action == Action::Blocked));
    const bool in_popup = !menu_.empty() || suggestions_ || (field_ == Field::Link && keeps_field);
    const bool in_card = in_popup || hit.action == Action::CardText || hit.action == Action::Link || hit.action == Action::Task;
    if (board_.open && !board_.open->window && !in_card) close_card(true);
    if (field_ != Field::None && !keeps_field) blur();
    if (hit.action == Action::SelectTab) {
        if (double_click) return start_rename(hit.index);
        drag_ = Drag::Tab;
        drag_tab_ = hit.index;
        drag_offset_ = e.x;
    }
    if (hit.action == Action::CardLink && e.mods.ctrl) return follow_link(std::string(board_.links[hit.index]), true);
    if (hit.action == Action::Card) {
        drag_ = Drag::Card;
        board_.drag = CardDrag{.card = card_place(hit.index), .start_x = e.x, .start_y = e.y};
        return;
    }
    if (hit.action == Action::FocusField) return press_field(e, hit, unit);
    const bool places_caret = hit.action == Action::CardText || hit.action == Action::Link;
    if (under && !places_caret) return run(hit);
    if (!board_.open && e.y < px(kTitleBarHeight)) {
        if (!window_) return;
        return double_click ? window_->toggle_maximized() : window_->start_move();
    }
    if (!has_document() || (showing_board() && !board_.open)) return;
    if (!board_.open && (e.y < content_top() || e.x < content_left() || e.x >= content_right())) return;
    if (e.x >= content_right() - px(kScrollbarWidth) && max_scroll() > 0) {
        const float thumb = viewport_height() * viewport_height() / (viewport_height() + max_scroll());
        const float top = content_top() + scroll_ / max_scroll() * (viewport_height() - thumb);
        drag_ = Drag::Scrollbar;
        drag_offset_ = e.y >= top && e.y < top + thumb ? e.y - top : thumb / 2;
        return drag(e);
    }
    field_ = Field::None;
    goal_x_ = -1;
    if (editing() && !e.mods.shift && to_text_y(e.y) > text_layout().height) { text().set_caret_at_end(); return sync(true); }
    const uint32_t offset = offset_at(text().doc, text_layout(), fonts_, to_text_x(e.x), to_text_y(e.y));
    drag_unit_ = unit;
    if (unit != SelectUnit::Character) {
        select_range(unit == SelectUnit::Word ? word_around(text().doc.text, offset) : line_at(text().doc, offset));
        drag_origin_ = text().selection();
        drag_ = Drag::Select;
        return;
    }
    if (opens_link(hit, e.mods.ctrl) && !e.mods.shift) pressed_link_ = text().doc.links[hit.index];
    drag_ = Drag::Select;
    place_caret(offset, e.mods.shift);
}

void App::drag(const Event &e) {
    dirty_ = true;
    switch (drag_) {
        case Drag::None: return;
        case Drag::Sidebar:
            dragged_sidebar_width_ = std::clamp((settings().sidebar_right ? (float)width_ - e.x : e.x) / scale_, kMinSidebarWidth, kMaxSidebarWidth);
            return relayout();
        case Drag::Tab: return drag_tab(e);
        case Drag::Card: if (board_.drag) drag_card(e); return;
        case Drag::Field: return drag_field(e);
        case Drag::Scrollbar: {
            const float thumb = viewport_height() * viewport_height() / (viewport_height() + max_scroll());
            return scroll_to((e.y - drag_offset_ - content_top()) / std::max(1.0f, viewport_height() - thumb) * max_scroll(), false);
        }
        case Drag::Select:
            extend_selection(offset_at(text().doc, text_layout(), fonts_, to_text_x(e.x), to_text_y(e.y)));
            if (board_.open) return sync(true);
            if (e.y > height_) scroll_to(scroll_ + (e.y - height_), false);
            if (e.y < content_top()) scroll_to(scroll_ + (e.y - content_top()), false);
            return;
    }
}

// Moves the tab once the pointer has passed the middle of its neighbour, so tabs of different width do not flicker.
void App::drag_tab(const Event &e) {
    if (std::abs(e.x - drag_offset_) < px(kDragThreshold)) return;
    for (const Hit &hit : hits_) {
        if (hit.action != Action::SelectTab || hit.index == drag_tab_ || e.x < hit.rect.x || e.x >= hit.rect.x + hit.rect.w) continue;
        const float middle = hit.rect.x + hit.rect.w / 2;
        if (hit.index > drag_tab_ ? e.x < middle : e.x > middle) return;
        tabs_.move(drag_tab_, hit.index);
        drag_tab_ = hit.index;
        return save_session_soon();
    }
}

void App::select_range(TextRange range) {
    text().set_caret(range.begin, false); // both before `sync`, which may show a formula differently
    text().set_caret(range.end, true);
    sync(editing());
}

void App::extend_selection(uint32_t offset) {
    if (drag_unit_ == SelectUnit::Character) return place_caret(offset, true);
    const Selected selected = span_of(drag_origin_, drag_unit_ == SelectUnit::Word ? word_around(text().doc.text, offset) : line_at(text().doc, offset));
    text().set_caret(selected.anchor, false);
    text().set_caret(selected.focus, true);
    sync(false);
}

void App::press_field(const Event &e, const Hit &hit, SelectUnit unit) {
    const auto which = (Field)hit.index;
    if (field_ != which) focus(which);
    TextField &f = field(which);
    drag_offset_ = hit.rect.x + px(kFieldMargin);
    const size_t offset = field_offset_at(which, e.x - drag_offset_);
    const TextRange clicked = unit == SelectUnit::Character ? TextRange{(uint32_t)offset, (uint32_t)offset} : unit == SelectUnit::Word ? word_around(f.text, offset) : TextRange{0, (uint32_t)f.text.size()};
    f.select(e.mods.shift ? f.anchor : clicked.begin, clicked.end);
    drag_ = Drag::Field;
    drag_unit_ = unit;
    drag_origin_ = e.mods.shift ? TextRange{(uint32_t)f.anchor, (uint32_t)f.anchor} : clicked;
}

void App::drag_field(const Event &e) {
    if (field_ == Field::None || drag_unit_ == SelectUnit::Line) return;
    TextField &f = field(field_);
    const size_t offset = field_offset_at(field_, e.x - drag_offset_);
    const Selected selected = span_of(drag_origin_, drag_unit_ == SelectUnit::Word ? word_around(f.text, offset) : TextRange{(uint32_t)offset, (uint32_t)offset});
    f.select(selected.anchor, selected.focus);
}

// Clicked formulas show what they are made of, with the caret at its beginning.
void App::finish_click(const Event &e) {
    if (!editing() || !pressed_link_.empty() || !text().selection().empty()) return;
    const float x = to_text_x(e.x), y = to_text_y(e.y);
    const auto &runs = text_layout().runs;
    const auto clicked = std::ranges::find_if(runs, [&](const Run &r) { return r.formula != kNoFormula && r.end > r.begin && Rect{r.x, r.top, r.width, r.height}.contains(x, y); });
    if (clicked != runs.end()) text().enter_formula(clicked->begin);
    sync(true);
}

void App::run(const Hit &hit) {
    dirty_ = true;
    switch (hit.action) {
        case Action::None:
        case Action::Blocked: return;
        case Action::Outline: return change_settings([](Settings &s) { s.outline_open = !s.outline_open; });
        case Action::Print: return print();
        case Action::Toolbar: return change_settings([](Settings &s) { s.toolbar_open = !s.toolbar_open; });
        case Action::Find: return find_open_ ? close_find() : open_find(Field::Query);
        case Action::Task: text().edit([&](const EditContext &c) { return toggle_task(c, hit.index); }); return sync(false);
        case Action::Command: menu_.clear(); return command((Command)hit.index);
        case Action::SaveLink: return apply_link(std::string(field(Field::Link).text));
        case Action::Replace: return replace_match();
        case Action::ReplaceAll: return replace_all();
        case Action::DialogButton: return answer_dialog(hit.index);
        case Action::Theme: return toggle_dark();
        case Action::Settings: settings_open_ = true; return;
        case Action::CloseSettings: settings_open_ = false; return;
        case Action::Setting: return choose_setting(hit.index >> 8, hit.index & 0xFF);
        case Action::ResetZoom: return zoom_by(0);
        case Action::Minimize: if (window_) window_->minimize(); return;
        case Action::Maximize: if (window_) window_->toggle_maximized(); return;
        case Action::Close: return leave_document([this] { quit_ = true; }, true);
        case Action::Heading: return scroll_to(block_y(hit.index), true);
        case Action::Fold: {
            const std::string text = editor_.doc.block_text(editor_.doc.blocks[hit.index]);
            if (!folded_.erase(text)) folded_.insert(text);
            return;
        }
        case Action::Home: return switch_to([this] { tabs_.active = TabList::kHome; });
        case Action::SelectTab: { const size_t index = hit.index; if (index != tabs_.active) switch_to([this, index] { tabs_.active = index; }); return; }
        case Action::CloseTab: return close_tab(hit.index);
        case Action::NewTab: return new_document();
        case Action::Back:
        case Action::Forward: {
            const bool forward = hit.action == Action::Forward;
            const Tab *tab = tabs_.current();
            if (tab && !(forward ? tab->forward : tab->back).empty()) switch_to([this, forward] { tabs_.step_history(forward); });
            return;
        }
        case Action::Reveal: return show_in_file_manager(editor_.path());
        case Action::RecentFile: return open_recent(store_.data().recent_files[hit.index]);
        case Action::RecentFolder: return open_folder(std::string(store_.data().recent_folders[hit.index]));
        case Action::Sidebar: return change_settings([](Settings &s) { s.sidebar_open = !s.sidebar_open; });
        case Action::SidebarArea: return;
        case Action::SidebarEdge: drag_ = Drag::Sidebar; return;
        case Action::TreeRow: return open_tree_row(hit.index, false);
        case Action::TogglePin: tree_.toggle_pin(std::string(tree_.rows()[hit.index].path)); return tree_changed();
        case Action::SortTree: return toggle_sort();
        case Action::SearchTree: return search_open_ ? close_search() : open_search();
        case Action::NewTreeFile: return start_new_file(tree_.root());
        case Action::FolderMenu: return open_folder_menu(hit.rect);
        case Action::FoundName: return open_path(std::string(search_.by_name()[hit.index].path), false);
        case Action::FoundContent: return open_path(std::string(search_.by_content()[hit.index].path), false);
        case Action::PickFile: return open_picker(false);
        case Action::PickFolder: return open_picker(true);
        case Action::PickerEntry: return choose_picker_entry(hit.index);
        case Action::PickerUp: return enter_picker_directory(std::string(parent_path(picker_.directory())));
        case Action::PickerAccept: return accept_picker();
        case Action::ClosePicker:
        case Action::CancelField: return blur();
        case Action::NewBoard: return create_board(working_directory());
        case Action::BoardText: return toggle_board_text();
        case Action::Link:
        case Action::FocusField:
        case Action::Card:
        case Action::CardText: return; // see press
        case Action::CardLink: return follow_link(std::string(board_.links[hit.index]));
        case Action::CardDetails: return open_card(card_place(hit.index), true);
        case Action::CloseCard: return close_card(true);
        case Action::DeleteCard: board_.deleting = card_place(hit.index); dialog_ = Dialog::DeleteCard; return;
        case Action::NewCard: return start_new_card(hit.index, false);
        case Action::NewCardOnTop: return start_new_card(hit.index, true);
        case Action::NewColumn: return start_new_column();
        case Action::CollapseColumn: edit_board([&](std::string_view source) { return toggle_collapsed(source, hit.index); }); return;
        case Action::DeleteColumn: board_.deleting = {hit.index, 0}; dialog_ = Dialog::DeleteColumn; return;
        case Action::MenuItem: return choose_menu_item(hit.index);
        case Action::CloseMenu: menu_.clear(); return;
        case Action::StartCommit: return start_commit(false);
        case Action::StartCommitAndPush: return start_commit(true);
        case Action::Commit: return commit(field(Field::Commit).text);
        case Action::Revert: dialog_ = Dialog::Revert; return;
        case Action::Pull: return pull();
        case Action::Push: return push();
        case Action::Suggestion: return choose_suggestion(hit.index);
        case Action::ShowChange: return peek_ && peek_->change == hit.index ? peek_.reset() : show_change(hit.index);
        case Action::NextChange: return step_change(true);
        case Action::PreviousChange: return step_change(false);
        case Action::RevertChange: return revert_change();
        case Action::ClosePeek: return peek_.reset();
        case Action::ForgetFile: { const std::string path = store_.data().recent_files[hit.index]; store_.change([path](Session &s) { std::erase(s.recent_files, path); }); return save_session_soon(); }
        case Action::ForgetFolder: { const std::string path = store_.data().recent_folders[hit.index]; store_.change([path](Session &s) { std::erase(s.recent_folders, path); }); return save_session_soon(); }
    }
}

// ---- Keyboard ----

void App::key(const Event &pressed) {
    Event e = pressed;
    const KeyPress usual = usual_clipboard_key({e.key, e.mods});
    e.key = usual.key;
    e.mods = usual.mods;
    dirty_ = true;
    if (dialog_ != Dialog::None) { if (e.key == kKeyReturn) answer_dialog(0); if (e.key == kKeyEscape) answer_dialog(2); return; }
    if (!menu_.empty()) { menu_.clear(); return; }
    if (settings_open_) { if (e.key == kKeyEscape) settings_open_ = false; return; }
    if (picking()) { if (!picker_key(e)) field_key(e); return; }
    if (field_ == Field::Commit) { field_key(e); return; }
    if (suggestion_key(e)) return;
    if (peek_ && e.key == kKeyEscape) return peek_.reset();
    if (board_.open && field_ != Field::Link && card_key(e)) return;
    if (field_ != Field::None && field_key(e)) return;
    if (shortcut(e) || edit_key(e)) return;
    if (has_document()) reading_key(e);
}

// Shortcuts that work everywhere; those that change the text are in edit_key.
bool App::shortcut(const Event &e) {
    const bool shift = e.mods.shift, in_table = editing() && cell_at(text().doc, text().focus);
    if (e.mods.alt && !e.mods.ctrl && !in_table && (e.key == kKeyLeft || e.key == kKeyRight)) { run({.action = e.key == kKeyLeft ? Action::Back : Action::Forward}); return true; }
    if (e.key == kKeyF3 && e.mods.alt) { step_change(!shift); return true; }
    if (e.key == kKeyF3) { show_match(shift ? match_ - 1 : match_ + 1); return true; }
    if (!e.mods.ctrl) return false;
    if (e.key == kKeyTab) { if (tabs_.tabs.size() > (has_document() ? 1u : 0u)) switch_to([this, shift] { tabs_.cycle(!shift); }); return true; }
    switch (e.key < kKeyEscape ? e.key | 0x20 : 0) { // letters regardless of Shift
        case 'd': run({.action = Action::Sidebar}); return true;
        case 'o': open_picker(shift); return true;
        case 'f': if (shift) { open_search(); return true; } if (has_document()) open_find(Field::Query); return true;
        case 'h': if (editing()) open_find(Field::Replacement); return true;
        case 't': if (shift) reopen_tab(); else run({.action = Action::Outline}); return true;
        case 'n': new_document(); return true;
        case 'p': print(); return true;
        case 'w': if (has_document()) close_tab(tabs_.active); else run({.action = Action::Close}); return true;
        case 'q': run({.action = Action::Close}); return true;
        case 'r': if (has_document()) leave_document([this] { reload(); }, true); return true;
        case ',': settings_open_ = true; return true;
        case '0': zoom_by(0); return true;
        case '+':
        case '=': zoom_by(kZoomStep); return true;
        case '-': zoom_by(1 / kZoomStep); return true;
        default: return false;
    }
}

// What is left for the document itself; most of it only matters when it is read-only.
void App::reading_key(const Event &e) {
    const float page = viewport_height() * 0.9f, line = px(kTextSize * kTextLineHeight);
    if (e.mods.ctrl) {
        if ((e.key | 0x20) == 'a') { place_caret(0, false); place_caret((uint32_t)text().doc.text.size(), true); }
        if ((e.key | 0x20) == 'c') copy_selection();
        return;
    }
    switch (e.key) {
        case kKeyEscape: if (find_open_) return close_find(); editor_.anchor = editor_.focus; return;
        case kKeyHome: return scroll_to(0, true);
        case kKeyEnd: return scroll_to(max_scroll(), true);
        case kKeyPageUp: return scroll_to(scroll_target_ - page, true);
        case kKeyPageDown: return scroll_to(scroll_target_ + page, true);
        case ' ': return scroll_to(scroll_target_ + (e.mods.shift ? -page : page), true);
        case kKeyUp:
        case 'k': return scroll_to(scroll_target_ - 2 * line, true);
        case kKeyDown:
        case 'j': return scroll_to(scroll_target_ + 2 * line, true);
        default: return;
    }
}

// ---- Text fields ----

void App::focus(Field which) {
    if (field_ != which) blur();
    field_ = which;
    dirty_ = true;
}

void App::blur() {
    const Field left = std::exchange(field_, Field::None);
    dirty_ = true;
    if (left == Field::Rename || left == Field::NewFile) field(left).set("");
    if (left != Field::NewCard && left != Field::NewColumn) return;
    const std::string typed = std::exchange(field(left).text, {}); // like leaving a card, this keeps what was typed
    edit_board([&](std::string_view source) { return left == Field::NewCard ? add_card(source, board_.new_card_column, board_.new_card_on_top, typed) : add_column(source, typed); });
}

bool App::field_key(const Event &e) {
    TextField &active = field(field_);
    if (e.key == kKeyEscape) { cancel_field(); return true; }
    if (e.key == kKeyReturn) { submit_field(e.mods.shift); return true; }
    if (e.key == kKeyTab && !e.mods.ctrl) {
        if (editing() && field_ == Field::Query) focus(Field::Replacement);
        else if (field_ == Field::Replacement) focus(Field::Query);
        return true;
    }
    const char32_t letter = e.mods.ctrl && e.key < kKeyEscape ? e.key | 0x20 : 0;
    if ((letter == 'c' || letter == 'x') && window_ && !active.selected().empty()) window_->copy_text(std::string(active.selected()));
    if (letter == 'x') active.insert("");
    if (letter == 'v') {
        TextFormat format;
        if (window_) active.insert(decode_text(window_->clipboard_text(), format));
    }
    if (letter == 'v' || letter == 'x') field_changed();
    if (letter == 'c' || letter == 'x' || letter == 'v') return true;
    const TextField::Result result = active.key(e.key, e.mods);
    if (result == TextField::Result::Changed) field_changed();
    return result != TextField::Result::Ignored;
}

void App::field_changed() {
    if (field_ == Field::Search) return search_changed();
    if (field_ == Field::CardTitle) return sync_card(false);
    if (picking()) { picker_.filter(field(Field::Picker).text); picker_scroll_ = 0; return; }
    if (field_ != Field::Query) return;
    update_matches();
    show_first_match();
}

void App::submit_field(bool shift) {
    switch (field_) {
        case Field::Query: return show_match(shift ? match_ - 1 : match_ + 1);
        case Field::Replacement: return replace_match();
        case Field::Rename: { const std::string name = field(field_).text; blur(); return rename_tab(renaming_tab_, name); }
        case Field::NewCard:
        case Field::NewColumn: return blur();
        case Field::NewFile: { const std::string name = field(field_).text; blur(); return create_new_file(name); }
        case Field::Link: return apply_link(std::string(field(field_).text));
        case Field::Commit: return commit(std::string(field(field_).text));
        case Field::Picker: return choose_picker_entry(picker_.selected());
        default: return;
    }
}

void App::cancel_field() {
    if (field_ == Field::Search) return close_search();
    if (field_ == Field::NewCard || field_ == Field::NewColumn) field(field_).set("");
    if (field_ == Field::Query || field_ == Field::Replacement) return close_find();
    blur();
}
