// The sidebar: a folder as a tree, or the results of searching it.
#include "app.h"
#include "paths.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {

constexpr float kHeaderHeight = 36, kRowHeight = 25, kFoundRowHeight = 38, kSectionHeight = 28, kIndent = 12, kButton = 24, kBranchHeight = 32, kTreeIcon = 14, kPinWidth = 18;

std::string upper(std::string_view text) {
    std::string out(text);
    for (char &c : out) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return out;
}

} // namespace

void App::draw_sidebar(Canvas &canvas) {
    const float width = sidebar_width(), top = px(kTitleBarHeight), left = settings().sidebar_right ? (float)width_ - width : 0;
    if (width <= 0) return;
    const Rect area{left, top, width, (float)height_ - top}, header{left, top, width, px(kHeaderHeight)};
    const float edge = settings().sidebar_right ? left : left + width - 1;
    canvas.fill(area, theme()[Role::Sidebar]);
    canvas.fill({edge, area.y, 1, area.h}, theme()[Role::Border]);
    hits_.push_back({Action::SidebarArea, 0, area, {}});
    const Hit resize{Action::SidebarEdge, 0, {edge - px(3), area.y, px(6), area.h}, {}};
    if (tree_.root().empty()) {
        draw_no_folder(canvas, area);
        return hits_.push_back(resize);
    }
    draw_sidebar_header(canvas, header);
    const float footer = branch_.tracked ? px(kBranchHeight) : 0;
    const Rect list{left, top + header.h, width - 1, std::max(0.0f, area.h - header.h - footer)};
    canvas.set_clip(list);
    const float height = search_open_ && !field(Field::Search).text.empty() ? draw_found(canvas, list) : draw_tree(canvas, list);
    canvas.reset_clip();
    const float limited = std::clamp(sidebar_scroll_, 0.0f, std::max(0.0f, height + px(12) - list.h));
    if (limited != sidebar_scroll_) { sidebar_scroll_ = limited; dirty_ = true; } // corrected in the next frame
    if (footer > 0) draw_branch(canvas, {settings().sidebar_right ? left + 1 : left, area.y + area.h - footer, width - 1, footer});
    hits_.push_back(resize); // above the rows
}

void App::draw_no_folder(Canvas &canvas, const Rect &area) {
    const float left = area.x + px(12), width = area.w - px(24);
    draw_label_in(canvas, "FILES", {left, area.y, width, px(kHeaderHeight)}, Face::Bold, px(kUiTextSize - 2), theme()[Role::Secondary]);
    draw_label_in(canvas, "No folder open", {left, area.y + px(kHeaderHeight), width, px(kRowHeight)}, Face::Sans, px(kUiTextSize - 0.5f), theme()[Role::Muted]);
    text_button(canvas, "Open folder", left, area.y + px(kHeaderHeight + kRowHeight + 6), px(30), {.action = Action::PickFolder, .tip = "Ctrl+Shift+O"}, true);
}

void App::draw_sidebar_header(Canvas &canvas, const Rect &area) {
    const float side = px(kButton), y = area.y + (area.h - side) / 2;
    float right = area.x + area.w - px(8);
    if (search_open_) {
        const Rect box{area.x + px(10), y, area.w - px(20), side};
        canvas.fill_round({box.x - 1, box.y - 1, box.w + 2, box.h + 2}, px(5), theme()[field_ == Field::Search ? Role::Accent : Role::BorderStrong]);
        canvas.fill_round(box, px(4), theme()[Role::Surface]);
        draw_field(canvas, Field::Search, {box.x + px(8), box.y, box.w - side - px(10), side}, "Search files");
        icon_button(canvas, {box.x + box.w - side, y, side, side}, {.icon = Icon::Cross, .action = Action::SearchTree, .tip = "Close search"});
        return;
    }
    const bool by_time = tree_.sorted_by_time();
    for (const IconButton &b : {IconButton{.icon = by_time ? Icon::SortTime : Icon::SortNames, .action = Action::SortTree, .tip = by_time ? "Newest first" : "Sorted by name"},
                                {.icon = Icon::Search, .action = Action::SearchTree, .tip = "Search files  Ctrl+Shift+F"}, {.icon = Icon::Plus, .action = Action::NewTreeFile, .tip = "New file"}}) {
        right -= side;
        icon_button(canvas, {right, y, side, side}, b);
        right -= px(2);
    }
    const Rect name{area.x + px(12), y, right - area.x - px(14), side};
    const std::string title = upper(file_name(tree_.root()));
    const float size = px(kUiTextSize - 2), used = std::min(label_width(title, Face::Bold, size), name.w - px(16));
    const Color color = theme()[hovered(name) ? Role::Text : Role::Secondary];
    draw_label_in(canvas, title, {name.x, name.y, name.w - px(16), name.h}, Face::Bold, size, color);
    draw_icon(canvas, Icon::ChevronDown, {name.x + used + px(3), name.y, px(10), name.h}, px(10), color);
    hits_.push_back({Action::FolderMenu, 0, name, "Open another folder"});
}

