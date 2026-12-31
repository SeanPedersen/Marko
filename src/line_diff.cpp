// See line_diff.h. The comparison is Myers' "An O(ND) Difference Algorithm", run on what lies between the common first and last lines.
#include "line_diff.h"

#include <algorithm>

namespace {

constexpr int kMaxEdits = 1000; // texts that differ more are one single change; the history below grows with the square of this

struct Edit { int before = 0, after = 0; bool insertion = false; }; // the line that is only in one of the texts, and the place in the other

struct Middle { const Lines &before, &after; uint32_t offset = 0; int before_count = 0, after_count = 0; }; // the lines from `offset` on

// How far each diagonal (before - after) gets with a number of edits. Only every other diagonal is reachable with each number.
class History {
public:
    void add(const std::vector<int> &reach, int origin, int edits) { for (int k = -edits; k <= edits; k += 2) reached_.push_back(reach[(size_t)(origin + k)]); }
    int operator()(int edits, int diagonal) const { return reached_[(size_t)(edits * (edits + 1) / 2 + (diagonal + edits) / 2)]; }

private:
    std::vector<int> reached_;
};

std::vector<Edit> trace_back(const Middle &m, const History &history, int edits) {
    std::vector<Edit> path;
    int diagonal = m.before_count - m.after_count;
    for (int d = edits; d > 0; d--) {
        const bool insertion = diagonal == -d || (diagonal != d && history(d - 1, diagonal - 1) < history(d - 1, diagonal + 1));
        diagonal += insertion ? 1 : -1;
        const int before = history(d - 1, diagonal);
        path.push_back({before, before - diagonal, insertion});
    }
    std::ranges::reverse(path);
    return path;
}

// Empty if there are too many edits.
std::vector<Edit> shortest_edits(const Middle &m) {
    const int most = std::min(m.before_count + m.after_count, kMaxEdits), origin = most + 1;
    std::vector<int> reach((size_t)(2 * most + 3), 0);
    History history;
    for (int d = 0; d <= most; d++) {
        for (int k = -d; k <= d; k += 2) {
            const int below = reach[(size_t)(origin + k + 1)], left = reach[(size_t)(origin + k - 1)];
            int x = k == -d || (k != d && left < below) ? below : left + 1;
            while (x < m.before_count && x - k < m.after_count && m.before[m.offset + (uint32_t)x] == m.after[m.offset + (uint32_t)(x - k)]) x++;
            reach[(size_t)(origin + k)] = x;
            if (x >= m.before_count && x - k >= m.after_count) return trace_back(m, history, d);
        }
        history.add(reach, origin, d);
    }
    return {};
}

} // namespace

Lines::Lines(std::string_view text) : text_(text), starts_{0} {
    for (size_t at = text.find('\n'); at != text.npos; at = text.find('\n', at + 1)) starts_.push_back((uint32_t)at + 1);
}

std::vector<LineChange> changed_lines(const Lines &before, const Lines &after) {
    const uint32_t shorter = std::min(before.size(), after.size());
    uint32_t head = 0, tail = 0;
    while (head < shorter && before[head] == after[head]) head++;
    while (tail < shorter - head && before[before.size() - 1 - tail] == after[after.size() - 1 - tail]) tail++;
    const LineChange whole{{head, before.size() - tail}, {head, after.size() - tail}};
    if (whole.before.empty() && whole.after.empty()) return {};
    if (whole.before.empty() || whole.after.empty()) return {whole};

    const std::vector<Edit> edits = shortest_edits({before, after, head, (int)whole.before.size(), (int)whole.after.size()});
    if (edits.empty()) return {whole};
    std::vector<LineChange> changes;
    for (const Edit &e : edits) {
        const uint32_t b = head + (uint32_t)e.before, a = head + (uint32_t)e.after;
        if (changes.empty() || changes.back().before.end != b || changes.back().after.end != a) changes.push_back({{b, b}, {a, a}});
        (e.insertion ? changes.back().after : changes.back().before).end++;
    }
    return changes;
}

// Whole lines come and go with one of the line breaks beside them; at the end of the text that is the one before.
Patch restoring_patch(const Lines &before, const Lines &after, const LineChange &change) {
    const std::string old(before.slice(change.before.begin, change.before.end));
    const size_t begin = after.begin_of(change.after.begin);
    const bool at_end = change.after.end == after.size();
    if (change.after.empty()) return {begin, begin, at_end ? "\n" + old : old + "\n"};
    if (!change.before.empty()) return {begin, after.end_of(change.after.end - 1), old};
    return at_end ? Patch{begin - 1, after.end_of(change.after.end - 1), ""} : Patch{begin, after.begin_of(change.after.end), ""};
}

ChangedPart changed_part(std::string_view before, std::string_view after) {
    const auto inside_character = [](std::string_view text, size_t at) { return at < text.size() && ((unsigned char)text[at] & 0xC0) == 0x80; };
    const size_t shorter = std::min(before.size(), after.size());
    size_t head = 0, tail = 0;
    while (head < shorter && before[head] == after[head]) head++;
    while (head > 0 && (inside_character(before, head) || inside_character(after, head))) head--;
    while (tail < shorter - head && before[before.size() - 1 - tail] == after[after.size() - 1 - tail]) tail++;
    while (tail > 0 && (inside_character(before, before.size() - tail) || inside_character(after, after.size() - tail))) tail--;
    return {{(uint32_t)head, (uint32_t)(before.size() - tail)}, {(uint32_t)head, (uint32_t)(after.size() - tail)}};
}
