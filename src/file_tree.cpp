// See file_tree.h.
#include "file_tree.h"
#include "paths.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kMaxDepth = 64; // symbolic links may form loops

struct Entry { TreeRow row; fs::file_time_type modified; };

// Case-insensitive, with a fixed order for names that differ only in case.
bool name_before(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
    const auto order = std::lexicographical_compare_three_way(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return (unsigned char)lower(x) <=> (unsigned char)lower(y); });
    return order != 0 ? order < 0 : a < b;
}

} // namespace

std::string_view TreeRow::name() const { return file_name(path); }

void FileTree::open(std::string root, PathSet expanded, PathSet pinned, bool sort_by_time) {
    root_ = std::move(root);
    expanded_ = std::move(expanded);
    pinned_ = std::move(pinned);
    sort_by_time_ = sort_by_time;
    refresh();
}

void FileTree::refresh() {
    rows_.clear();
    if (!root_.empty()) append_directory(root_, 0);
    rows_.shrink_to_fit();
}

void FileTree::append_directory(const std::string &directory, uint32_t depth) {
    std::vector<Entry> entries;
    std::error_code ec;
    for (fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().generic_string();
        if (name.starts_with('.') || name.contains('\n')) continue;
        std::error_code unreadable;
        Entry entry{.row = {.path = it->path().generic_string(), .depth = depth, .directory = it->is_directory(unreadable)}, .modified = {}};
        if (sort_by_time_) entry.modified = it->last_write_time(unreadable);
        entry.row.document = !entry.row.directory && is_document(name);
        entry.row.pinned = pinned_.contains(entry.row.path);
        entry.row.expanded = entry.row.directory && depth < kMaxDepth && expanded_.contains(entry.row.path);
        entries.push_back(std::move(entry));
    }
    std::ranges::sort(entries, [&](const Entry &a, const Entry &b) {
        if (a.row.directory != b.row.directory) return a.row.directory;
        if (a.row.pinned != b.row.pinned) return a.row.pinned;
        if (sort_by_time_ && a.modified != b.modified) return a.modified > b.modified;
        return name_before(a.row.name(), b.row.name());
    });
    for (Entry &entry : entries) {
        const bool open = entry.row.expanded;
        rows_.push_back(std::move(entry.row));
        if (open) append_directory(std::string(rows_.back().path), depth + 1);
    }
}

void FileTree::toggle(const std::string &directory) {
    if (!expanded_.erase(directory)) expanded_.insert(directory);
    refresh();
}

void FileTree::expand(const std::string &directory) {
    if (directory != root_ && expanded_.insert(directory).second) refresh();
}

void FileTree::toggle_pin(const std::string &path) {
    if (!pinned_.erase(path)) pinned_.insert(path);
    refresh();
}

void FileTree::toggle_sort() {
    sort_by_time_ = !sort_by_time_;
    refresh();
}

void FileTree::moved(std::string_view from, std::string_view to) {
    for (PathSet *paths : {&expanded_, &pinned_}) {
        PathSet next;
        for (const std::string &path : *paths) next.insert(moved_path(path, from, to).value_or(path));
        *paths = std::move(next);
    }
}

std::vector<std::string> FileTree::visible_directories() const {
    std::vector<std::string> out;
    if (!root_.empty()) out.push_back(root_);
    for (const TreeRow &row : rows_) if (row.expanded) out.push_back(row.path);
    return out;
}
