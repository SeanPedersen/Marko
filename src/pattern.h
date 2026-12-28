// A small matcher for regular expressions, for tables of short patterns. It tries one alternative after the other and remembers groups.
// Known are: classes, \s \d, groups with and without (?:, lookahead with (?= and (?!, |, ^ $, and the repetitions * + ? {m} {m,n}.
#pragma once
#include <array>
#include <optional>
#include <string_view>

struct PatternMatch {
    static constexpr size_t kGroups = 8;
    std::string_view whole;
    std::array<std::string_view, kGroups> groups; // the first one is that of the first parenthesis; empty if it took no part
};

std::optional<PatternMatch> match_start(std::string_view pattern, std::string_view text); // at the beginning of `text`
