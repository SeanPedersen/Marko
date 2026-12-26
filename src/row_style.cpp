// See row_style.h.
#include "row_style.h"
#include "line_prefix.h"
#include "source_patch.h"

#include <algorithm>
#include <array>
#include <span>

namespace {

constexpr size_t kMinFence = 3, kCodeIndent = 4, kNoBlock = (size_t)-1;
constexpr std::string_view kFence = "```", kForcedBreak = "  ";

struct Row {
    size_t begin = 0, end = 0;    // whole lines, without the last line break
    size_t underline_end = 0;     // of a heading that is written with a line of "===" below it; otherwise `end`
    size_t block = 0;
    LinePrefix prefix;            // of the first line
    size_t indent = 0;            // where in it a marker goes
    int heading = 0;
    bool code = false;
    bool more_before = false, more_after = false; // the paragraph goes on after a forced line break
};

bool is_space(char c) { return c == ' ' || c == '\t'; }

size_t skip_spaces(std::string_view s, size_t at, size_t limit) {
    while (at < std::min(limit, s.size()) && is_space(s[at])) at++;
    return at;
}

// The end of the quote marks at the start of a line, with the space that belongs to them.
size_t quote_end(std::string_view line) {
    const size_t container = parse_line_prefix(line).container, mark = line.substr(0, container).rfind('>');
    return mark == line.npos ? 0 : std::min(mark + 2, container);
}

std::string_view without_trailing_spaces(std::string_view s) {
    while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
    return s;
}

// Where the marker of a forced line break at the end of `line` starts, or the length of the line.
size_t forced_break(std::string_view line) {
    if (line.ends_with('\\')) return line.size() - 1;
    return line.ends_with(kForcedBreak) ? without_trailing_spaces(line).size() : line.size();
}

// ---- Which rows are selected ----

Row make_row(std::string_view source, size_t begin, size_t end, size_t block) {
    const LinePrefix prefix = parse_line_prefix(line_at(source, begin));
    return {.begin = begin, .end = end, .underline_end = end, .block = block, .prefix = prefix, .indent = prefix.container, .heading = prefix.heading};
}

void add_rows(const EditContext &c, size_t index, size_t from, size_t to, std::vector<Row> &out) {
    const Block &b = c.doc.blocks[index];
    const auto first = source_after(c.doc, b.text_begin), last = source_before(c.doc, b.text_end);
    if (!first || !last) return;
    const size_t begin = line_start(c.source, *first), end = line_end(c.source, std::max(*first, *last));
    if (b.kind == BlockKind::Heading || b.kind == BlockKind::Code) {
        Row row = make_row(c.source, begin, end, index);
        row.code = b.kind == BlockKind::Code;
        if (!row.code && !row.heading) {
            row.heading = b.level;
            row.underline_end = line_end(c.source, std::min(end + 1, c.source.size()));
        }
        out.push_back(row);
        return;
    }
    const LinePrefix first_line = parse_line_prefix(line_at(c.source, begin));
    for (size_t at = begin; at <= end;) {
        size_t stop = line_end(c.source, at);
        while (stop < end && forced_break(line_at(c.source, stop)) == line_at(c.source, stop).size()) stop = line_end(c.source, stop + 1);
        if (stop >= from && at <= to) {
            Row row = make_row(c.source, at, stop, index);
            row.more_before = at > begin;
            if (row.more_before && first_line.has_list()) row.indent = std::min(row.indent, first_line.list_end); // below "- [ ] ", text starts further right than the item
            row.more_after = stop < end;
            out.push_back(row);
        }
        at = stop + 1;
    }
}

std::vector<Row> selected_rows(const EditContext &c) {
    const Document &doc = c.doc;
    std::vector<Row> rows;
    if (doc.plain) return rows;
    const auto caret_line = [&] { rows.push_back(make_row(c.source, line_start(c.source, c.caret_source), line_end(c.source, c.caret_source), kNoBlock)); };
    if (doc.blocks.empty()) { caret_line(); return rows; }
    if (c.selection.empty()) {
        const size_t index = block_at(doc, c.caret);
        const Block &b = doc.blocks[index];
        const bool inside = c.caret <= b.text_end;
        if (inside && (b.html || b.kind == BlockKind::Table || b.kind == BlockKind::Rule)) return rows;
        if (inside && (b.kind == BlockKind::Code || (can_merge(b) && b.text_end > b.text_begin))) add_rows(c, index, c.caret_source, c.caret_source, rows);
        if (rows.empty()) caret_line(); // blank, or only a picture
        return rows;
    }
    const size_t from = source_after(doc, c.selection.begin).value_or(0), to = source_before(doc, c.selection.end).value_or(c.source.size());
    for (size_t i = block_at(doc, c.selection.begin); i < doc.blocks.size() && doc.blocks[i].text_begin < c.selection.end; i++) {
        const Block &b = doc.blocks[i];
        if (!b.html && (can_merge(b) || b.kind == BlockKind::Code) && b.text_end >= c.selection.begin) add_rows(c, i, from, to, rows);
    }
    return rows;
}

bool has_style(const Row &row, std::string_view source, RowStyle style) {
    const LinePrefix &p = row.prefix;
    if (row.code || style == RowStyle::Code) return row.code && style == RowStyle::Code;
    const bool ordered = p.bullet == '.' || p.bullet == ')';
    switch (style) {
        case RowStyle::Bullet: return p.has_list() && !ordered && !p.has_task();
        case RowStyle::Numbered: return ordered && !p.has_task();
        case RowStyle::Task: return p.has_task();
        case RowStyle::Quote: return source.substr(row.begin, p.container).contains('>');
        default: return row.heading == (int)style + 1;
    }
}

RowStyles styles_of(std::string_view source, const std::vector<Row> &rows) {
    RowStyles out;
    for (const Row &row : rows) (row.code ? out.code : out.text) = true;
    for (unsigned i = 0; i <= (unsigned)RowStyle::Code; i++) {
        const auto style = (RowStyle)i;
        const auto lacks_it = [&](const Row &row) { return (style == RowStyle::Code || !row.code) && !has_style(row, source, style); };
        if (out.can_toggle(style) && std::ranges::none_of(rows, lacks_it)) out.common |= 1u << i;
    }
    return out;
}

// ---- Changing them ----

// Collects patches, front to back, and takes the caret and the other end of the selection along.
class Change {
public:
    Change(std::string_view text, size_t caret, size_t anchor) : source(text), original_{caret, anchor}, moved_{caret, anchor} {}

