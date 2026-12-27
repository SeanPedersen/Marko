// See paths.h.
#include "paths.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <initializer_list>

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindowsPaths = true;
#else
constexpr bool kWindowsPaths = false;
#endif

bool is_separator(char c) { return c == '/' || (kWindowsPaths && c == '\\'); }

// Length of "/", "C:/" or "//server/share"; 0 for relative paths.
size_t root_length(std::string_view path) {
    if (kWindowsPaths && is_network_path(path)) {
        const size_t server_end = path.find('/', 2);
        return server_end == path.npos ? path.size() : std::min(path.find('/', server_end + 1), path.size());
    }
    if (kWindowsPaths && path.size() >= 3 && path[1] == ':' && is_separator(path[2])) return 3;
    return path.starts_with('/') ? 1 : 0;
}

bool has_extension(std::string_view name, std::initializer_list<std::string_view> extensions) {
    return std::ranges::any_of(extensions, [&](std::string_view e) { return name.size() > e.size() && equal_ignoring_ascii_case(name.substr(name.size() - e.size()), e); });
}

} // namespace

std::string_view file_name(std::string_view path) {
    const size_t slash = path.rfind('/');
    return slash == path.npos || path.size() == root_length(path) ? path : path.substr(slash + 1);
}

std::string_view parent_path(std::string_view path) {
    const size_t slash = path.rfind('/');
    if (slash == path.npos) return {};
    return path.substr(0, std::max(slash, root_length(path)));
}

bool is_absolute(std::string_view path) { return root_length(path) > 0; }
bool is_root(std::string_view path) { return is_absolute(path) && root_length(path) == path.size(); }
bool is_network_path(std::string_view path) { return kWindowsPaths && path.size() > 2 && is_separator(path[0]) && is_separator(path[1]); }

bool is_valid_file_name(std::string_view name) {
    if (name.empty() || name == "." || name == "..") return false;
    return name.find_first_of(kWindowsPaths ? "/\\:*?\"<>|" : "/") == name.npos; // a colon would write to a hidden stream of the file
}

std::string join_path(std::string_view directory, std::string_view name) {
    std::string out(directory);
    if (!out.ends_with('/')) out += '/';
    return out += name;
}

std::string_view file_stem(std::string_view name) {
    const size_t dot = name.rfind('.');
    return dot == name.npos || dot == 0 ? name : name.substr(0, dot);
}

bool is_inside(std::string_view path, std::string_view directory) {
    if (directory.empty() || !path.starts_with(directory)) return false;
    return path.size() == directory.size() || directory.ends_with('/') || path[directory.size()] == '/';
}

std::optional<std::string> moved_path(std::string_view path, std::string_view from, std::string_view to) {
    if (!is_inside(path, from)) return {};
    return std::string(to) + std::string(path.substr(from.size()));
}

std::string shortened_path(std::string_view path) {
    const std::string_view directory = path.substr(0, path.size() - file_name(path).size());
    const size_t root = kWindowsPaths ? root_length(directory) : 0;
    std::string out(directory.substr(0, root));
    for (size_t at = root; at < directory.size();) {
        const size_t end = std::min(directory.find('/', at), directory.size());
        const bool last = end + 1 >= directory.size();
        const std::string_view part = directory.substr(at, end - at);
        out += last || part.empty() ? part : part.substr(0, next_cluster(part, 0));
        out += '/';
        at = end + 1;
    }
    return out;
}

bool is_markdown(std::string_view name) { return has_extension(name, {".md", ".markdown", ".mdown", ".mkd"}); }
bool is_note(std::string_view name) { return is_markdown(name) || has_extension(name, {".txt", ".log", ".yaml", ".yml"}); }

bool is_document(std::string_view name) {
    return is_note(name) || has_extension(name, {
        ".json", ".toml", ".ini", ".cfg", ".conf", ".csv", ".xml", ".html", ".htm", ".css", ".mmd",
        ".js", ".jsx", ".ts", ".tsx", ".py", ".rs", ".go", ".c", ".h", ".cpp", ".hpp", ".java", ".rb", ".lua", ".sql", ".sh"});
}

bool is_generated_directory(std::string_view name) {
    constexpr std::string_view kNames[] = {"node_modules", "dist", "build", "target", "venv"};
    return std::ranges::contains(kNames, name);
}

std::optional<std::string> find_from_above(std::string directory, std::string_view path, std::initializer_list<std::string_view> endings) {
    while (path.starts_with('/')) path.remove_prefix(1);
    if (path.empty()) return {};
    for (;; directory = std::string(parent_path(directory))) {
        for (const std::string_view ending : endings) {
            std::string candidate = join_path(directory, path) + std::string(ending);
            std::error_code unreadable;
            if (fs::is_regular_file(candidate, unreadable)) return candidate;
        }
        if (directory.empty() || is_root(directory)) return {};
    }
}

std::string normal_path(const std::string &path) {
    std::error_code ec;
    const fs::path absolute = fs::absolute(path, ec).lexically_normal();
    const fs::path whole = absolute.has_filename() ? absolute : absolute.parent_path(); // drops a trailing slash
    if (fs::is_directory(whole, ec)) {
        const fs::path real = fs::canonical(whole, ec);
        return ec ? whole.generic_string() : real.generic_string();
    }
    const fs::path directory = fs::weakly_canonical(whole.parent_path(), ec);
    return ec ? whole.generic_string() : (directory / whole.filename()).generic_string();
}

std::string percent_encoded(std::string_view path) {
    constexpr std::string_view kPlain = "/-_.~", kHex = "0123456789ABCDEF";
    std::string out;
    for (const char c : path) {
        const bool plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || kPlain.contains(c);
        if (plain) { out += c; continue; }
        out += '%';
        out += kHex[(unsigned char)c >> 4];
        out += kHex[(unsigned char)c & 15];
    }
    return out;
}

std::string percent_decoded(std::string_view text) {
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        const bool room = i + 2 < text.size();
        const int high = room ? digit(text[i + 1]) : -1, low = room ? digit(text[i + 2]) : -1;
        if (text[i] != '%' || high < 0 || low < 0) { out += text[i]; continue; }
        out += (char)(high << 4 | low);
        i += 2;
    }
    return out;
}
