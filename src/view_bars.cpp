// The bars above the document: window and tabs, file header, formatting, find.
#include "app.h"
#include "row_style.h"
#include "paths.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace {

constexpr float kButtonSize = 28, kHeaderButton = 26, kWindowButton = 24;
constexpr float kMinTabWidth = 64, kUsualTabWidth = 100, kMaxTabWidth = 200, kTabHeight = 28, kTabGap = 4, kTabCloseSize = 18;

} // namespace

void App::draw_title_bar(Canvas &canvas) {
    const float height = px(kTitleBarHeight), side = px(kButtonSize), y = (height - side) / 2, gap = px(4), round = px(kWindowButton);
    canvas.fill({0, 0, (float)width_, height}, theme()[Role::Sidebar]);
    canvas.fill({0, height - 1, (float)width_, 1}, theme()[Role::Border]);
    const float system_buttons = window_ ? window_->system_buttons_width() : 0;
    float left = px(8 + system_buttons);
    icon_button(canvas, {left, y, side, side}, {.icon = Icon::Folder, .action = Action::Sidebar, .tip = "Files  Ctrl+D", .active = sidebar_width() > 0});
    left += side + gap;
    icon_button(canvas, {left, y, side, side}, {.icon = Icon::Home, .action = Action::Home, .tip = "Home", .active = !has_document()});
    left += side + gap;

    float right = (float)width_ - px(8);
    if (system_buttons == 0) for (const IconButton &b : {IconButton{.icon = Icon::Cross, .action = Action::Close, .danger = true}, {.icon = Icon::Maximize, .action = Action::Maximize}, {.icon = Icon::Minimize, .action = Action::Minimize}}) {
        right -= round;
        const Rect circle{right, (height - round) / 2, round, round};
        canvas.fill_round(circle, round / 2, theme()[hovered(circle) ? (b.danger ? Role::Danger : Role::BorderStrong) : Role::Hover]);
        draw_icon(canvas, b.icon, circle, px(12), hovered(circle) && b.danger ? 0xFFFFFFFF : theme()[Role::Secondary]);
        hits_.push_back({b.action, 0, circle, {}});
        right -= px(6);
    }
    right -= px(8);
    const bool dark = theme().dark();
    for (const IconButton &b : {IconButton{.icon = dark ? Icon::Sun : Icon::Moon, .action = Action::Theme, .tip = dark ? "Light  Ctrl+T" : "Dark  Ctrl+T"}, {.icon = Icon::Sliders, .action = Action::Settings, .tip = "Settings  Ctrl+,"}}) {
        right -= side;
        icon_button(canvas, {right, y, side, side}, b);
    }
    if (settings().zoom != 1) {
        const std::string percent = std::to_string(std::lround(settings().zoom * 100)) + "%";
        right -= label_width(percent, Face::Sans, px(kUiTextSize)) + px(18) + gap;
        text_button(canvas, percent, right, y, side, {.action = Action::ResetZoom, .tip = "Reset zoom  Ctrl+0"}, false);
    }
    draw_tabs(canvas, left, right - gap);
}

// Tabs share the space evenly once they do not fit; if even that is too little, the ones around the active tab are shown.
void App::draw_tabs(Canvas &canvas, float left, float right) {
    const float side = px(kButtonSize), gap = px(kTabGap), available = right - left - side - gap, top = px((kTitleBarHeight - kTabHeight) / 2), size = px(kUiTextSize);
    const size_t count = tabs_.tabs.size();
    std::vector<float> widths;
    float total = 0;
    for (const Tab &tab : tabs_.tabs) {
        widths.push_back(std::clamp(label_width(tab_title(tab), Face::Sans, size) + px(38), px(kUsualTabWidth), px(kMaxTabWidth)));
        total += widths.back() + gap;
    }
    size_t first = 0;
    if (total > available && count) {
        const float even = std::max(px(kMinTabWidth), std::floor(available / (float)count - gap));
        std::ranges::fill(widths, even);
        const auto fitting = std::max<size_t>(1, (size_t)(available / (even + gap)));
        if (has_document() && tabs_.active >= fitting) first = tabs_.active - fitting + 1;
    }
    float x = left;
    for (size_t i = first; i < count && (x + widths[i] <= left + available || i == first); i++) {
        draw_tab(canvas, i, {x, top, widths[i], px(kTabHeight)});
        x += widths[i] + gap;
    }
    if (available > 0) icon_button(canvas, {x, (px(kTitleBarHeight) - side) / 2, side, side}, {.icon = Icon::Plus, .action = Action::NewTab, .tip = "New file  Ctrl+N"});
}

