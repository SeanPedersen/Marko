// Pure helpers for the absolute, '/'-separated paths used throughout the program, on Windows too ("C:/notes/a.md").
#pragma once
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

std::string_view file_name(std::string_view path);
std::string_view parent_path(std::string_view path); // "/" or "C:/" for top-level entries, and for itself
std::string join_path(std::string_view directory, std::string_view name);
std::string_view file_stem(std::string_view name);   // without the last extension; ".bashrc" stays whole
bool is_inside(std::string_view path, std::string_view directory); // or equal to it
bool is_absolute(std::string_view path);
bool is_root(std::string_view path);
bool is_network_path(std::string_view path);         // "//server/share"; merely looking at one makes Windows log in there
bool is_valid_file_name(std::string_view name);
std::optional<std::string> moved_path(std::string_view path, std::string_view from, std::string_view to); // empty: `path` was not affected
std::string shortened_path(std::string_view path);   // "/home/me/notes/work/a.md" -> "/h/m/n/work/"; directory part only
bool is_markdown(std::string_view name);
bool is_note(std::string_view name);                 // Markdown, text or YAML: what a link without an extension can mean
bool is_document(std::string_view name);             // a note or source code: can be opened from the sidebar
bool is_generated_directory(std::string_view name);  // such as "node_modules": thousands of files nobody wrote

std::string normal_path(const std::string &path);    // absolute, with symbolic links in the directory part resolved

// The file that "/images/a.png" means in a document: looked up in `directory`, then in each folder above it, up to the root of the disk.
std::optional<std::string> find_from_above(std::string directory, std::string_view path, std::initializer_list<std::string_view> endings);

std::string percent_encoded(std::string_view path);
std::string percent_decoded(std::string_view text);