    // They differ for a position right at the change: it ends up behind a `prefix`, but stays before a `suffix`.
    void prefix(size_t from, size_t to, std::string text) { add(from, to, std::move(text), true); }
    void suffix(size_t from, size_t to, std::string text) { add(from, to, std::move(text), false); }

    EditResult finish(bool selected) const {
        if (patches_.empty()) return {};
        Edited out{::apply(source, patches_), moved_[0]};
        if (selected) out.anchor = moved_[1];
        return out;
    }

    const std::string_view source;

private:
    void add(size_t from, size_t to, std::string text, bool pushes) {
        if (from == to && text.empty()) return;
        for (size_t i = 0; i < original_.size(); i++) {
            const size_t at = original_[i];
            if (at < from || (at == from && !pushes)) continue;
            moved_[i] -= std::min(at, to) - from;
            if (pushes || at >= to) moved_[i] += text.size();
        }
        patches_.push_back({from, to, std::move(text)});
    }

    std::array<size_t, 2> original_, moved_;
    Patches patches_;
};

struct Neighbours { const Row *before = nullptr, *after = nullptr; }; // changed as well

template <typename Visit> void each_line(std::string_view source, size_t begin, size_t end, const Visit &visit) {
    for (size_t at = begin; at <= end;) {
        const size_t stop = line_end(source, at);
        visit(at, source.substr(at, stop - at));
        at = stop + 1;
    }
}

bool touches(const Row *a, const Row &b) { return a && a->underline_end + 1 == b.begin; }

// Text above that is not separated by a blank line would become one paragraph with a row that loses its marker.
void separate_above(Change &c, const Row &row, const Neighbours &near, std::string_view container) {
    if (row.begin == 0 || touches(near.before, row)) return; // a changed row above has done it
    const std::string_view above = line_at(c.source, row.begin - 1);
    if (is_blank(above)) return;
    if (row.more_before) c.suffix(row.begin - 1 - (above.size() - forced_break(above)), row.begin - 1, {});
    c.prefix(row.begin, row.begin, std::string(without_trailing_spaces(container)) + "\n");
}

void separate_below(Change &c, const Row &row, std::string_view container) {
    const size_t end = row.underline_end;
    if (end + 1 >= c.source.size() || is_blank(line_at(c.source, end + 1))) return;
    c.suffix(end, end, "\n" + std::string(without_trailing_spaces(container)));
}

void drop_forced_break(Change &c, const Row &row) {
    const std::string_view line = line_at(c.source, row.end);
    if (row.more_after) c.suffix(row.end - (line.size() - forced_break(line)), row.end, {});
}

void drop_underline(Change &c, const Row &row) { c.suffix(row.end, row.underline_end, {}); }

// What belongs to a list item is indented; without its marker that would turn into a code block.
void outdent_rest(Change &c, const Row &row, size_t from, size_t keep, const Neighbours &near) {
    const size_t width = row.prefix.list_end - keep, stop = near.after ? near.after->begin : c.source.size();
    for (size_t at = from; at < stop;) {
        const std::string_view line = line_at(c.source, at);
        if (!is_blank(line)) {
            const size_t begin = std::min(keep, line.size()), end = skip_spaces(line, begin, begin + width);
            if (end - begin < width) return;
            c.prefix(at + begin, at + end, {});
        }
        at += line.size() + 1;
    }
}

void add_marker(Change &c, const Row &row, RowStyle style, const Neighbours &near) {
    constexpr std::string_view kMarkers[] = {"# ", "## ", "### ", "- ", "1. ", "- [ ] ", "> "};
    const LinePrefix &p = row.prefix;
    const std::string marker(kMarkers[(size_t)style]);
    const std::string_view container = c.source.substr(row.begin, row.indent);
    const bool followed = touches(&row, near.after ? *near.after : Row{});
    if (row.more_before && !touches(near.before, row)) { // the marker ends that paragraph
        const std::string_view above = line_at(c.source, row.begin - 1);
        c.suffix(row.begin - 1 - (above.size() - forced_break(above)), row.begin - 1, {});
    }
    if (style == RowStyle::Quote) {
        each_line(c.source, row.begin, row.underline_end, [&](size_t at, std::string_view line) {
            const size_t indent = std::min(row.indent, parse_line_prefix(line).container);
            c.prefix(at + indent, at + indent, marker);
        });
        if (followed) return; // both are in one quote
        drop_forced_break(c, row);
        if (row.more_after) separate_below(c, row, container);
        return;
    }
    c.prefix(row.begin + row.indent, row.begin + p.content, marker);
    if (style <= RowStyle::Heading3) { // a heading is a single line
        for (size_t at = line_end(c.source, row.begin); at < row.end; at = line_end(c.source, at + 1)) {
            const std::string_view next = line_at(c.source, at + 1);
            c.suffix(at, at + 1 + skip_spaces(next, quote_end(next), next.size()), " ");
        }
    }
    drop_forced_break(c, row);
    drop_underline(c, row);
    if (style > RowStyle::Heading3 && row.more_after && !followed) separate_below(c, row, container);
}

void remove_quote(Change &c, const Row &row, const Neighbours &near) {
    const std::string_view first = line_at(c.source, row.begin);
    const std::string_view outer = first.substr(0, first.substr(0, row.prefix.container).rfind('>'));
    separate_above(c, row, near, outer);
    each_line(c.source, row.begin, row.underline_end, [&](size_t at, std::string_view line) {
        const size_t end = quote_end(line), mark = line.substr(0, end).rfind('>');
        if (mark != line.npos) c.prefix(at + mark, at + end, {});
    });
    if (near.after && touches(&row, *near.after) && row.more_after) return; // still one paragraph
    drop_forced_break(c, row);
    separate_below(c, row, outer);
}

void remove_heading(Change &c, const Row &row, const Neighbours &near) {
    const LinePrefix &p = row.prefix;
    const std::string_view container = c.source.substr(row.begin, p.container);
    if (!p.has_list()) separate_above(c, row, near, container);
    c.prefix(row.begin + std::max(p.task_end, p.container), row.begin + p.content, {});
    if (p.heading) { // "# Title #"
        const std::string_view line = without_trailing_spaces(c.source.substr(row.begin + p.content, row.end - row.begin - p.content));
        const size_t hashes = line.find_last_not_of('#');
        if (hashes != line.npos && hashes + 1 < line.size() && is_space(line[hashes])) c.suffix(row.begin + p.content + without_trailing_spaces(line.substr(0, hashes + 1)).size(), row.end, {});
    }
    drop_underline(c, row);
    const std::string_view next = row.underline_end + 1 < c.source.size() ? line_at(c.source, row.underline_end + 1) : std::string_view{};
    if (!p.has_list() || !parse_line_prefix(next).has_list()) separate_below(c, row, container);
}

void remove_list(Change &c, const Row &row, const Neighbours &near) {
    const size_t keep = quote_end(line_at(c.source, row.begin));
    const std::string_view container = c.source.substr(row.begin, keep);
    separate_above(c, row, near, container);
    c.prefix(row.begin + keep, row.begin + row.prefix.task_end, {});
    if (const size_t second = line_end(c.source, row.begin) + 1; second <= row.end) each_line(c.source, second, row.end, [&](size_t at, std::string_view line) {
        const size_t begin = std::min(quote_end(line), line.size());
        c.prefix(at + begin, at + skip_spaces(line, begin, line.size()), {});
    });
    drop_forced_break(c, row);
    separate_below(c, row, container);
    outdent_rest(c, row, row.underline_end + 1, keep, near);
}

// ---- Code blocks ----

// One block for all of `rows`. A single one loses its marker; several keep theirs, as text.
void add_code(Change &c, std::span<const Row> rows, const Neighbours &near) {
    const Row &first = rows.front(), &last = rows.back();
    const bool single = rows.size() == 1;
    std::string quote(c.source.substr(first.begin, quote_end(line_at(c.source, first.begin))));
    each_line(c.source, first.begin, last.end, [&](size_t, std::string_view line) { if (!line.starts_with(without_trailing_spaces(quote))) quote.clear(); });
    const std::string fence(kFence);
    if (first.more_before) {
        const std::string_view above = line_at(c.source, first.begin - 1);
        c.suffix(first.begin - 1 - (above.size() - forced_break(above)), first.begin - 1, {});
    }
    const size_t end = single ? last.end : last.underline_end;
    each_line(c.source, first.begin, end, [&](size_t at, std::string_view line) {
        const size_t begin = std::min(quote.size(), line.size());
        const size_t content = !single ? begin : at == first.begin ? std::max(first.prefix.content, begin) : skip_spaces(line, begin, line.size());
        c.prefix(at + begin, at + content, at == first.begin ? fence + "\n" + quote : "");
        const size_t stop = std::max(forced_break(line), content);
        c.suffix(at + stop, at + line.size(), {});
    });
    if (single) drop_underline(c, last);
    c.suffix(last.underline_end, last.underline_end, "\n" + quote + fence);
    if (single && last.prefix.has_list()) outdent_rest(c, last, last.underline_end + 1, quote.size(), near);
}

struct Fence { char mark = 0; size_t length = 0; };

Fence fence_of(std::string_view line) {
    const std::string_view text = line.substr(parse_line_prefix(line).content);
    if (!text.starts_with("```") && !text.starts_with("~~~")) return {};
    return {text[0], std::min(text.find_first_not_of(text[0]), text.size())};
}

bool closes(std::string_view line, Fence open) {
    const std::string_view text = without_trailing_spaces(line.substr(parse_line_prefix(line).container));
    return text.size() >= std::max(open.length, kMinFence) && text.find_first_not_of(open.mark) == text.npos;
}

// Lines stay apart, so the text looks the same but for its font.
void remove_code(Change &c, const Row &row, const Neighbours &near) {
    const std::string_view source = c.source;
    size_t open_at = row.begin, body = row.begin, end = row.end;
    Fence open;
    if (row.begin > 0) open = fence_of(line_at(source, open_at = line_start(source, row.begin - 1)));
    if (!open.mark && (open = fence_of(line_at(source, row.begin))).mark) { open_at = row.begin; body = std::min(row.end + 1, source.size()); }
    if (!open.mark) open_at = row.begin;
    const std::string_view open_line = line_at(source, open_at);
    const LinePrefix p = parse_line_prefix(open_line);
    const std::string container(open_line.substr(0, open.mark ? p.container : quote_end(open_line)));

    size_t close = source.npos; // start of the closing fence
    for (size_t at = body; open.mark && at < source.size() && close == source.npos; at = line_end(source, at) + 1) {
        const std::string_view line = line_at(source, at);
        if (closes(line, open)) close = at;
        else if (at > row.end && !is_blank(line)) break;
    }
    const Row whole{.begin = open_at, .end = end, .underline_end = close == source.npos ? std::max(end, line_end(source, open_at)) : line_end(source, close), .prefix = p};
    if (!p.has_list()) separate_above(c, whole, near, container);
    const auto text_begin = [&](size_t at) { // after what the lines of the block have in common
        const std::string_view line = line_at(source, at);
        size_t skipped = 0;
        while (skipped < std::min(open.mark ? p.content : container.size(), line.size()) && (is_space(line[skipped]) || line[skipped] == '>')) skipped++;
        return at + skipped;
    };
    if (open.mark && (body >= source.size() || close == body)) { // nothing in it
        c.prefix(open_at + p.content, whole.underline_end, {});
        separate_below(c, whole, container);
        return;
    }
    if (open.mark) c.prefix(open_at + p.content, text_begin(body), {});

    bool after_blank = true, marked = false;
    const size_t last = close == source.npos ? end : close - 1;
    each_line(source, body, last, [&](size_t at, std::string_view line) {
        const size_t text = text_begin(at), line_stop = at + line.size();
        const std::string_view shown = source.substr(text, line_stop - text);
        const auto is_marked = [](std::string_view s) { const LinePrefix q = parse_line_prefix(s); return q.has_list() || q.heading || s.starts_with('>') || s.starts_with('|'); };
        marked |= is_marked(shown);
        const size_t indent = skip_spaces(shown, 0, shown.size());
        const bool is_code = !open.mark || (after_blank && !marked && (indent >= kCodeIndent || shown.substr(0, indent).contains('\t')));
        if (is_code) c.prefix(text, text + indent, {});
        const std::string_view next = line_stop < last ? source.substr(text_begin(line_stop + 1), line_end(source, line_stop + 1) - text_begin(line_stop + 1)) : std::string_view{};
        after_blank = is_blank(shown);
        if (!after_blank && !is_blank(next) && !is_marked(shown) && !is_marked(next) && forced_break(shown) == shown.size()) c.suffix(line_stop, line_stop, std::string(kForcedBreak));
    });
    if (close != source.npos) c.suffix(close - 1, whole.underline_end, {});
    separate_below(c, whole, container);
}

void remove_style(Change &c, const Row &row, RowStyle style, const Neighbours &near) {
    switch (style) {
        case RowStyle::Bullet:
        case RowStyle::Numbered:
        case RowStyle::Task: return remove_list(c, row, near);
        case RowStyle::Quote: return remove_quote(c, row, near);
        case RowStyle::Code: return remove_code(c, row, near);
        default: return remove_heading(c, row, near);
    }
}

} // namespace

