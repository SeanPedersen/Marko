// See paths.h.
#include "paths.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>

namespace fs = std::filesystem;

std::string_view file_name(std::string_view path) {
    const size_t slash = path.rfind('/');
    return slash == path.npos || path.size() == 1 ? path : path.substr(slash + 1);
}

std::string_view parent_path(std::string_view path) {
    const size_t slash = path.rfind('/');
    if (slash == path.npos) return {};
    return path.substr(0, std::max<size_t>(slash, 1));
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
    std::string out;
    const std::string_view directory = path.substr(0, path.size() - file_name(path).size());
    for (size_t at = 0; at < directory.size();) {
        const size_t end = std::min(directory.find('/', at), directory.size());
        const bool last = end + 1 >= directory.size();
        const std::string_view part = directory.substr(at, end - at);
        out += last || part.empty() ? part : part.substr(0, next_cluster(part, 0));
        out += '/';
        at = end + 1;
    }
    return out;
}

bool is_document(std::string_view name) {
    constexpr std::string_view kExtensions[] = {".md", ".markdown", ".mdown", ".mkd", ".txt", ".log", ".yaml", ".yml"};
    return std::ranges::any_of(kExtensions, [&](std::string_view e) { return name.size() > e.size() && equal_ignoring_ascii_case(name.substr(name.size() - e.size()), e); });
}

std::string normal_path(const std::string &path) {
    std::error_code ec;
    const fs::path absolute = fs::absolute(path, ec).lexically_normal();
    const fs::path whole = absolute.has_filename() ? absolute : absolute.parent_path(); // drops a trailing slash
    if (fs::is_directory(whole, ec)) {
        const fs::path real = fs::canonical(whole, ec);
        return ec ? whole.string() : real.string();
    }
    const fs::path directory = fs::weakly_canonical(whole.parent_path(), ec);
    return ec ? whole.string() : (directory / whole.filename()).string();
}

std::string home_directory() {
    const char *home = getenv("HOME");
    return home && *home ? home : "/";
}

std::string xdg_directory(const char *variable, std::string_view fallback_below_home) {
    const char *value = getenv(variable);
    return value && *value == '/' ? value : join_path(home_directory(), fallback_below_home);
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
