// See line_prefix.h.
#include "line_prefix.h"

#include <algorithm>

namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

size_t skip_spaces(std::string_view s, size_t at) {
    while (at < s.size() && (s[at] == ' ' || s[at] == '\t')) at++;
    return at;
}

} // namespace

LinePrefix parse_line_prefix(std::string_view line) {
    constexpr size_t kMaxListDigits = 9;
    constexpr int kMaxHeading = 6;
    const auto ends_word = [&](size_t at) { return at >= line.size() || line[at] == ' ' || line[at] == '\t'; };
    LinePrefix p;
    size_t at = skip_spaces(line, 0);
    while (at < line.size() && line[at] == '>') at = skip_spaces(line, at + 1);
    p.container = p.list_end = p.task_end = p.content = at;

    size_t digits = at;
    while (digits < line.size() && digits - at < kMaxListDigits && is_digit(line[digits])) digits++;
    const bool ordered = digits > at && digits < line.size() && (line[digits] == '.' || line[digits] == ')') && ends_word(digits + 1);
    const bool bulleted = at < line.size() && std::string_view("-*+").contains(line[at]) && ends_word(at + 1);
    if (ordered || bulleted) {
        p.bullet = ordered ? line[digits] : line[at];
        for (size_t i = at; ordered && i < digits; i++) p.number = p.number * 10 + (line[i] - '0');
        at = skip_spaces(line, (ordered ? digits : at) + 1);
        p.list_end = p.task_end = p.content = at;
        const bool task = line.substr(at).size() >= 3 && line[at] == '[' && std::string_view(" xX").contains(line[at + 1]) && line[at + 2] == ']' && ends_word(at + 3);
        if (task) p.task_end = p.content = at = skip_spaces(line, at + 3);
    }
    size_t hashes = at;
    while (hashes < line.size() && line[hashes] == '#') hashes++;
    if (hashes > at && hashes - at <= (size_t)kMaxHeading && ends_word(hashes)) {
        p.heading = (int)(hashes - at);
        p.content = skip_spaces(line, hashes);
    }
    return p;
}

bool is_unfinished_marker(std::string_view s) {
    if (s.empty()) return false;
    if (s.starts_with("```") || s.starts_with("~~~")) return true;
    if (s == "-" || s == "+" || s == "*") return true;
    if (s.size() <= 6 && std::ranges::all_of(s, [](char c) { return c == '#'; })) return true;
    const bool uniform = std::ranges::all_of(s, [&](char c) { return c == s[0]; });
    if (uniform && s[0] == '=') return true;
    if (uniform && s.size() >= 2 && (s[0] == '-' || s[0] == '*' || s[0] == '_')) return true;
    return (s.back() == '.' || s.back() == ')') && s.size() > 1 && std::ranges::all_of(s.substr(0, s.size() - 1), is_digit);
}

size_t line_start(std::string_view source, size_t at) {
    const size_t newline = at == 0 ? source.npos : source.rfind('\n', at - 1);
    return newline == source.npos ? 0 : newline + 1;
}

size_t line_end(std::string_view source, size_t at) { return std::min(source.find('\n', at), source.size()); }

bool is_blank(std::string_view text) { return std::ranges::all_of(text, [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '>'; }); }
