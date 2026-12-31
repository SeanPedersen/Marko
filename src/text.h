// UTF-8 decoding, encoding conversion and character classes used for line breaking.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

struct Decoded { char32_t cp = 0; uint32_t length = 1; };

Decoded decode_utf8(std::string_view text, size_t at); // invalid bytes decode as U+FFFD, length 1
size_t previous_char(std::string_view text, size_t at);
void append_utf8(std::string &out, char32_t cp);
size_t previous_cluster(std::string_view text, size_t at); // user-perceived characters: combining marks, emoji sequences, flags
size_t next_cluster(std::string_view text, size_t at);
bool is_word_char(char32_t cp);
size_t next_word_edge(std::string_view text, size_t at, bool forward); // the end of the next word, or the start of the previous one

// How a file stores its text, so that saving can restore it.
struct TextFormat {
    enum class Encoding : uint8_t { Utf8, Utf16Le, Utf16Be, Unknown } encoding = Encoding::Utf8;
    bool bom = false, crlf = false;
    bool lossless = true; // false: encode_text(decode_text(x)) would not reproduce x
};

std::string decode_text(std::string bytes, TextFormat &format); // to UTF-8 with LF line ends; unknown encodings are read as Latin-1
std::string encode_text(std::string_view text, const TextFormat &format);

bool is_zero_width(char32_t cp);
bool is_emoji_by_default(char32_t cp); // shown in colour unless the text asks for something else
bool breaks_anywhere(char32_t cp);  // CJK: a line may break before it
bool forbids_line_start(char32_t cp); // closing CJK punctuation
bool equal_ignoring_ascii_case(std::string_view a, std::string_view b);
size_t find_ignoring_ascii_case(std::string_view text, std::string_view wanted, size_t from); // npos if absent

// The number `text` starts with, and what follows it. Apple's C++ library cannot read fractions with from_chars.
std::optional<std::pair<float, std::string_view>> leading_number(std::string_view text);