// The branch, how many commits it is ahead of and behind its remote, and buttons that pull and push.
void App::draw_branch(Canvas &canvas, const Rect &area) {
    const float size = px(kUiTextSize - 1), icon = px(11), height = px(kButton), y = area.y + (area.h - height) / 2;
    const bool busy = pulling() || pushing();
    hits_.push_back({Action::Blocked, 0, area, {}}); // the rows go on below it
    canvas.fill({area.x, area.y, area.w, 1}, theme()[Role::Border]);
    float right = area.x + area.w - px(8);
    const auto button = [&](std::string_view label, const Hit &hit, bool useful) {
        right -= label_width(label, Face::Sans, px(kUiTextSize)) + px(18);
        text_button(canvas, label, right, y, height, hit, useful, Face::Sans, !busy);
    };
    button(pulling() ? "Pulling…" : "Pull", {.action = Action::Pull, .tip = "Fetch and add the remote's commits"}, branch_.behind > 0);
    if (branch_.ahead > 0) button(pushing() ? "Pushing…" : "Push", {.action = Action::Push, .tip = "Push all commits of this branch"}, branch_.behind == 0);
    right -= px(6);
    for (const auto &[count, arrow, tip] : {std::tuple{branch_.behind, Icon::ArrowDown, "Commits to pull, as of the last fetch"}, {branch_.ahead, Icon::ArrowUp, "Commits not pushed yet"}}) {
        if (count == 0) continue;
        const std::string number = std::to_string(count);
        const float width = std::ceil(label_width(number, Face::Sans, size)) + 1;
        right -= width + icon + px(6);
        draw_icon(canvas, arrow, {right, area.y, icon, area.h}, icon, theme()[Role::Secondary]);
        draw_label_in(canvas, number, {right + icon + px(1), area.y, width, area.h}, Face::Sans, size, theme()[Role::Secondary]);
        hits_.push_back({Action::Blocked, 0, {right, area.y, icon + width + px(1), area.h}, tip});
    }
    draw_label_in(canvas, branch_.name, {area.x + px(12), area.y, right - area.x - px(18), area.h}, Face::Sans, size, theme()[Role::Muted]);
}

// Returns the height of all rows.
float App::draw_tree(Canvas &canvas, const Rect &area) {
    const std::vector<TreeRow> &rows = tree_.rows();
    const float row = px(kRowHeight), size = px(kUiTextSize - 0.5f), icon = px(kTreeIcon);
    size_t input_at = kNone; // where the name of a new file is typed: the first place inside its folder
    uint32_t input_depth = 0;
    if (field_ == Field::NewFile) {
        const auto parent = std::ranges::find(rows, new_file_directory_, &TreeRow::path);
        input_at = parent == rows.end() ? 0 : (size_t)(parent - rows.begin()) + 1;
        input_depth = parent == rows.end() ? 0 : parent->depth + 1;
    }
    const auto indent = [&](uint32_t depth) { return px(12) + (float)depth * px(kIndent); };
    const size_t lines = rows.size() + (input_at == kNone ? 0 : 1);
    if (lines == 0) draw_label_in(canvas, "No files here", {area.x + px(12), area.y, area.w, row}, Face::Italic, size, theme()[Role::Muted]);
    for (size_t line = (size_t)(std::max(0.0f, sidebar_scroll_) / row); line < lines; line++) {
        const Rect r{area.x, area.y + (float)line * row - sidebar_scroll_, area.w, row};
        if (r.y > area.y + area.h) break;
        if (line == input_at) {
            const float x = r.x + indent(input_depth);
            draw_icon(canvas, Icon::File, {x, r.y, icon, row}, icon, theme()[Role::Secondary]);
            const Rect box{x + icon + px(4), r.y + px(1), r.x + r.w - x - icon - px(12), row - px(2)};
            canvas.fill_round({box.x - 1, box.y - 1, box.w + 2, box.h + 2}, px(4), theme()[Role::Accent]);
            canvas.fill_round(box, px(3), theme()[Role::Surface]);
            draw_field(canvas, Field::NewFile, {box.x + px(5), box.y, box.w - px(8), box.h}, "name.md");
            continue;
        }
        const size_t index = line - (input_at != kNone && line > input_at ? 1 : 0);
        draw_tree_row(canvas, index, r, indent(rows[index].depth));
    }
    return (float)lines * row;
}

