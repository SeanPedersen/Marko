// The context menu of text, and the small window that asks where a link leads.
#include "app.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr size_t kMaxSearchBytes = 200, kMaxAddressBytes = 2000;

bool is_web_address(std::string_view text) {
    const bool starts = text.starts_with("https://") || text.starts_with("http://") || text.starts_with("www.");
    return starts && text.size() <= kMaxAddressBytes && std::ranges::none_of(text, [](char c) { return (unsigned char)c <= ' '; });
}

std::string without_pictures(std::string text) {
    for (size_t at = text.find(kImageCharacter); at != text.npos; at = text.find(kImageCharacter, at)) text.erase(at, kImageCharacter.size());
    return text;
}

std::string first_words(std::string_view text) { // of the first line that has any
    const size_t begin = text.find_first_not_of(" \t\n");
    if (begin == text.npos) return {};
    text = text.substr(begin, text.find('\n', begin) - begin);
    size_t end = std::min(text.size(), kMaxSearchBytes);
    while (end < text.size() && (text[end] & 0xC0) == 0x80) end--;
    text = text.substr(0, end);
    return std::string(text.substr(0, text.find_last_not_of(' ') + 1));
}

} // namespace

std::string App::selected_text() {
    const TextRange r = text().selection();
    return without_pictures(std::string(text().doc.slice(r.begin, r.end)));
}

void App::copy_selection() {
    if (window_ && !text().selection().empty()) window_->copy_text(selected_text());
}

void App::cut_selection() {
    copy_selection();
    goal_x_ = -1;
    if (!text().selection().empty()) text().edit(erase_backward);
    sync(true);
}

bool App::over_text(const Hit &hit, float x, float y) const {
    if (hit.action != Action::None && hit.action != Action::Link && hit.action != Action::Task && hit.action != Action::CardText) return false;
    if (board_.open) return hit.action != Action::None;
    return has_document() && !showing_board() && y >= content_top() && x >= content_left() && x < content_right() - px(kScrollbarWidth);
}

// A click on the selection keeps it; anywhere else it moves the caret there, so the menu is about what was clicked.
void App::open_text_menu(const Hit &hit) {
    const uint32_t offset = offset_at(text().doc, text_layout(), fonts_, to_text_x(mouse_x_), to_text_y(mouse_y_));
    const TextRange before = text().selection();
    if (before.empty() || offset < before.begin || offset > before.end) place_caret(offset, false);
    const TextRange selection = text().selection();
    const bool editable = editing(), selected = !selection.empty();
    std::vector<MenuItem> items = hit.action == Action::Link ? link_items(hit.index) : std::vector<MenuItem>{};
    const auto add = [&](MenuItem item, bool separated) { item.separated = separated && !items.empty(); items.push_back(std::move(item)); };
    if (selected && editable) add({.label = "Cut", .run = [this] { cut_selection(); }, .shortcut = "Ctrl+X"}, true);
    if (selected) add({.label = "Copy", .run = [this] { copy_selection(); }, .shortcut = "Ctrl+C"}, !editable);
    if (editable) add({.label = "Paste", .run = [this] { paste(); }, .enabled = window_ && window_->has_clipboard_text(), .shortcut = "Ctrl+V"}, !selected);
    if (!selected) add({.label = "Select all", .run = [this] { place_caret(0, false); place_caret((uint32_t)text().doc.text.size(), true); }, .shortcut = "Ctrl+A"}, !editable);
    if (const std::string query = first_words(selected_text()); !query.empty() && !tree_.root().empty()) add({.label = "Search in folder", .run = [this, query] { search_for(query); }}, true);
    open_menu(std::move(items), mouse_x_, mouse_y_);
    menu_formats_ = selected && editable && can_style(text().doc, selection);
}

std::vector<App::MenuItem> App::link_items(size_t link) {
    const std::string address = text().doc.links[link];
    const bool in_app = !address.contains("://") && !address.starts_with("mailto:");
    std::vector<MenuItem> items{{"Open link", [this, address] { follow_link(address); }}};
    if (in_app) items.push_back({.label = "Open in new tab", .run = [this, address] { follow_link(address, true); }});
    items.push_back({.label = "Copy address", .run = [this, address] { if (window_) window_->copy_text(address.starts_with(kWikiScheme) ? address.substr(kWikiScheme.size()) : address); }});
    const auto written = editing() ? link_in(text().doc, text().source(), {text().focus, text().focus}) : std::nullopt;
    if (!written || !text().selection().empty()) return items;
    items.push_back({.label = "Edit address", .run = [this] { start_link(); }, .shortcut = "Ctrl+K"});
    if (written->can_remove()) items.push_back({.label = "Remove link", .run = [this] { apply_link({}); }});
    return items;
}

// ---- Links ----

void App::start_link() {
    if (!editing() || text().doc.plain) return;
    const TextRange selection = text().selection();
    const auto link = link_in(text().doc, text().source(), selection);
    if (!can_link(text().doc, selection)) return notify("Select text within one paragraph to make it a link");
    std::string address = link ? link->address : "";
    if (!link && window_ && window_->has_clipboard_text()) {
        TextFormat format;
        address = first_words(decode_text(window_->clipboard_text(), format));
        if (!is_web_address(address)) address.clear();
    }
    focus(Field::Link);
    field(Field::Link).set(address);
    field(Field::Link).select(0, address.size());
    editing_link_ = link.has_value();
}

void App::apply_link(const std::string &address) {
    if (field_ == Field::Link) field_ = Field::None;
    const uint32_t anchor = text().anchor, focus = text().focus;
    const size_t length = text().doc.text.size();
    const bool changed = text().edit([&](const EditContext &c) { return set_link(c, address); });
    if (changed && text().doc.text.size() == length) { // only the markup is different
        text().set_caret(anchor, false);
        if (focus != anchor) text().set_caret(focus, true);
    }
    goal_x_ = -1;
    sync(true);
}

void App::draw_link_window(Canvas &canvas) {
    const auto caret = caret_rect();
    const float button_width = label_width("Save", Face::Sans, px(kUiTextSize)) + px(18), width = std::min(px(400), content_right() - content_left() - px(20)), height = px(44), gap = px(8);
    const float x = caret ? caret->x + (board_.open ? board_.x : 0) : (float)width_ / 2, line_top = (caret ? caret->y : 0) + (board_.open ? board_.y : content_top() + px(kPagePadding) - scroll_), line_bottom = line_top + (caret ? caret->h : 0);
    const float below = line_bottom + gap, y = below + height > (float)height_ - gap ? line_top - gap - height : below;
    const Rect box{std::round(std::clamp(x - width / 3, content_left() + px(10), std::max(content_left() + px(10), content_right() - width - px(10)))), std::round(std::clamp(y, content_top() + gap, std::max(content_top() + gap, (float)height_ - height - gap))), width, height};
    draw_popup(canvas, box, px(8));
    hits_.push_back({Action::Blocked, 0, box, {}});
    draw_icon(canvas, Icon::Link, {box.x + px(10), box.y, px(16), height}, px(14), theme()[Role::Muted]);
    draw_field(canvas, Field::Link, {box.x + px(36), box.y + px(6), width - px(36) - button_width - px(18), height - px(12)}, editing_link_ ? "Empty removes the link" : "Address or file");
    text_button(canvas, "Save", box.x + width - button_width - px(8), box.y + px(7), height - px(14), {.action = Action::SaveLink}, true);
}
