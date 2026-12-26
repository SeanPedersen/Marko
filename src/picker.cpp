// See picker.h.
#include "picker.h"
#include "paths.h"
#include "platform/system.h"
#include "text.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;

void Picker::open(bool for_folders, std::string directory) {
    for_folders_ = for_folders;
    enter(directory);
}

void Picker::enter(const std::string &directory) {
    directory_ = base_ = directory;
    list("");
}

void Picker::filter(std::string_view typed) {
    if (!is_absolute(typed) && !typed.starts_with('~')) {
        directory_ = base_;
        return list(typed);
    }
    std::string path = typed.starts_with('~') ? home_directory() + std::string(typed.substr(1)) : std::string(typed);
    if (is_absolute(typed)) path = fs::path(path).generic_string(); // backslashes are fine on Windows
    const size_t slash = path.rfind('/');
    std::error_code ec;
    const std::string directory(parent_path(path.ends_with('/') ? path + "x" : path));
    if (fs::is_directory(directory, ec)) directory_ = directory;
    list(std::string_view(path).substr(slash + 1));
}

void Picker::list(std::string_view wanted) {
    entries_.clear();
    selected_ = for_folders_ && wanted.empty() ? SIZE_MAX : 0; // Enter then takes the folder itself
    std::error_code ec;
    for (fs::directory_iterator it(directory_, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code unreadable;
        Entry entry{it->path().filename().generic_string(), it->is_directory(unreadable)};
        if ((entry.name.starts_with('.') && !wanted.starts_with('.')) || entry.name.contains('\n')) continue;
        if (!entry.directory && (for_folders_ || !is_document(entry.name))) continue;
        if (wanted.empty() || find_ignoring_ascii_case(entry.name, wanted, 0) != entry.name.npos) entries_.push_back(std::move(entry));
    }
    const auto starts = [&](const Entry &e) { return equal_ignoring_ascii_case(std::string_view(e.name).substr(0, wanted.size()), wanted); };
    std::ranges::sort(entries_, [&](const Entry &a, const Entry &b) {
        if (starts(a) != starts(b)) return starts(a);
        if (a.directory != b.directory) return a.directory;
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
        return std::ranges::lexicographical_compare(a.name, b.name, {}, lower, lower);
    });
}

void Picker::move_selection(int by) {
    if (entries_.empty()) return;
    selected_ = selected_ == SIZE_MAX ? 0 : (size_t)std::clamp((ptrdiff_t)selected_ + by, (ptrdiff_t)0, (ptrdiff_t)entries_.size() - 1);
}

std::string Picker::path_of(size_t entry) const { return entry < entries_.size() ? join_path(directory_, entries_[entry].name) : std::string(); }