void App::draw_tree_row(Canvas &canvas, size_t index, const Rect &area, float indent) {
    const TreeRow &row = tree_.rows()[index];
    const float size = px(kUiTextSize - 0.5f), icon = px(kTreeIcon), top = px(kTitleBarHeight + kHeaderHeight);
    const Rect visible{area.x, std::max(area.y, top), area.w, area.y + area.h - std::max(area.y, top)};
    const bool usable = row.directory || row.document, active = row.path == editor_.path(), over = hovered(visible);
    if (usable && (active || over)) canvas.fill(area, theme()[active ? Role::Active : Role::Hover]);
    const Color color = with_alpha(theme()[active ? Role::Accent : row.directory || (over && usable) ? Role::Text : Role::Secondary], usable ? 1 : 0.5f);
    const float x = area.x + indent;
    float right = area.x + area.w - px(8);
    draw_icon(canvas, row.directory ? row.expanded ? Icon::FolderOpen : Icon::Folder : Icon::File, {x, area.y, icon, area.h}, icon, color);
    if (visible.h > 0) hits_.push_back({Action::TreeRow, (uint32_t)index, visible, {}});
    if (row.directory) {
        right -= px(12);
        draw_icon(canvas, row.expanded ? Icon::ChevronDown : Icon::ChevronRight, {right, area.y, px(12), area.h}, px(10), theme()[Role::Muted]);
    }
    const GitState state = git_state(row.path);
    if (state != GitState::None && !row.directory) {
        right -= px(12);
        const char letter = git_letter(state);
        draw_label_in(canvas, {&letter, 1}, {right, area.y, px(14), area.h}, Face::Bold, px(kUiTextSize - 2), git_color(state));
    }
    right -= px(kPinWidth); // kept free on every row, so names do not change when the pointer passes
    if (row.pinned || over) {
        const Rect pin{right, visible.y, px(kPinWidth), visible.h};
        draw_icon(canvas, Icon::Pin, {right, area.y, px(kPinWidth), area.h}, px(12), theme()[hovered(pin) ? Role::Text : row.pinned ? Role::Accent : Role::Muted]);
        if (visible.h > 0) hits_.push_back({Action::TogglePin, (uint32_t)index, pin, row.pinned ? "Unpin" : "Pin to top"});
    }
    draw_label_in(canvas, row.name(), {x + icon + px(6), area.y, right - x - icon - px(10), area.h}, Face::Sans, size, state == GitState::None || active ? color : git_color(state));
}

// Returns the height of all results.
float App::draw_found(Canvas &canvas, const Rect &area) {
    const float size = px(kUiTextSize - 0.5f), start = area.y - sidebar_scroll_, icon = px(kTreeIcon);
    float y = start;
    const auto section = [&](std::string_view title, std::string_view empty, const std::vector<FoundFile> &files, Action action) {
        draw_label_in(canvas, title, {area.x + px(12), y + px(4), area.w, px(kSectionHeight)}, Face::Bold, px(kUiTextSize - 2.5f), theme()[Role::Muted]);
        y += px(kSectionHeight) + px(2);
        if (files.empty()) {
            const bool waiting = search_.running() || searched_ != field(Field::Search).text;
            draw_label_in(canvas, waiting ? "Searching…" : empty, {area.x + px(12), y, area.w, px(kRowHeight)}, Face::Italic, size, theme()[Role::Muted]);
            y += px(kRowHeight);
        }
        for (size_t i = 0; i < files.size(); i++) {
            const std::string_view directory = parent_path(files[i].path);
            const bool nested = directory.size() > tree_.root().size();
            const Rect row{area.x, y, area.w, px(nested ? kFoundRowHeight : kRowHeight)};
            y += row.h;
            if (row.y + row.h < area.y || row.y > area.y + area.h) continue;
            const Rect visible{row.x, std::max(row.y, area.y), row.w, row.y + row.h - std::max(row.y, area.y)};
            const bool active = files[i].path == editor_.path(), over = hovered(visible);
            if (active || over) canvas.fill(row, theme()[active ? Role::Active : Role::Hover]);
            draw_icon(canvas, Icon::File, {row.x + px(12), row.y, icon, row.h}, icon, theme()[Role::Secondary]);
            const std::string hits = files[i].hits ? std::to_string(files[i].hits) : "";
            const float x = row.x + px(18) + icon, hits_width = label_width(hits, Face::Sans, size), text_width = row.x + row.w - x - hits_width - px(16);
            draw_label_in(canvas, file_name(files[i].path), {x, row.y + (nested ? px(2) : 0), text_width, px(nested ? 20 : kRowHeight)}, Face::Sans, size, theme()[active ? Role::Accent : Role::Text]);
            if (nested) draw_label_in(canvas, directory.substr(tree_.root().size() + 1), {x, row.y + px(19), text_width, px(16)}, Face::Sans, px(kUiTextSize - 2.5f), theme()[Role::Muted]);
            draw_label_in(canvas, hits, {row.x + row.w - hits_width - px(10), row.y, hits_width + 1, row.h}, Face::Sans, size, theme()[Role::Muted]);
            if (visible.h > 0) hits_.push_back({action, (uint32_t)i, visible, {}});
        }
    };
    section("FILE NAMES", "No matching names", search_.by_name(), Action::FoundName);
    section("CONTENTS", "Nothing found inside files", search_.by_content(), Action::FoundContent);
    return y - start;
}
