// See file_ops.h.
#include "file_ops.h"
#include "paths.h"
#include "platform/files.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace {

bool succeeded(const std::error_code &failure, std::string_view what, const std::string &wanted, std::string &error) {
    if (failure) error = failure == std::errc::file_exists ? "\"" + std::string(file_name(wanted)) + "\" already exists" : std::string(what) + ": " + failure.message();
    return !failure;
}

} // namespace

bool create_file(const std::string &path, std::string &error) { return succeeded(create_empty_file(path), "Cannot create the file", path, error); }
bool rename_file(const std::string &from, const std::string &to, std::string &error) { return succeeded(rename_without_replacing(from, to), "Cannot rename", to, error); }
bool trash_file(const std::string &path, std::string &error) { return succeeded(move_to_trash(path), "Cannot move to trash", path, error); }

std::string numbered_name(std::string_view stem, std::string_view extension, int number) {
    return std::string(stem) + (number > 1 ? " " + std::to_string(number) : "") + std::string(extension);
}

std::string free_name(const std::string &directory, std::string_view stem, std::string_view extension) {
    for (int number = 1; number < kMaxNameAttempts; number++) if (std::string name = numbered_name(stem, extension, number); !present(join_path(directory, name))) return name;
    return numbered_name(stem, extension, kMaxNameAttempts);
}

std::vector<Transfer> plan_paste(const std::vector<std::string> &sources, const std::string &directory, bool move) {
    std::vector<Transfer> plan;
    const auto taken = [&](const std::string &target) { return present(target) || std::ranges::any_of(plan, [&](const Transfer &t) { return t.target == target; }); };
    for (const std::string &source : sources) {
        if (!present(source) || is_inside(directory, source) || (move && parent_path(source) == directory)) continue; // gone, into itself, already there
        const std::string name(file_name(source));
        std::error_code ec;
        const std::string stem(fs::is_directory(source, ec) ? std::string_view(name) : file_stem(name)), extension = name.substr(stem.size());
        std::string target = join_path(directory, name);
        for (int number = 1; taken(target); number++) target = join_path(directory, numbered_name(stem + " copy", extension, number));
        plan.push_back({source, target, move});
    }
    return plan;
}
