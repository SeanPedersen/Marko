// See pattern.h. The pattern is read again at every step, which costs little as they are short.
#include "pattern.h"
#include "text.h"

#include <algorithm>
#include <climits>

namespace {

constexpr size_t kNoMatch = std::string_view::npos;

class Next { // what has to match after the current part; points to a function on the stack
public:
    template <typename F> Next(const F &f) : object_(&f), call_([](const void *o, size_t at) { return (*static_cast<const F *>(o))(at); }) {}
    size_t operator()(size_t at) const { return call_(object_, at); }

private:
    const void *object_;
    size_t (*call_)(const void *, size_t);
};

class Matcher {
public:
    Matcher(std::string_view pattern, std::string_view text) : p_(pattern), t_(text) {}

    std::optional<PatternMatch> run() {
        const size_t end = alternatives(0, p_.size(), 0, [](size_t at) { return at; });
        if (end == kNoMatch) return {};
        found_.whole = t_.substr(0, end);
        return found_;
    }

private:
    size_t part_end(size_t p) const { // of a character, a class or a group
        if (p_[p] == '\\') return p + 1 + decode_utf8(p_, p + 1).length;
        if (p_[p] == '[') {
            for (p++; p_[p] != ']'; p++) if (p_[p] == '\\') p++;
            return p + 1;
        }
        if (p_[p] != '(') return p + decode_utf8(p_, p).length;
        for (p++; p_[p] != ')';) p = part_end(p);
        return p + 1;
    }

    size_t alternatives(size_t p, size_t end, size_t at, Next next) {
        for (size_t begin = p; ; begin = p + 1) {
            for (p = begin; p < end && p_[p] != '|';) p = part_end(p);
            if (const size_t result = sequence(begin, p, at, next); result != kNoMatch || p >= end) return result;
        }
    }

    size_t sequence(size_t p, size_t end, size_t at, Next next) {
        if (p >= end) return next(at);
        const size_t stop = part_end(p);
        int least = 1, most = 1;
        const size_t after = repetition(stop, least, most);
        const auto rest = [&](size_t a) { return sequence(after, end, a, next); };
        return repeat(p, stop, least, most, at, rest);
    }

    size_t repetition(size_t p, int &least, int &most) const {
        if (p >= p_.size()) return p;
        if (p_[p] == '*') { least = 0; most = INT_MAX; return p + 1; }
        if (p_[p] == '+') { most = INT_MAX; return p + 1; }
        if (p_[p] == '?') { least = 0; return p + 1; }
        if (p_[p] != '{') return p;
        const auto number = [&] { int n = 0; while (p_[p] >= '0' && p_[p] <= '9') n = n * 10 + (p_[p++] - '0'); return n; };
        p++;
        least = most = number();
        if (p_[p] == ',') { p++; most = number(); }
        return p + 1;
    }

    size_t repeat(size_t p, size_t stop, int least, int most, size_t at, Next next) { // as often as possible
        if (most > 0) {
            const auto again = [&](size_t a) { return a == at && least <= 0 ? kNoMatch : repeat(p, stop, least - 1, most == INT_MAX ? most : most - 1, a, next); };
            if (const size_t result = one(p, stop, at, again); result != kNoMatch) return result;
        }
        return least <= 0 ? next(at) : kNoMatch;
    }

    size_t one(size_t p, size_t stop, size_t at, Next next) {
        if (p_[p] == '(') return group(p, stop, at, next);
        if (p_[p] == '^') return at == 0 ? next(at) : kNoMatch;
        if (p_[p] == '$') return at == t_.size() ? next(at) : kNoMatch;
        if (at >= t_.size()) return kNoMatch;
        const Decoded d = decode_utf8(t_, at);
        return accepts(p, stop, d.cp) ? next(at + d.length) : kNoMatch;
    }

    size_t group(size_t p, size_t stop, size_t at, Next next) {
        const std::string_view head = p_.substr(p, 3);
        const size_t end = stop - 1;
        if (head == "(?:") return alternatives(p + 3, end, at, next);
        if (head == "(?=" || head == "(?!") {
            const bool matches = alternatives(p + 3, end, at, [](size_t a) { return a; }) != kNoMatch;
            return matches == (head == "(?=") ? next(at) : kNoMatch;
        }
        size_t index = 0;
        for (size_t i = 0; i < p; i++) {
            if (p_[i] == '\\') i++;
            else if (p_[i] == '[') i = part_end(i) - 1;
            else if (p_[i] == '(' && p_[i + 1] != '?') index++;
        }
        if (index >= PatternMatch::kGroups) return kNoMatch;
        const std::string_view before = found_.groups[index];
        const auto keep = [&](size_t a) {
            found_.groups[index] = t_.substr(at, a - at);
            return next(a);
        };
        const size_t result = alternatives(p + 1, end, at, keep);
        if (result == kNoMatch) found_.groups[index] = before;
        return result;
    }

    static bool in_escape(char32_t escape, char32_t cp) {
        if (escape == 's') return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0xA0;
        if (escape == 'd') return cp >= '0' && cp <= '9';
        return cp == escape;
    }

    bool accepts(size_t p, size_t stop, char32_t cp) const {
        if (p_[p] == '.') return true;
        if (p_[p] == '\\') return in_escape(decode_utf8(p_, p + 1).cp, cp);
        if (p_[p] != '[') return decode_utf8(p_, p).cp == cp;
        const bool negated = p_[p + 1] == '^';
        bool inside = false;
        for (size_t i = p + 1 + negated; i < stop - 1;) {
            const bool escaped = p_[i] == '\\';
            const Decoded low = decode_utf8(p_, i + escaped);
            i += escaped + low.length;
            if (escaped) { inside |= in_escape(low.cp, cp); continue; }
            if (p_[i] == '-' && i + 1 < stop - 1) {
                const Decoded high = decode_utf8(p_, i + 1);
                inside |= cp >= low.cp && cp <= high.cp;
                i += 1 + high.length;
            } else inside |= cp == low.cp;
        }
        return inside != negated;
    }

    std::string_view p_, t_;
    PatternMatch found_;
};

} // namespace

std::optional<PatternMatch> match_start(std::string_view pattern, std::string_view text) { return Matcher(pattern, text).run(); }
