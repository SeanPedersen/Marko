// See change_marks.h.
#include "change_marks.h"

#include <algorithm>
#include <optional>

namespace {

struct Piece { size_t begin = 0, end = 0; float top = 0, bottom = 0; }; // of the source, and the rows that show it

bool is_rule(std::string_view line) {
    constexpr size_t kMinMarks = 3;
    const size_t first = line.find_first_not_of(" \t>");
    if (first == line.npos || !std::string_view("-*_").contains(line[first])) return false;
    line.remove_prefix(first);
    const char mark = line[0];
    return (size_t)std::ranges::count(line, mark) >= kMinMarks && std::ranges::all_of(line, [mark](char c) { return c == mark || c == ' ' || c == '\t'; });
}

bool is_picture(std::string_view line) { return line.contains("![") || line.contains("<img"); }

class Placer {
public:
    Placer(const Document &doc, const Layout &layout, const Lines &source) : doc_(doc), layout_(layout), source_(source) {
        pieces_.reserve(layout.runs.size());
        for (size_t i = 0; i < layout.blocks.size(); i++) {
            const bool textless = doc.blocks[i].kind == BlockKind::Rule || doc.blocks[i].kind == BlockKind::Image;
            if (textless) add_textless(i);
            else add_text(i);
        }
    }

    ChangeMark place(const LineChange &change, ChangeKind kind) const {
        const size_t begin = source_.begin_of(change.after.begin), end = change.after.empty() ? begin : source_.end_of(change.after.end - 1);
        const auto first = std::ranges::partition_point(pieces_, [&](const Piece &p) { return p.end < begin; });
        std::optional<Piece> shown;
        for (auto p = first; !change.after.empty() && p != pieces_.end() && p->begin <= end; ++p) {
            const bool overlaps = (p->begin < end && p->end > begin) || p->begin == p->end;
            if (!overlaps) continue;
            if (!shown) shown = *p;
            shown->top = std::min(shown->top, p->top);
            shown->bottom = std::max(shown->bottom, p->bottom);
        }
        if (shown) return {kind, shown->top, shown->bottom};
        const float y = place_between(end);
        return {kind, y, y};
    }

private:
    // Rows at the edge of their block reach as far as the block does, which matters for the background of code.
    void add_text(size_t index) {
        const BlockLayout &place = layout_.blocks[index];
        if (place.first_run == place.last_run) return;
        const auto runs = std::span(layout_.runs).subspan(place.first_run, place.last_run - place.first_run);
        const float first_top = runs.front().top, last_bottom = runs.back().top + runs.back().height;
        for (const Run &run : runs) {
            if (run.marker) continue;
            uint32_t text_end = run.end;
            while (text_end > run.begin && (doc_.text[text_end - 1] == ' ')) text_end--; // it may stand for a line break and the indentation behind it
            const auto begin = source_after(doc_, run.begin), end = source_before(doc_, text_end);
            if (!begin || !end) continue;
            const float bottom = run.top + run.height;
            pieces_.push_back({*begin, std::max(*begin, *end), run.top <= first_top ? place.y : run.top, bottom >= last_bottom ? place.y + place.height : bottom});
        }
    }

    // The document does not tell where lines and pictures were written, so they are looked for behind what comes before them.
    void add_textless(size_t index) {
        const BlockLayout &place = layout_.blocks[index];
        const bool rule = doc_.blocks[index].kind == BlockKind::Rule;
        for (uint32_t line = line_behind(index); line < source_.size(); line++) {
            if (rule ? !is_rule(source_[line]) : !is_picture(source_[line])) continue;
            pieces_.push_back({source_.begin_of(line), source_.end_of(line), place.y, place.y + place.height});
            return;
        }
    }

    uint32_t line_behind(size_t index) const {
        if (pieces_.empty()) return 0;
        const uint32_t last = line_at(pieces_.back().end);
        const bool closes_front_matter = index == 1 && doc_.blocks[0].kind == BlockKind::Code && source_[0] == "---";
        const bool underlined = doc_.blocks[index - 1].kind == BlockKind::Heading && !source_[last].substr(std::min(source_[last].find_first_not_of(" \t>"), source_[last].size())).starts_with('#');
        return last + (closes_front_matter || underlined ? 2 : 1); // those two are followed by a line that looks like a rule
    }

    uint32_t line_at(size_t offset) const {
        uint32_t low = 0, high = source_.size();
        while (high - low > 1) { const uint32_t middle = low + (high - low) / 2; (source_.begin_of(middle) <= offset ? low : high) = middle; }
        return low;
    }

    float place_between(size_t at) const {
        const auto next = std::ranges::partition_point(pieces_, [at](const Piece &p) { return p.begin < at; });
        if (pieces_.empty()) return 0;
        if (next == pieces_.begin()) return next->top;
        const float above = (next - 1)->bottom;
        if (next == pieces_.end()) return above;
        return next->top > above ? (above + next->top) / 2 : next->top;
    }

    const Document &doc_;
    const Layout &layout_;
    const Lines &source_;
    std::vector<Piece> pieces_; // ascending
};

} // namespace

ChangeKind kind_of(const LineChange &change, const Lines &before) {
    if (change.after.empty()) return ChangeKind::Deleted;
    const bool was_blank = before.slice(change.before.begin, change.before.end).find_first_not_of(" \t\n") == std::string_view::npos; // such as the end of a file that text is added to
    return was_blank ? ChangeKind::Added : ChangeKind::Modified;
}

std::vector<ChangeMark> place_changes(const Document &doc, const Layout &layout, const Lines &before, const Lines &source, std::span<const LineChange> changes) {
    std::vector<ChangeMark> marks;
    if (changes.empty()) return marks;
    const Placer placer(doc, layout, source);
    marks.reserve(changes.size());
    for (const LineChange &change : changes) marks.push_back(placer.place(change, kind_of(change, before)));
    return marks;
}
