// Copied and cut files in the formats that GNOME and KDE file managers exchange over the clipboard.
#pragma once
#include <string>
#include <string_view>
#include <vector>

struct ClipboardItem { std::string mime, data; };
struct CopiedFiles { std::vector<std::string> paths; bool cut = false; };

inline constexpr const char *kGnomeFilesMime = "x-special/gnome-copied-files", *kUriListMime = "text/uri-list", *kKdeCutMime = "application/x-kde-cutselection";

std::vector<ClipboardItem> format_copied_files(const CopiedFiles &files);
CopiedFiles parse_gnome_files(std::string_view data);
CopiedFiles parse_uri_list(std::string_view data, std::string_view kde_cut);
