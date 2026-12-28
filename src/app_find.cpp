// Find, replace and links.
#include "app.h"
#include "file_store.h"
#include "paths.h"
#include "platform/system.h"
#include "wiki_link.h"
#include "text.h"

#include <algorithm>
#include <filesystem>

namespace {

constexpr float kMatchContext = 0.3f; // a found match is placed at this fraction of the viewport

} // namespace

void App::open_find(Field which) {
    if (showing_board()) return;
    TextField &query = field(Field::Query);
    find_open_ = true;
    const std::string selected(editor_.doc.slice(editor_.selection().begin, editor_.selection().end));
    if (!selected.empty() && !selected.contains('\n')) query.set(selected);
    query.select(0, query.text.size());
    focus(query.text.empty() ? Field::Query : which);
    update_matches();
}

void App::close_find() {
    find_open_ = false;
    field_ = Field::None;
    update_matches();
    dirty_ = true;
}

void App::update_matches() {
    matches_.clear();
    match_ = kNone;
    const std::string &query = field(Field::Query).text;
    if (!find_open_ || query.empty()) return;
    const std::string_view text = editor_.doc.text;
    for (size_t at = find_ignoring_ascii_case(text, query, 0); at != text.npos; at = find_ignoring_ascii_case(text, query, at + query.size())) matches_.push_back((uint32_t)at);
}

void App::show_match(size_t index) {
    if (matches_.empty()) return;
    match_ = index == kNone || index == kNone - 1 ? matches_.size() - 1 : index % matches_.size();
    const auto run = std::ranges::partition_point(layout_.runs, [&](const Run &r) { return r.end <= matches_[match_]; });
    dirty_ = true;
    if (run == layout_.runs.end()) return;
    const float top = run->top + px(kPagePadding);
    const bool visible = top >= scroll_target_ + px(kTitleBarHeight) && top + run->height <= scroll_target_ + viewport_height();
    if (!visible) scroll_to(top - viewport_height() * kMatchContext, true);
}

// Continues from the visible position.
void App::show_first_match() {
    for (size_t i = 0; i < matches_.size(); i++) {
        const auto run = std::ranges::partition_point(layout_.runs, [&](const Run &r) { return r.end <= matches_[i]; });
        if (run != layout_.runs.end() && run->top >= scroll_) return show_match(i);
    }
    show_match(0);
}

void App::replace_match() {
    if (matches_.empty()) return;
    const size_t index = match_ < matches_.size() ? match_ : 0;
    editor_.replace_ranges({{matches_[index], matches_[index] + (uint32_t)field(Field::Query).text.size()}}, field(Field::Replacement).text);
    sync(false);
    if (!matches_.empty()) show_match(std::min(index, matches_.size() - 1));
}

void App::replace_all() {
    std::vector<TextRange> ranges;
    for (const uint32_t at : matches_) ranges.push_back({at, at + (uint32_t)field(Field::Query).text.size()});
    const size_t count = ranges.size();
    if (!editor_.replace_ranges(ranges, field(Field::Replacement).text)) return;
    sync(false);
    notify("Replaced " + std::to_string(count));
}

// Web links go to the browser and text documents open here. Other local files are ignored, so a document cannot launch programs.
void App::follow_link(const std::string &href, bool new_tab) {
    for (const std::string_view scheme : {"http://", "https://", "mailto:"}) if (href.size() > scheme.size() && equal_ignoring_ascii_case(std::string_view(href).substr(0, scheme.size()), scheme)) return open_externally(href);
    const size_t hash = href.find('#');
    if (href.starts_with(kWikiScheme)) {
        const std::string target = href.substr(kWikiScheme.size(), hash == href.npos ? hash : hash - kWikiScheme.size());
        const auto found = find_linked_note(tree_.root(), target, editor_.path());
        return found ? open_path(*found, new_tab, hash == href.npos ? "" : anchor_slug(std::string_view(href).substr(hash + 1))) : offer_note(target, new_tab);
    }
    const std::string file = percent_decoded(href.substr(0, hash)), anchor = hash == href.npos ? "" : href.substr(hash + 1);
    if (file.empty()) return go_to_anchor(anchor);
    if (is_network_path(file)) return notify("Not opened, because it is on another computer: " + file);
    const std::string directory(parent_path(editor_.path()));
    const auto above = file.starts_with('/') ? find_from_above(directory, file, {"", ".md"}) : std::nullopt;
    const std::string target = normal_path(above ? *above : (std::filesystem::path(directory) / file).generic_string());
    const bool is_text = is_document(target) || file_stem(file_name(target)) == file_name(target); // such as LICENSE
    std::error_code unreadable;
    if (is_text && std::filesystem::is_regular_file(target, unreadable)) return open_path(target, new_tab, anchor);
    if (file_exists(target)) return show_in_file_manager(target); // starting it could run a program
    if (file_exists(target + ".md")) return open_path(target + ".md", new_tab, anchor);
    notify("Not found: " + file);
}

void App::offer_note(const std::string &target, bool new_tab) {
    const auto path = new_note_path(tree_.root(), target, editor_.path());
    if (!path || file_exists(*path)) return notify("There is no note called " + target);
    missing_note_ = {*path, new_tab};
    dialog_ = Dialog::CreateNote;
    dirty_ = true;
}

void App::create_missing_note() {
    const auto [path, new_tab] = missing_note_;
    std::error_code ec;
    std::filesystem::create_directories(parent_path(path), ec); // failing shows when the file is created
    std::string error;
    size_t hash = 0;
    if (!create_file(path, error) || !write_text_file(path, "# " + std::string(file_stem(file_name(path))) + "\n\n", {}, hash, error)) return notify(error);
    tree_.refresh();
    tree_changed();
    open_path(path, new_tab);
}

void App::go_to_anchor(std::string_view anchor) {
    if (anchor.empty()) return;
    for (const uint32_t block : headings_) if (anchor_slug(editor_.doc.block_text(editor_.doc.blocks[block])) == anchor) return scroll_to(block_y(block), true);
}