RowStyles row_styles(const EditContext &c) { return styles_of(c.source, selected_rows(c)); }

EditResult toggle_row_style(const EditContext &c, RowStyle style) {
    std::vector<Row> rows = selected_rows(c);
    const RowStyles styles = styles_of(c.source, rows);
    if (!styles.can_toggle(style)) return {};
    const bool on = !styles.has(style);
    std::erase_if(rows, [&](const Row &row) { return on ? row.code || has_style(row, c.source, style) : style != RowStyle::Code && row.code; });

    const uint32_t other_end = c.caret == c.selection.begin ? c.selection.end : c.selection.begin;
    Change change(c.source, c.caret_source, source_before(c.doc, other_end).value_or(c.caret_source));
    const auto near = [&](size_t first, size_t last) { return Neighbours{first ? &rows[first - 1] : nullptr, last + 1 < rows.size() ? &rows[last + 1] : nullptr}; };
    for (size_t i = 0; i < rows.size(); i++) {
        if (!on) { remove_style(change, rows[i], style, near(i, i)); continue; }
        if (style != RowStyle::Code) { add_marker(change, rows[i], style, near(i, i)); continue; }
        size_t last = i;
        while (last + 1 < rows.size() && rows[last + 1].block - rows[last].block <= 1) last++;
        add_code(change, std::span(rows).subspan(i, last - i + 1), near(i, last));
        i = last;
    }
    return change.finish(!c.selection.empty());
}
