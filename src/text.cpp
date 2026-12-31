// See text.h.
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

constexpr char32_t kReplacement = 0xFFFD;

char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

bool valid_utf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        const Decoded d = decode_utf8(s, i);
        if (d.cp == kReplacement && d.length == 1) return false;
        i += d.length;
    }
    return true;
}

std::string from_utf16(std::string_view s, bool big_endian) {
    std::string out;
    out.reserve(s.size());
    auto unit = [&](size_t i) -> char32_t {
        const auto a = (unsigned char)s[i], b = (unsigned char)s[i + 1];
        return big_endian ? a << 8 | b : b << 8 | a;
    };
    for (size_t i = 0; i + 1 < s.size(); i += 2) {
        char32_t cp = unit(i);
        if (cp >= 0xD800 && cp < 0xDC00 && i + 3 < s.size()) {
            const char32_t low = unit(i + 2);
            if (low >= 0xDC00 && low < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00); i += 2; }
        }
        append_utf8(out, cp >= 0xD800 && cp < 0xE000 ? kReplacement : cp);
    }
    return out;
}

} // namespace

Decoded decode_utf8(std::string_view text, size_t at) {
    const auto byte = [&](size_t i) -> uint32_t { return i < text.size() ? (unsigned char)text[i] : 0; };
    const auto tail = [&](size_t i) { return (byte(i) & 0xC0) == 0x80; };
    const uint32_t a = byte(at);
    if (a < 0x80) return {a, 1};
    if (a >= 0xC2 && a < 0xE0 && tail(at + 1)) return {(a & 0x1F) << 6 | (byte(at + 1) & 0x3F), 2};
    if (a >= 0xE0 && a < 0xF0 && tail(at + 1) && tail(at + 2)) {
        const char32_t cp = (a & 0x0F) << 12 | (byte(at + 1) & 0x3F) << 6 | (byte(at + 2) & 0x3F);
        if (cp >= 0x800 && (cp < 0xD800 || cp >= 0xE000)) return {cp, 3};
    }
    if (a >= 0xF0 && a < 0xF5 && tail(at + 1) && tail(at + 2) && tail(at + 3)) {
        const char32_t cp = (a & 0x07) << 18 | (byte(at + 1) & 0x3F) << 12 | (byte(at + 2) & 0x3F) << 6 | (byte(at + 3) & 0x3F);
        if (cp >= 0x10000 && cp < 0x110000) return {cp, 4};
    }
    return {kReplacement, 1};
}

size_t previous_char(std::string_view text, size_t at) {
    if (at == 0) return 0;
    do at--; while (at > 0 && ((unsigned char)text[at] & 0xC0) == 0x80);
    return at;
}

void append_utf8(std::string &out, char32_t cp) {
    if (cp < 0x80) { out += (char)cp; return; }
    if (cp < 0x800) { out += (char)(0xC0 | cp >> 6); out += (char)(0x80 | (cp & 0x3F)); return; }
    if (cp < 0x10000) out += (char)(0xE0 | cp >> 12);
    else { out += (char)(0xF0 | cp >> 18); out += (char)(0x80 | (cp >> 12 & 0x3F)); }
    out += (char)(0x80 | (cp >> 6 & 0x3F));
    out += (char)(0x80 | (cp & 0x3F));
}

std::string decode_text(std::string bytes, TextFormat &format) {
    using Encoding = TextFormat::Encoding;
    format = {};
    if (bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF")) {
        format.encoding = bytes[0] == '\xFF' ? Encoding::Utf16Le : Encoding::Utf16Be;
        format.bom = true;
        format.lossless = bytes.size() % 2 == 0;
        bytes = from_utf16(std::string_view(bytes).substr(2), format.encoding == Encoding::Utf16Be);
    } else if (bytes.starts_with("\xEF\xBB\xBF")) {
        format.bom = true;
        bytes.erase(0, 3);
    }
    if (!valid_utf8(bytes)) {
        std::string latin1;
        latin1.reserve(bytes.size() + bytes.size() / 8);
        for (const char c : bytes) append_utf8(latin1, (unsigned char)c);
        bytes = std::move(latin1);
        format = {.encoding = Encoding::Unknown, .lossless = false};
    }
    const auto newlines = std::ranges::count(bytes, '\n'), returns = std::ranges::count(bytes, '\r');
    size_t pairs = 0;
    for (size_t at = bytes.find("\r\n"); at != bytes.npos; at = bytes.find("\r\n", at + 2)) pairs++;
    format.crlf = returns > 0;
    if (returns && (pairs != (size_t)returns || pairs != (size_t)newlines)) format.lossless = false;
    if (bytes.contains('\0')) format.lossless = false;
    std::erase(bytes, '\r');
    std::ranges::replace(bytes, '\0', ' ');
    return bytes;
}

std::string encode_text(std::string_view text, const TextFormat &format) {
    std::string utf8;
    utf8.reserve(text.size());
    for (const char c : text) { if (c == '\n' && format.crlf) utf8 += '\r'; utf8 += c; }
    if (format.encoding == TextFormat::Encoding::Utf8 || format.encoding == TextFormat::Encoding::Unknown) return (format.bom ? "\xEF\xBB\xBF" : "") + utf8;
    const bool big_endian = format.encoding == TextFormat::Encoding::Utf16Be;
    std::string out;
    const auto unit = [&](char32_t u) { const char high = (char)(u >> 8), low = (char)u; out += big_endian ? high : low; out += big_endian ? low : high; };
    unit(0xFEFF);
    for (size_t i = 0; i < utf8.size();) {
        const Decoded d = decode_utf8(utf8, i);
        i += d.length;
        if (d.cp < 0x10000) unit(d.cp);
        else { unit(0xD800 + ((d.cp - 0x10000) >> 10)); unit(0xDC00 + ((d.cp - 0x10000) & 0x3FF)); }
    }
    return out;
}