void App::draw_tab(Canvas &canvas, size_t index, const Rect &area) {
    const Tab &tab = tabs_.tabs[index];
    const bool active = index == tabs_.active, over = hovered(area), unsaved = active && (editor_.dirty() || card_changed());
    const auto id = (uint32_t)index;
    if (active || over) canvas.fill_round(area, px(8), theme()[active ? Role::Hover : Role::CodeBackground]);
    if (field_ == Field::Rename && renaming_tab_ == index) return draw_field(canvas, Field::Rename, {area.x + px(10), area.y, area.w - px(20), area.h}, "");
    const Role role = tab.deleted ? Role::Danger : active ? Role::Text : Role::Secondary;
    const float side = px(kTabCloseSize);
    const Rect close{area.x + area.w - side - px(5), area.y + (area.h - side) / 2, side, side};
    hits_.push_back({Action::SelectTab, id, area, tab.deleted ? "This file was deleted" : ""});
    const bool marked = active || over || unsaved;
    draw_label_in(canvas, tab_title(tab), {area.x + px(12), area.y, area.w - px(marked ? 36 : 20), area.h}, Face::Sans, px(kUiTextSize), theme()[role]);
    if (unsaved && !over) { canvas.fill_round({close.x + px(5), close.y + px(5), px(8), px(8)}, px(4), theme()[Role::Secondary]); return; }
    if (!marked) return;
    if (hovered(close)) canvas.fill_round(close, px(4), theme()[Role::BorderStrong]);
    draw_icon(canvas, Icon::Cross, close, px(11), theme()[Role::Secondary]);
    hits_.push_back({Action::CloseTab, id, close, "Close  Ctrl+W"});
}

void App::draw_header(Canvas &canvas) {
    const float top = px(kTitleBarHeight), height = px(kHeaderHeight), side = px(kHeaderButton), y = top + (height - side) / 2;
    const Columns column = columns(); // lined up with the text, so it stays in place with it
    canvas.fill({0, top, (float)width_, height}, theme()[Role::Canvas]);
    canvas.fill({0, top + height - 1, (float)width_, 1}, theme()[Role::Border]);
    const Tab &tab = *tabs_.current();
    float x = column.text_x;
    const IconButton buttons[] = {
        {.icon = Icon::Outline, .action = Action::Outline, .tip = "Outline  Ctrl+B", .active = settings().outline_open && !headings_.empty(), .enabled = !headings_.empty()},
        {.icon = Icon::ChevronLeft, .action = Action::Back, .tip = "Back  Alt+Left", .enabled = !tab.back.empty()},
        {.icon = Icon::ChevronRight, .action = Action::Forward, .tip = "Forward  Alt+Right", .enabled = !tab.forward.empty()},
        {.icon = Icon::Reveal, .action = Action::Reveal, .tip = "Show in file manager"}};
    for (const IconButton &b : buttons) {
        icon_button(canvas, {x, y, side, side}, b);
        x += side + px(b.action == Action::Back ? 0 : 6);
    }
    float end = column.text_x + column.text_width - side;
    if (board_model_) {
        const std::string_view label = board_as_text_ ? "Board" : "Text";
        end += side - label_width(label, Face::Sans, px(kUiTextSize)) - px(18);
        text_button(canvas, label, end, y, side, {.action = Action::BoardText, .tip = board_as_text_ ? "Show the board" : "Edit as text"}, true);
        end -= side + px(6);
    }
    if (showing_board()) end += side + px(2);
    else icon_button(canvas, {end, y, side, side}, {.icon = Icon::Search, .action = Action::Find, .tip = "Find  Ctrl+F", .active = find_open_});
    if (editing() && !showing_board()) {
        end -= side + px(2);
        icon_button(canvas, {end, y, side, side}, {.icon = Icon::Format, .action = Action::Toolbar, .tip = "Formatting", .active = settings().toolbar_open});
    }
    if (can_print()) {
        end -= side + px(2);
        icon_button(canvas, {end, y, side, side}, {.icon = Icon::Print, .action = Action::Print, .tip = "Print  Ctrl+P"});
    }
    if (const GitState state = git_state(editor_.path()); state != GitState::None && editing()) {
        end -= side + px(10);
        icon_button(canvas, {end, y, side, side}, {.icon = Icon::Revert, .action = Action::Revert, .tip = "Revert to the last commit", .enabled = state != GitState::Untracked && state != GitState::Added});
        end -= side;
        icon_button(canvas, {end, y, side, side}, {.icon = Icon::ArrowUp, .action = Action::StartCommitAndPush, .tip = "Commit and push this file"});
        end -= side;
        icon_button(canvas, {end, y, side, side}, {.icon = Icon::Check, .action = Action::StartCommit, .tip = "Commit this file"});
        end -= px(18);
        const char letter = git_letter(state);
        draw_label_in(canvas, {&letter, 1}, {end, top, px(18), height}, Face::Bold, px(kUiTextSize - 1), git_color(state));
    }
    draw_path(canvas, {x + px(4), top, end - x - px(12), height});
}

