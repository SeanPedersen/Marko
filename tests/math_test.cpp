// Formulas: their size against KaTeX's, given on stdin as "WIDTH HEIGHT DEPTH LATEX", then what must be refused, and damaged input.
#include "../src/math.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

int main() {
    constexpr float kTolerance = 0.015f; // of the text size
    int failures = 0, checks = 0;
    const auto check = [&](bool ok, const std::string &what) { checks++; if (!ok) { failures++; printf("FAIL %s\n", what.c_str()); } };
    std::vector<std::string> formulas;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        float width = 0, height = 0, depth = 0;
        std::string latex;
        in >> width >> height >> depth >> std::ws;
        std::getline(in, latex);
        const auto f = set_math(latex, true);
        const bool same = f && std::abs(f->width - width) < kTolerance && std::abs(f->height - height) < kTolerance && std::abs(f->depth - depth) < kTolerance;
        check(same, latex + (f ? ": " + std::to_string(f->width) + " " + std::to_string(f->height) + " " + std::to_string(f->depth) : ": refused"));
        formulas.push_back(latex);
    }
    check(formulas.size() > 100, "the reference was read");
    for (const char *latex : {"\\foo", "\\frac{a}", "{a", "a}", "\\left(a", "a\\right)", "x^", "x^a^b", "\\middle|", "\\sqrt[3", "\\text{a", "\\text{\\foo}", "\\left a b\\right)", "\\pmod", "a & b", "\\"}) check(!set_math(latex, false), std::string("refuses ") + latex);
    check(set_math("", false).has_value() && set_math(" ", true).has_value(), "nothing is a formula");
    check(!set_math(std::string(5000, '{'), false) && !set_math(std::string(30000, 'x'), false), "too deep or too long");
    std::string fences = "x";
    for (int i = 0; i < 40; i++) fences = "\\left(" + fences + "\\right)";
    set_math(fences, true); // must end soon

    std::mt19937 random(1);
    const auto pick = [&](size_t n) { return (size_t)(random() % n); };
    for (int i = 0; i < 40000; i++) {
        std::string s = formulas[pick(formulas.size())];
        for (size_t n = 1 + pick(3); n > 0 && !s.empty(); n--) {
            const std::string &other = formulas[pick(formulas.size())];
            const size_t at = pick(s.size()), from = pick(other.size());
            if (pick(2)) s.erase(at, 1 + pick(4));
            else s.insert(at, other.substr(from, 1 + pick(8)));
        }
        if (const auto f = set_math(s, pick(2))) if (!std::isfinite(f->width + f->height + f->depth)) check(false, "finite: " + s);
    }
    printf("math: %d of %d passed\n", checks - failures, checks);
    return failures != 0;
}
