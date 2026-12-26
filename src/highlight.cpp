// A single-pass scanner for strings, numbers, comments and common keywords; it does not parse any language.
#include "highlight.h"

#include <algorithm>
#include <array>

namespace {

constexpr auto kKeywords = std::to_array<std::string_view>({
    "async", "await", "bool", "break", "case", "catch", "char", "class", "const", "constexpr", "continue", "def", "default", "do", "done", "elif", "else", "enum",
    "esac", "except", "export", "extern", "false", "fi", "final", "float", "fn", "for", "from", "func", "function", "if", "impl", "import", "in", "int", "interface",
    "let", "match", "mod", "mut", "namespace", "new", "nil", "None", "null", "package", "private", "pub", "public", "raise", "return", "self", "static", "struct",
    "switch", "template", "then", "this", "throw", "trait", "true", "True", "False", "try", "type", "typename", "use", "using", "var", "void", "while", "with", "yield"});

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_word(char c) { return c == '_' || is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char)c >= 0x80; }

bool one_of(std::string_view s, std::initializer_list<std::string_view> options) { return std::ranges::find(options, s) != options.end(); }

} // namespace

void highlight_code(Document &doc, uint32_t begin, uint32_t end, std::string_view language) {
    const std::string_view text = std::string_view(doc.text).substr(0, end);
    const bool plain = one_of(language, {"", "text", "txt", "plain", "console"});
    const bool yaml = one_of(language, {"yaml", "yml", "toml", "ini"});
    const bool hash_comments = yaml || one_of(language, {"sh", "bash", "zsh", "shell", "python", "py", "ruby", "make", "cmake", "dockerfile", "r", "perl"});
    const bool dash_comments = one_of(language, {"sql", "lua", "haskell"});
    const bool slash_comments = !hash_comments && !dash_comments;

    uint32_t pending = begin;
    auto emit = [&](uint32_t from, uint32_t to, uint16_t style) {
        if (from > pending) doc.spans.push_back({pending, from, kCode});
        if (to > from) doc.spans.push_back({from, to, (uint16_t)(kCode | style)});
        pending = to;
    };
    auto line_end = [&](uint32_t at) { return (uint32_t)std::min<size_t>(text.find('\n', at), end); };

    for (uint32_t at = begin; at < end && !plain;) {
        const char c = text[at];
        const char previous = at > begin ? text[at - 1] : '\n';
        const std::string_view rest = text.substr(at);
        const bool boundary = previous == ' ' || previous == '\t' || previous == '\n';
        if ((hash_comments && c == '#' && boundary) || (slash_comments && rest.starts_with("//") && previous != ':') || (dash_comments && rest.starts_with("--"))) {
            const uint32_t stop = line_end(at);
            emit(at, stop, kMuted);
            at = stop;
        } else if (slash_comments && rest.starts_with("/*")) {
            const size_t close = text.find("*/", at + 2);
            const auto stop = close == text.npos ? end : (uint32_t)close + 2;
            emit(at, stop, kMuted);
            at = stop;
        } else if (c == '"' || c == '`' || (c == '\'' && !is_word(previous))) {
            const uint32_t limit = c == '`' ? end : line_end(at);
            uint32_t stop = at + 1;
            while (stop < limit && text[stop] != c) stop += text[stop] == '\\' ? 2 : 1;
            if (stop >= limit) { at++; continue; } // unterminated: a lone quote or a lifetime
            emit(at, stop + 1, kString);
            at = stop + 1;
        } else if (is_word(c)) {
            uint32_t stop = at + 1;
            while (stop < end && (is_word(text[stop]) || (yaml && (text[stop] == '-' || text[stop] == '.')) || (is_digit(c) && text[stop] == '.'))) stop++;
            const bool key = yaml && stop < end && (text[stop] == ':' || (text[stop] == ' ' && text.substr(stop).starts_with(" = ")));
            if (key || std::ranges::contains(kKeywords, text.substr(at, stop - at))) emit(at, stop, kKeyword);
            else if (is_digit(c)) emit(at, stop, kNumber);
            at = stop;
        } else at++;
    }
    emit(end, end, 0);
}