void App::draw_path(Canvas &canvas, const Rect &area) {
    const float size = px(kUiTextSize - 1);
    const std::string directory = shortened_path(editor_.path()), name(file_name(editor_.path()));
    float x = area.x;
    const auto part = [&](std::string_view text, Face face, Role role) {
        if (area.x + area.w > x) x += draw_label(canvas, text, x, area.y + fonts_.baseline(face, size, area.h), area.x + area.w - x, face, size, theme()[role]);
    };
    part(directory, Face::Mono, Role::Muted);
    part(name, Face::MonoBold, Role::Text);
    if (!read_only_reason_.empty()) part("  " + read_only_reason_, Face::Sans, Role::Danger);
}

// Of the selection, or of what is typed at the caret.
uint16_t App::text_style() const {
    if (!editor_.selection().empty()) return common_style(editor_.doc, editor_.selection());
    for (const Span &s : editor_.doc.spans) if (s.begin < editor_.focus && s.end >= editor_.focus) return s.style;
    return 0;
}

// Buttons are lit while the row or text at the caret has their style; another click takes it away.
void App::draw_toolbar(Canvas &canvas) {
    struct Item { Command command; std::string_view label; Face face = Face::Sans; };
    static constexpr Item kText[] = {
        {Command::Bold, "B", Face::Bold}, {Command::Italic, "I", Face::Italic}, {Command::Strike, "S"}, {Command::Code, "<>", Face::Mono}, {Command::Link, "Link"},
        {Command::Heading1, "H1"}, {Command::Heading2, "H2"}, {Command::Heading3, "H3"}, {Command::Bullet, "List"}, {Command::Numbered, "1."}, {Command::Task, "Task"},
        {Command::Quote, "Quote"}, {Command::CodeBlock, "Code"}, {Command::Table, "Table"}, {Command::Rule, "Line"}};
    static constexpr Item kTable[] = {
        {Command::Bold, "B", Face::Bold}, {Command::Italic, "I", Face::Italic}, {Command::Strike, "S"}, {Command::Code, "<>", Face::Mono}, {Command::Link, "Link"},
        {Command::RowAbove, "+ Row above"}, {Command::RowBelow, "+ Row below"}, {Command::DeleteRow, "Delete row"}, {Command::ColumnLeft, "+ Col left"}, {Command::ColumnRight, "+ Col right"},
        {Command::DeleteColumn, "Delete col"}, {Command::AlignLeft, "Left"}, {Command::AlignCenter, "Center"}, {Command::AlignRight, "Right"}};
    const float top = px(kTitleBarHeight + kHeaderHeight), height = px(kToolbarHeight), left = columns().text_x, right = content_right();
    canvas.fill({0, top, (float)width_, height}, theme()[Role::Canvas]);
    canvas.fill({0, top + height - 1, (float)width_, 1}, theme()[Role::Border]);
    if (editor_.doc.plain) return draw_label_in(canvas, "Plain text", {left, top, px(200), height}, Face::Sans, px(kUiTextSize), theme()[Role::Muted]);
    const std::optional<size_t> cell = cell_at(editor_.doc, editor_.focus);
    const RowStyles rows = row_styles(editor_.context());
    const bool in_code = rows.code && !rows.text;
    const auto is_row_style = [](Command c) { return c >= Command::Heading1 && c <= Command::CodeBlock; };
    const auto row_style = [](Command c) { return (RowStyle)((size_t)c - (size_t)Command::Heading1); };
    const uint16_t style = text_style();
    const auto active = [&](Command c) {
        switch (c) {
            case Command::Bold: return (style & kBold) != 0;
            case Command::Italic: return (style & kItalic) != 0;
            case Command::Strike: return (style & kStrike) != 0;
            case Command::Code: return (style & kCode) != 0;
            case Command::Link: return link_in(editor_.doc, editor_.source(), editor_.selection()).has_value();
            case Command::AlignLeft: return cell && editor_.doc.cells[*cell].align == Align::Left;
            case Command::AlignCenter: return cell && editor_.doc.cells[*cell].align == Align::Center;
            case Command::AlignRight: return cell && editor_.doc.cells[*cell].align == Align::Right;
            default: return is_row_style(c) && rows.has(row_style(c));
        }
    };
    const auto enabled = [&](Command c) { return !in_code || c == Command::CodeBlock; }; // code has no formatting
    float x = left;
    for (const Item &item : cell ? std::span<const Item>(kTable) : std::span<const Item>(kText)) {
        if (x + label_width(item.label, item.face, px(kUiTextSize)) + px(26) > right) break; // no room; the shortcut still works
        x = text_button(canvas, item.label, x, top + px(4), height - px(9), {.action = Action::Command, .index = (uint32_t)item.command}, enabled(item.command) && active(item.command), item.face, enabled(item.command)) + px(2);
        if (item.command == Command::Link || item.command == Command::Heading3 || item.command == Command::DeleteRow || item.command == Command::DeleteColumn) x += px(10);
    }
}

