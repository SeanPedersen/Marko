// One "key<TAB>value" pair per line; lists repeat their key.
#include "session.h"
#include "file_store.h"
#include "paths.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <utility>

namespace {

template <typename Number>
Number parse_number(std::string_view text, Number fallback) {
    Number value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() ? value : fallback;
}

float parse_float(std::string_view text, float fallback, float low, float high) { // integers in thousandths, independent of the locale
    return std::clamp((float)parse_number<int64_t>(text, std::llround(fallback * 1000.0)) / 1000, low, high);
}

template <typename Enum>
Enum parse_enum(std::string_view text) {
    const auto value = parse_number<uint32_t>(text, 0);
    return value < (uint32_t)Enum::Count ? (Enum)value : Enum{};
}

std::string thousandths(float value) { return std::to_string(std::llround(value * 1000.0)); }

} // namespace

std::string format_session(const Session &s) {
    std::string out;
    const auto line = [&](std::string_view key, const std::string &value) { if (!value.contains('\n')) ((((out += key) += '\t') += value) += '\n'); };
    line("theme", std::to_string(s.settings.theme));
    line("other-theme", std::to_string(s.settings.other_theme));
    line("zoom", thousandths(s.settings.zoom));
    line("sidebar-open", std::to_string(s.settings.sidebar_open));
    line("sidebar-right", std::to_string(s.settings.sidebar_right));
    line("sidebar-width", thousandths(s.settings.sidebar_width));
    line("outline-open", std::to_string(s.settings.outline_open));
    line("outline-right", std::to_string(s.settings.outline_right));
    line("toolbar-open", std::to_string(s.settings.toolbar_open));
    line("column-width", std::to_string((int)s.settings.column_width));
    line("typeface", std::to_string((int)s.settings.typeface));
    line("text-size", std::to_string(s.settings.text_size));
    line("window-width", std::to_string(s.window.width));
    line("window-height", std::to_string(s.window.height));
    line("window-maximized", std::to_string(s.window.maximized));
    line("folder", s.folder);
    line("active-tab", std::to_string(s.active_tab));
    for (const SavedTab &tab : s.tabs) line("tab", std::to_string(tab.caret) + '\t' + thousandths(tab.scroll) + '\t' + tab.path);
    for (const auto &path : s.recent_files) line("recent-file", path);
    for (const auto &path : s.recent_folders) line("recent-folder", path);
    for (const auto &path : s.expanded) line("expanded", path);
    for (const auto &path : s.pinned) line("pinned", path);
    for (const auto &path : s.sorted_by_time) line("sorted-by-time", path);
    return out;
}

Session parse_session(std::string_view text) {
    Session s;
    while (!text.empty()) {
        const std::string_view line = text.substr(0, text.find('\n'));
        text.remove_prefix(std::min(line.size() + 1, text.size()));
        const size_t tab = line.find('\t');
        if (tab == line.npos) continue;
        const std::string_view key = line.substr(0, tab), value = line.substr(tab + 1);
        Settings &settings = s.settings;
        if (key == "theme") settings.theme = parse_number<uint32_t>(value, 0);
        else if (key == "other-theme") settings.other_theme = parse_number<uint32_t>(value, 0);
        else if (key == "zoom") settings.zoom = parse_float(value, 1, kMinZoom, kMaxZoom);
        else if (key == "sidebar-open") settings.sidebar_open = value == "1";
        else if (key == "sidebar-right") settings.sidebar_right = value == "1";
        else if (key == "sidebar-width") settings.sidebar_width = parse_float(value, settings.sidebar_width, kMinSidebarWidth, kMaxSidebarWidth);
        else if (key == "outline-open") settings.outline_open = value == "1";
        else if (key == "outline-right") settings.outline_right = value == "1";
        else if (key == "toolbar-open") settings.toolbar_open = value == "1";
        else if (key == "column-width") settings.column_width = parse_enum<ColumnWidth>(value);
        else if (key == "typeface") settings.typeface = parse_enum<Typeface>(value);
        else if (key == "text-size") { const auto size = parse_number<uint32_t>(value, 0); settings.text_size = size ? std::clamp(size, kMinTextSize, kMaxTextSize) : 0; }
        else if (key == "window-width") s.window.width = std::clamp(parse_number(value, s.window.width), kMinLogicalWidth, kMaxLogicalSide);
        else if (key == "window-height") s.window.height = std::clamp(parse_number(value, s.window.height), kMinLogicalHeight, kMaxLogicalSide);
        else if (key == "window-maximized") s.window.maximized = value == "1";
        else if (key == "folder") s.folder = value;
        else if (key == "active-tab") s.active_tab = parse_number<uint32_t>(value, 0);
        else if (key == "tab") {
            const size_t second = value.find('\t'), third = second == value.npos ? second : value.find('\t', second + 1);
            if (third == value.npos) continue;
            s.tabs.push_back({std::string(value.substr(third + 1)), parse_number<uint64_t>(value.substr(0, second), 0), parse_float(value.substr(second + 1, third - second - 1), 0, 0, 1e9f)});
        }
        else if (key == "recent-file") s.recent_files.emplace_back(value);
        else if (key == "recent-folder") s.recent_folders.emplace_back(value);
        else if (key == "expanded") s.expanded.emplace(value);
        else if (key == "pinned") s.pinned.emplace(value);
        else if (key == "sorted-by-time") s.sorted_by_time.emplace(value);
    }
    return s;
}

void touch_recent(std::vector<std::string> &recent, const std::string &path, size_t limit) {
    std::erase(recent, path);
    recent.insert(recent.begin(), path);
    if (recent.size() > limit) recent.resize(limit);
}

void SessionStore::load(std::string path) {
    path_ = std::move(path);
    TextFile file;
    std::string error;
    if (read_text_file(path_, file, error)) data_ = parse_session(file.text);
}

void SessionStore::change(const Change &change) {
    change(data_);
    if (!path_.empty()) pending_.push_back(change);
}

void SessionStore::flush() {
    if (pending_.empty()) return;
    TextFile file;
    std::string error;
    Session newest;
    if (read_text_file(path_, file, error)) newest = parse_session(file.text);
    for (const Change &change : pending_) change(newest);
    pending_.clear();
    std::error_code ec;
    std::filesystem::create_directories(parent_path(path_), ec);
    size_t hash = 0;
    write_text_file(path_, format_session(newest), {}, hash, error); // losing this is harmless, so failures are not reported
}
