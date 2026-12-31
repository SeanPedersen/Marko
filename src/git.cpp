// See git.h.
#include "git.h"
#include "file_store.h"
#include "paths.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>

namespace {

constexpr const char *kEnvironment = "export GIT_TERMINAL_PROMPT=0 GIT_OPTIONAL_LOCKS=0 MSYS_NO_PATHCONV=1; "; // never wait for input nobody can give, nor take a message for a path

// Windows has no shell of this kind, but git brings its own and runs aliases in it, from the top of the repository.
std::vector<std::string> git_script(const std::string &script, const std::vector<std::string> &arguments) {
#ifdef _WIN32
    std::vector<std::string> command{"git", "-c", "alias.marko=!f() { cd \"./$GIT_PREFIX\" && " + std::string(kEnvironment) + script + "; }; f", "marko"};
#else
    std::vector<std::string> command{"sh", "-c", kEnvironment + script, "sh"};
#endif
    command.insert(command.end(), arguments.begin(), arguments.end());
    return command;
}

GitState state_of(char index, char worktree) {
    if (index == '?') return GitState::Untracked;
    if (index == 'U' || worktree == 'U' || (index == 'A' && worktree == 'A') || (index == 'D' && worktree == 'D')) return GitState::Conflicted;
    if (index == 'D' || worktree == 'D') return GitState::Deleted;
    if (index == 'A') return GitState::Added;
    if (index == 'R' || index == 'C') return worktree == 'M' ? GitState::Modified : GitState::Renamed;
    return GitState::Modified;
}

// The output is held back until the end: git would be killed by writing to Marko after it was closed.
std::string quietly(const std::string &script) { return "output=$( { " + script + "; } 2>&1 ); result=$?; printf '%s\\n' \"$output\"; exit $result"; }

std::string_view first_entry(std::string_view output) { // of the status, behind the repository's path
    const size_t line_end = output.find('\n');
    if (line_end == output.npos) return {};
    output.remove_prefix(line_end + 1);
    return output.substr(0, output.find('\0'));
}

uint32_t number_after(std::string_view text, std::string_view word) {
    uint32_t number = 0;
    const size_t at = text.find(word);
    if (at != text.npos) std::from_chars(text.data() + at + word.size(), text.data() + text.size(), number);
    return number;
}

constexpr std::string_view kBranchMark = "## ";

std::string first_line_of_file(const std::string &path) {
    std::string line;
    std::getline(std::ifstream(std::filesystem::path(path)), line);
    if (line.ends_with('\r')) line.pop_back();
    return line;
}

std::string resolved(const std::string &directory, const std::string &path) { return normal_path((std::filesystem::path(directory) / path).generic_string()); }

} // namespace

// In submodules and additional worktrees ".git" is a file that names the directory.
std::string find_git_directory(std::string directory) {
    constexpr std::string_view kPointer = "gitdir: ";
    std::error_code ec;
    while (!directory.empty()) {
        const std::string git = join_path(directory, ".git");
        if (std::filesystem::is_directory(git, ec)) return git;
        if (file_exists(git)) {
            const std::string line = first_line_of_file(git);
            return line.starts_with(kPointer) ? resolved(directory, line.substr(kPointer.size())) : git;
        }
        if (is_root(directory)) return {};
        directory = std::string(parent_path(directory));
    }
    return {};
}

std::vector<std::string> git_state_directories(const std::string &git_directory) {
    if (git_directory.empty()) return {};
    const std::string shared = first_line_of_file(join_path(git_directory, "commondir")); // worktrees have the branches in common
    const std::string remotes = join_path(shared.empty() ? git_directory : resolved(git_directory, shared), "refs/remotes");
    std::vector<std::string> directories{git_directory, join_path(git_directory, "logs")}; // HEAD and the index; every move of HEAD
    std::error_code ec;
    for (std::filesystem::directory_iterator entry(remotes, ec), end; !ec && entry != end; entry.increment(ec))
        if (entry->is_directory(ec)) directories.push_back(entry->path().generic_string());
    return directories;
}

char git_letter(GitState state) { return " RDUAMC"[(size_t)state]; }

