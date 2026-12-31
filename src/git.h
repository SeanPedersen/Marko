// Git through the `git` command: how its output is read and which commands Marko runs.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

enum class GitState : uint8_t { None, Renamed, Deleted, Untracked, Added, Modified, Conflicted }; // later ones win in folders

using GitStatus = std::unordered_map<std::string, GitState>; // absolute paths; folders carry their most important state

struct GitBranch { std::string name; bool tracked = false; uint32_t ahead = 0, behind = 0; }; // compared with what was last fetched

std::string find_git_directory(std::string directory); // where the nearest repository above keeps its state; empty outside of one
std::vector<std::string> git_state_directories(const std::string &git_directory); // files change right inside of these when something is staged, committed, fetched or pushed

char git_letter(GitState state);

// Commands for Process. The folder is its working directory.
std::vector<std::string> git_status_command();
std::vector<std::string> git_commit_command(const std::string &path, const std::string &message); // only this file
std::vector<std::string> git_push_command(); // the current branch
std::vector<std::string> git_fetch_command();
std::vector<std::string> git_merge_command(); // what was fetched, only if nothing has to be combined; prints the number of new commits
std::vector<std::string> git_revert_command(const std::string &path);
std::vector<std::string> git_committed_command(const std::string &name); // prints a file of the working directory as it was committed last; fails if it was not

GitStatus parse_git_status(std::string_view output); // of git_status_command
std::vector<std::string> parse_git_folders(std::string_view output, const std::string &directory); // of git_status_command: those with committed files below `directory`, where it ran, as absolute paths
GitBranch parse_git_branch(std::string_view output); // of git_status_command
std::string git_push_error(std::string_view output); // the line of git_push_command that says what went wrong
