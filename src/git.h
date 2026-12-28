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

char git_letter(GitState state);

// Commands for Process. The folder is its working directory.
std::vector<std::string> git_status_command();
std::vector<std::string> git_commit_command(const std::string &path, const std::string &message); // only this file
std::vector<std::string> git_push_command(); // the current branch
std::vector<std::string> git_fetch_command();
std::vector<std::string> git_merge_command(); // what was fetched, only if nothing has to be combined; prints the number of new commits
std::vector<std::string> git_revert_command(const std::string &path);

GitStatus parse_git_status(std::string_view output); // of git_status_command
GitBranch parse_git_branch(std::string_view output); // of git_status_command
std::string git_push_error(std::string_view output); // the line of git_push_command that says what went wrong