void App::draw_find_bar(Canvas &canvas) {
    const float size = px(kUiTextSize), row = px(36), width = std::min(px(360), content_right() - content_left() - px(32)), padding = px(12), count_width = px(84);
    const Rect bar{content_right() - width - px(20), content_top() + px(10), width, editing() ? 2 * row : row};
    draw_popup(canvas, bar, px(8));
    hits_.push_back({Action::Blocked, 0, bar, {}});
    const std::string count = field(Field::Query).text.empty() ? "" : matches_.empty() ? "no matches" : std::to_string(match_ == kNone ? 0 : match_ + 1) + " / " + std::to_string(matches_.size());
    draw_field(canvas, Field::Query, {bar.x + padding, bar.y, width - count_width - 2 * padding, row}, "Find");
    draw_label_in(canvas, count, {bar.x + width - count_width, bar.y, count_width - px(8), row}, Face::Sans, size, theme()[Role::Muted]);
    if (!editing()) return;
    const float buttons = label_width("Replace", Face::Sans, size) + label_width("All", Face::Sans, size) + px(40), y = bar.y + row, height = row - px(10);
    canvas.fill({bar.x + padding, y, bar.w - 2 * padding, 1}, theme()[Role::Border]);
    draw_field(canvas, Field::Replacement, {bar.x + padding, y, width - buttons - 2 * padding, row}, "Replace with");
    const float next = text_button(canvas, "Replace", bar.x + bar.w - buttons, y + px(5), height, {.action = Action::Replace}, false);
    text_button(canvas, "All", next, y + px(5), height, {.action = Action::ReplaceAll}, false);
}