namespace {

constexpr char32_t kZeroWidthJoiner = 0x200D;

bool is_tag(char32_t cp) { return cp >= 0xE0020 && cp <= 0xE007F; } // spells the region in flags such as Scotland's

bool extends_cluster(char32_t cp) {
    return (cp >= 0x300 && cp < 0x370) || (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0x1F3FB && cp <= 0x1F3FF) || cp == kZeroWidthJoiner || (cp >= 0x20D0 && cp < 0x2100) || is_tag(cp);
}
bool is_flag_half(char32_t cp) { return cp >= 0x1F1E6 && cp <= 0x1F1FF; }

} // namespace

bool is_word_char(char32_t cp) { return cp == '_' || (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp < 0x2000); }

size_t next_word_edge(std::string_view text, size_t at, bool forward) {
    const auto word_beside = [&] { return is_word_char(decode_utf8(text, forward ? at : previous_char(text, at)).cp); };
    const auto at_end = [&] { return forward ? at >= text.size() : at == 0; };
    const auto step = [&] { at = forward ? next_cluster(text, at) : previous_cluster(text, at); };
    while (!at_end() && !word_beside()) step();
    while (!at_end() && word_beside()) step();
    return at;
}

size_t next_cluster(std::string_view text, size_t at) {
    if (at >= text.size()) return text.size();
    Decoded d = decode_utf8(text, at);
    const bool flag = is_flag_half(d.cp);
    at += d.length;
    if (flag && at < text.size() && is_flag_half(decode_utf8(text, at).cp)) return at + decode_utf8(text, at).length;
    while (at < text.size()) {
        const Decoded following = decode_utf8(text, at);
        if (!extends_cluster(following.cp) && d.cp != kZeroWidthJoiner) break;
        d = following;
        at += following.length;
    }
    return at;
}

size_t previous_cluster(std::string_view text, size_t at) {
    // Restart a little earlier and walk forward, so both directions agree on boundaries.
    constexpr int kLookBehind = 24;
    size_t start = at;
    for (int i = 0; i < kLookBehind && start > 0; i++) {
        start = previous_char(text, start);
        const char c = text[start];
        if ((unsigned char)c < 0x80) break; // ASCII always starts a cluster
    }
    size_t last = start;
    for (size_t i = start; i < at; i = next_cluster(text, i)) last = i;
    return last;
}

bool is_zero_width(char32_t cp) {
    return cp < ' ' || cp == 0x7F || (cp >= 0x200B && cp <= 0x200F) || (cp >= 0xFE00 && cp <= 0xFE0F) || cp == 0xFEFF || cp == 0x2060 || is_tag(cp);
}

// Emoji_Presentation in Unicode's emoji-data.txt. From kPictographs on, nearly all are, and those that are not have no other glyph in common fonts.
bool is_emoji_by_default(char32_t cp) {
    constexpr char32_t kFirstFlagHalf = 0x1F1E6, kLastFlagHalf = 0x1F1FF, kPictographs = 0x1F300, kLastPictograph = 0x1FAFF;
    struct Range { char32_t first, last; };
    static constexpr Range kRanges[] = {
        {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615}, {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693},
        {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE}, {0x26C4, 0x26C5}, {0x26CE, 0x26CE}, {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5},
        {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C}, {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757},
        {0x2795, 0x2797}, {0x27B0, 0x27B0}, {0x27BF, 0x27BF}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55}, {0x1F004, 0x1F004}, {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E},
        {0x1F191, 0x1F19A}, {kFirstFlagHalf, kLastFlagHalf}, {0x1F201, 0x1F201}, {0x1F21A, 0x1F21A}, {0x1F22F, 0x1F22F}, {0x1F232, 0x1F236}, {0x1F238, 0x1F23A}, {0x1F250, 0x1F251}};
    if (cp < kRanges[0].first) return false;
    if (cp >= kPictographs) return cp <= kLastPictograph;
    return std::ranges::any_of(kRanges, [cp](const Range &r) { return cp >= r.first && cp <= r.last; });
}

bool breaks_anywhere(char32_t cp) {
    return (cp >= 0x2E80 && cp < 0xAC00) || (cp >= 0xAC00 && cp < 0xD7B0) || (cp >= 0xF900 && cp < 0xFB00) || (cp >= 0xFF00 && cp < 0xFFF0) || (cp >= 0x20000 && cp < 0x40000);
}

bool forbids_line_start(char32_t cp) {
    return std::u32string_view(U"、。，．：；？！）」』】》〉〕］｝…").contains(cp);
}

bool equal_ignoring_ascii_case(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

size_t find_ignoring_ascii_case(std::string_view text, std::string_view wanted, size_t from) {
    if (wanted.empty()) return std::string_view::npos;
    const char first = lower(wanted[0]);
    for (size_t at = from; at + wanted.size() <= text.size(); at++)
        if (lower(text[at]) == first && equal_ignoring_ascii_case(text.substr(at, wanted.size()), wanted)) return at;
    return std::string_view::npos;
}

std::optional<std::pair<float, std::string_view>> leading_number(std::string_view text) {
    constexpr size_t kMaxDigits = 40;
    if (text.empty() || !std::string_view("0123456789.-").contains(text[0])) return {};
    const std::string digits(text.substr(0, kMaxDigits)); // ends with a zero, unlike `text`
    char *end = nullptr;
    const float value = strtof(digits.c_str(), &end);
    if (end == digits.c_str() || !std::isfinite(value)) return {};
    return std::pair{value, text.substr((size_t)(end - digits.c_str()))};
}