// The status, an empty entry, and the folders; these are missing before the first commit.
std::vector<std::string> git_status_command() {
    return git_script("git rev-parse --show-toplevel 2>/dev/null && git status --porcelain=v1 --branch -z --untracked-files=all -- . 2>/dev/null && "
                      "{ printf '\\0'; git ls-tree -r -d -z --name-only HEAD 2>/dev/null || true; }", {});
}

std::vector<std::string> git_commit_command(const std::string &path, const std::string &message) {
    return git_script("git --literal-pathspecs add -- \"$1\" && exec git --literal-pathspecs commit --quiet -m \"$2\" -- \"$1\"", {path, message});
}

std::vector<std::string> git_push_command() { return git_script(quietly("git push --quiet"), {}); }
std::vector<std::string> git_fetch_command() { return git_script(quietly("git fetch --quiet"), {}); }

std::vector<std::string> git_merge_command() {
    return git_script(quietly("if [ \"$(git rev-list --count \"@{upstream}..HEAD\")\" != 0 ] && [ \"$(git rev-list --count \"HEAD..@{upstream}\")\" != 0 ]; then "
                              "echo 'there are new commits on both sides, which only git can merge'; exit 1; fi; "
                              "git rev-list --count \"HEAD..@{upstream}\" && git merge --quiet --ff-only \"@{upstream}\""), {});
}

std::vector<std::string> git_revert_command(const std::string &path) {
    return git_script("exec git --literal-pathspecs checkout --quiet HEAD -- \"$1\"", {path});
}

// With filters, as the committed bytes may differ from those of an unchanged file.
std::vector<std::string> git_committed_command(const std::string &name) {
    return git_script("exec git cat-file --filters \"HEAD:./$1\" 2>/dev/null", {name});
}

std::string git_push_error(std::string_view output) {
    if (output.starts_with("To ")) output.remove_prefix(std::min(output.find('\n'), output.size() - 1) + 1); // the address comes first when the remote rejects
    output = output.substr(0, output.find('\n'));
    output.remove_prefix(std::min(output.find_first_not_of(" !"), output.size()));
    return std::string(output);
}

// "## main...origin/main [ahead 1, behind 2]"; branches without a counterpart have only a name.
GitBranch parse_git_branch(std::string_view output) {
    std::string_view entry = first_entry(output);
    if (!entry.starts_with(kBranchMark)) return {};
    entry.remove_prefix(kBranchMark.size());
    const size_t dots = entry.find("...");
    if (dots == entry.npos) return {.name = std::string(entry)};
    const size_t bracket = entry.find(" [", dots);
    const std::string_view counts = bracket == entry.npos ? std::string_view{} : entry.substr(bracket);
    return {.name = std::string(entry.substr(0, dots)), .tracked = !counts.contains("[gone]"), .ahead = number_after(counts, "ahead "), .behind = number_after(counts, "behind ")};
}

GitStatus parse_git_status(std::string_view output) {
    GitStatus status;
    const size_t line_end = output.find('\n');
    if (line_end == output.npos) return status;
    const std::string top(output.substr(0, line_end));
    output.remove_prefix(line_end + 1);
    while (!output.empty()) {
        const std::string_view entry = output.substr(0, output.find('\0'));
        output.remove_prefix(std::min(entry.size() + 1, output.size()));
        if (entry.empty()) break; // the folders follow
        if (entry.size() < 4 || entry.starts_with(kBranchMark)) continue;
        if (entry[0] == 'R' || entry[0] == 'C') output.remove_prefix(std::min(output.find('\0'), output.size() - 1) + 1); // the old name follows
        const GitState state = state_of(entry[0], entry[1]);
        for (std::string path = join_path(top, entry.substr(3)); path.size() > top.size(); path = parent_path(path)) {
            GitState &known = status[path];
            known = std::max(known, state);
        }
    }
    return status;
}

std::vector<std::string> parse_git_folders(std::string_view output, const std::string &directory) {
    constexpr std::string_view kSeparator("\0\0", 2);
    std::vector<std::string> folders;
    const size_t separator = output.find(kSeparator);
    if (separator == output.npos) return folders;
    for (size_t at = separator + kSeparator.size(), end; (end = output.find('\0', at)) != output.npos; at = end + 1) {
        const std::string_view folder = output.substr(at, end - at);
        if (folder != "./") folders.push_back(join_path(directory, folder)); // `directory` itself, which git lists when it is not the top
    }
    return folders;
}
