// See file_clipboard.h.
#include "file_clipboard.h"
#include "../../paths.h"

#include <algorithm>

namespace {

constexpr std::string_view kScheme = "file://";

std::vector<std::string> local_paths(std::string_view lines) {
    std::vector<std::string> paths;
    while (!lines.empty()) {
        std::string_view line = lines.substr(0, lines.find('\n'));
        lines.remove_prefix(std::min(line.size() + 1, lines.size()));
        while (line.ends_with('\r') || line.ends_with('\0')) line.remove_suffix(1);
        if (!line.starts_with(kScheme)) continue;
        line.remove_prefix(kScheme.size());
        const size_t slash = line.find('/'); // a host name may come first
        if (slash != line.npos) paths.push_back(percent_decoded(line.substr(slash)));
    }
    return paths;
}

} // namespace

std::vector<ClipboardItem> format_copied_files(const CopiedFiles &files) {
    std::string uris, gnome = files.cut ? "cut" : "copy", plain;
    for (const std::string &path : files.paths) {
        const std::string uri = std::string(kScheme) + percent_encoded(path);
        uris += uri + "\r\n";
        gnome += "\n" + uri;
        plain += (plain.empty() ? "" : "\n") + path;
    }
    return {{kGnomeFilesMime, gnome}, {kUriListMime, uris}, {kKdeCutMime, files.cut ? "1" : "0"}, {"text/plain;charset=utf-8", plain}, {"text/plain", plain}};
}

CopiedFiles parse_gnome_files(std::string_view data) { return {local_paths(data), data.starts_with("cut")}; }
CopiedFiles parse_uri_list(std::string_view data, std::string_view kde_cut) { return {local_paths(data), kde_cut.starts_with('1')}; }
