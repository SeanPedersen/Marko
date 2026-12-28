// Changes to files other than their content. Nothing here ever overwrites an existing file.
#pragma once
#include <string>
#include <string_view>
#include <vector>

bool create_file(const std::string &path, std::string &error); // fails if it exists
bool rename_file(const std::string &from, const std::string &to, std::string &error);
bool trash_file(const std::string &path, std::string &error);  // the desktop's own trash, so files can be restored from there

struct Transfer { std::string source, target; bool move = false; };
// Picks free names in `directory` ("a copy.md", "a copy 2.md"); sources that cannot be put there are left out.
std::vector<Transfer> plan_paste(const std::vector<std::string> &sources, const std::string &directory, bool move);
std::vector<std::string> transfer_command(const std::vector<Transfer> &transfers); // for Process: copying may take a while
std::string free_name(const std::string &directory, std::string_view stem, std::string_view extension); // "Untitled.md", "Untitled 2.md"

inline constexpr int kMaxNameAttempts = 10000;
std::string numbered_name(std::string_view stem, std::string_view extension, int number); // "a.md" for 1, "a 2.md" for 2
