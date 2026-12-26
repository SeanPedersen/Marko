// Chemistry: the LaTeX written for \ce and \pu against what mhchem writes, given on stdin as "ce|pu TAB SOURCE TAB LATEX" with "FAIL" if it is refused.
// Then the pattern matcher alone, and input that must end soon.
#include "../src/chemistry.h"
#include "../src/pattern.h"

#include <cstdio>
#include <iostream>
#include <string>

int main() {
    int failures = 0, checks = 0;
    const auto check = [&](bool ok, const std::string &what) { checks++; if (!ok) { failures++; printf("FAIL %s\n", what.c_str()); } };
    int references = 0;
    for (std::string line; std::getline(std::cin, line); references++) {
        const size_t first = line.find('\t'), second = line.find('\t', first + 1);
        const std::string source = line.substr(first + 1, second - first - 1), expected = line.substr(second + 1), latex = chemistry_to_latex(source, line.starts_with("pu")).value_or("FAIL");
        check(latex == expected, source + "\n  expected " + expected + "\n  got      " + latex);
    }
    check(references > 100, "the reference was read");

    const auto found = [](std::string_view pattern, std::string_view text) { const auto m = match_start(pattern, text); return m ? std::string(m->whole) + "/" + std::string(m->groups[0]) : "none"; };
    check(found("(a|ab)c", "abcd") == "abc/ab", "tries the next alternative");
    check(found("a*ab?", "aaac") == "aaa/", "gives back what was repeated");
    check(found("(?:(a)|b)+$", "ab") == "ab/a", "keeps a group");
    check(found("[^x-z\\]]{2,3}", "abcd") == "abc/" && found("[^x-z\\]]{2,3}", "a]") == "none", "classes and counts");
    check(found("é(?!f)", "éf") == "none" && found("é(?=f)", "éf") == "é/", "looks ahead, in UTF-8");
    check(found("(?:)*x", "x") == "x/", "a repetition of nothing ends");

    for (const char *const part : {"{", "a", "1", "$", "\\ce{", "a1^", "_", "(", "-", "\\frac{a}{"}) {
        std::string long_source;
        while (long_source.size() < 1900) long_source += part;
        chemistry_to_latex(long_source, false);
        chemistry_to_latex(long_source, true);
    }
    check(!chemistry_to_latex(std::string(100000, 'a'), false), "too long");
    printf("chemistry: %d of %d passed\n", checks - failures, checks);
    return failures != 0;
}
