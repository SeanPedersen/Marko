// See folder_search.h.
#include "folder_search.h"
#include "file_store.h"
#include "paths.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxResults = 500;
constexpr uintmax_t kMaxScannedBytes = 4u << 20; // larger files would stall the window
constexpr std::string_view kGeneratedDirectories[] = {"node_modules", "dist", "build", "target", "venv"}; // thousands of files nobody wrote

} // namespace

void FolderSearch::start(const std::string &root, std::string query) {
    *this = {};
    if (query.empty() || root.empty()) return;
    query_ = std::move(query);
    directories_.push_back(root);
}

void FolderSearch::step(int budget_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(budget_ms);
    while (running() && std::chrono::steady_clock::now() < deadline) {
        if (by_name_.size() + by_content_.size() >= kMaxResults) { directories_.clear(); files_.clear(); return; }
        std::vector<std::string> &pending = directories_.empty() ? files_ : directories_; // all names first
        const std::string next = std::move(pending.back());
        pending.pop_back();
        if (&pending == &directories_) list(next); else scan(next);
    }
}

void FolderSearch::list(const std::string &directory) {
    std::error_code ec;
    for (fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().generic_string(), path = it->path().generic_string();
        std::error_code unreadable;
        if (name.starts_with('.') || name.contains('\n')) continue;
        if (it->is_directory(unreadable)) { if (!it->is_symlink(unreadable) && !std::ranges::contains(kGeneratedDirectories, name)) directories_.push_back(path); continue; } // links may form loops
        if (!is_document(name)) continue;
        if (find_ignoring_ascii_case(name, query_, 0) != name.npos) by_name_.push_back({path, 0});
        else files_.push_back(path);
    }
    if (!directories_.empty()) return;
    std::ranges::sort(by_name_, {}, &FoundFile::path);
    std::ranges::sort(files_, std::ranges::greater{}); // taken from the back
}

void FolderSearch::scan(const std::string &path) {
    std::error_code ec;
    TextFile file;
    std::string error;
    if (fs::file_size(path, ec) > kMaxScannedBytes || ec || !read_text_file(path, file, error)) return;
    uint32_t hits = 0;
    for (size_t at = find_ignoring_ascii_case(file.text, query_, 0); at != file.text.npos; at = find_ignoring_ascii_case(file.text, query_, at + query_.size())) hits++;
    if (hits) by_content_.push_back({path, hits});
}
