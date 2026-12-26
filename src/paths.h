// Pure helpers for the absolute, '/'-separated paths used throughout the UI.
#pragma once
#include <optional>
#include <string>
#include <string_view>

std::string_view file_name(std::string_view path);
std::string_view parent_path(std::string_view path); // "/" for top-level entries
std::string join_path(std::string_view directory, std::string_view name);
std::string_view file_stem(std::string_view name);   // without the last extension; ".bashrc" stays whole
bool is_inside(std::string_view path, std::string_view directory); // or equal to it
std::optional<std::string> moved_path(std::string_view path, std::string_view from, std::string_view to); // empty: `path` was not affected
std::string shortened_path(std::string_view path);   // "/home/me/notes/work/a.md" -> "/h/m/n/work/"; directory part only
bool is_document(std::string_view name);             // can be opened from the sidebar

std::string normal_path(const std::string &path);    // absolute, with symbolic links in the directory part resolved
std::string home_directory();
std::string xdg_directory(const char *variable, std::string_view fallback_below_home);

std::string percent_encoded(std::string_view path);
std::string percent_decoded(std::string_view text);
