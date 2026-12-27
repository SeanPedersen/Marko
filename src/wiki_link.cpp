// See wiki_link.h.
#include "wiki_link.h"
#include "paths.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxDirectories = 5000; // a click must not stall the window for long

bool names(std::string_view path, std::string_view target) { // whole path components from the end, with the extension, which only notes may lack
    const auto ends_with_target = [&](std::string_view candidate) {
        if (candidate.size() <= target.size() || candidate[candidate.size() - target.size() - 1] != '/') return false;
        return equal_ignoring_ascii_case(candidate.substr(candidate.size() - target.size()), target);
    };
    return ends_with_target(path) || (is_note(path) && ends_with_target(path.substr(0, path.size() - file_name(path).size() + file_stem(file_name(path)).size())));
}

} // namespace

std::optional<std::string> find_linked_note(const std::string &root, std::string_view target, const std::string &linking_file) {
    if (target.empty()) return {};
    std::vector<std::string> directories{std::string(parent_path(linking_file)), root};
    for (size_t i = 0; i < directories.size() && i < kMaxDirectories; i++) {
        std::vector<std::string> found, below;
        std::error_code ec;
        for (fs::directory_iterator it(directories[i], fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string path = it->path().generic_string();
            std::error_code unreadable;
            if (file_name(path).starts_with('.')) continue;
            if (it->is_directory(unreadable)) { if (!it->is_symlink(unreadable)) below.push_back(path); } // links may form loops
            else if (is_document(path) && names(path, target)) found.push_back(path);
        }
        if (!found.empty()) return *std::ranges::min_element(found);
        if (i == 0) continue; // the folders below it are reached from the root
        std::ranges::sort(below);
        directories.insert(directories.end(), below.begin(), below.end());
    }
    return {};
}

std::optional<std::string> new_note_path(const std::string &root, std::string_view target, const std::string &linking_file) {
    if (!is_markdown(target) && is_document(target)) return {}; // a missing "data.json" is no note
    const std::string directory = target.contains('/') && !root.empty() ? root : std::string(parent_path(linking_file));
    for (std::string_view rest = target;;) {
        const std::string_view part = rest.substr(0, rest.find('/'));
        if (!is_valid_file_name(part) || part.starts_with('.')) return {}; // neither outside of the folder nor hidden in it
        if (part.size() == rest.size()) break;
        rest.remove_prefix(part.size() + 1);
    }
    return join_path(directory, target) + (is_markdown(target) ? "" : ".md");
}
