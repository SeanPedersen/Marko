// See source_edit.h. Positions named *_source or "at" are byte offsets in the source; all others are in the rendered text.
#include "source_edit.h"
#include "line_prefix.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <vector>

namespace {

constexpr std::string_view kStyleMarkers = "*_~`";
constexpr std::string_view kFence = "```";

struct Patch { size_t begin = 0, end = 0; std::string text; }; // ascending and non-overlapping within one list
using Patches = std::vector<Patch>;

std::string apply(std::string_view source, const Patches &patches) {
    std::string out;
    out.reserve(source.size() + 64);
    size_t at = 0;
    for (const Patch &p : patches) {
        out += source.substr(at, p.begin - at);
        out += p.text;
        at = p.end;
    }
    return out += source.substr(at);
}

Edited replace(std::string_view source, size_t begin, size_t end, std::string_view text) {
    return {apply(source, {{begin, end, std::string(text)}}), begin + text.size()};
}

const Block *block_ptr(const Document &doc, uint32_t text) { return doc.blocks.empty() ? nullptr : &doc.blocks[block_at(doc, text)]; }

bool holds_structure(const Block &b) { return b.kind == BlockKind::Table || b.kind == BlockKind::Code || b.html; }
bool can_merge(const Block &b) { return (b.kind == BlockKind::Paragraph || b.kind == BlockKind::Heading) && !b.html; }

// The span whose style applies to text typed at `at`.
const Span *span_before(const Document &doc, uint32_t at) {
    const auto next = std::ranges::partition_point(doc.spans, [&](const Span &s) { return s.begin < at; });
    if (next == doc.spans.begin()) return nullptr;
    const Span &s = *(next - 1);
    return s.end >= at ? &s : nullptr;
}
const Span *span_after(const Document &doc, uint32_t at) {
    const auto next = std::ranges::partition_point(doc.spans, [&](const Span &s) { return s.end <= at; });
    return next != doc.spans.end() && next->begin <= at ? &*next : nullptr;
}
bool is_styled(const Span *s) { return s && (s->style || s->link != kNoLink); }

// The rest of a link after its text: "](url)" or ">" for "<url>".
std::string_view link_tail(std::string_view source, size_t at) {
    if (source.substr(at).starts_with(">")) return source.substr(at, 1);
    if (!source.substr(at).starts_with("](") && !source.substr(at).starts_with("][")) return {};
    const char open = source[at + 1], close = open == '(' ? ')' : ']';
    int depth = 0;
    for (size_t i = at + 1; i < source.size() && source[i] != '\n'; i++) {
        if (source[i] == '\\') { i++; continue; }
        if (source[i] == open) depth++;
        if (source[i] == close && --depth == 0) return source.substr(at, i + 1 - at);
    }
    return {};
}

// Moves a source position over the markers that surround it.
size_t before_markers(std::string_view source, size_t at) {
    while (at > 0 && (kStyleMarkers.contains(source[at - 1]) || source[at - 1] == '[' || source[at - 1] == '<')) at--;
    return at;
}
size_t after_markers(std::string_view source, size_t at) {
    while (at < source.size()) {
        if (kStyleMarkers.contains(source[at])) at++;
        else if (const auto tail = link_tail(source, at); !tail.empty()) at += tail.size();
        else break;
    }
    return at;
}

// Removes the source of the rendered text in [begin, end), leaving all markup in place.
void erase_pieces(const Document &doc, uint32_t begin, uint32_t end, Patches &out) {
    auto s = std::ranges::partition_point(doc.map, [&](const SourceSegment &m) { return m.text + m.length <= begin; });
    for (; s != doc.map.end() && s->text < end; ++s) {
        if (!s->length) continue;
        size_t from = s->source, to = s->source + s->source_length;
        if (s->verbatim()) { to = from + std::min(end - s->text, s->length); from += std::max(begin, s->text) - s->text; }
        if (!out.empty() && out.back().end == from) out.back().end = to;
        else if (out.empty() || from > out.back().end) out.push_back({from, to, {}});
    }
}

// After an erase inside styled text: drops markers around nothing and moves spaces out, since "**a **" is not bold.
void tidy_markers(Edited &e) {
    const auto rest = [&] { return std::string_view(e.source).substr(e.caret); };
    const auto head = [&] { return std::string_view(e.source).substr(0, e.caret); };
    for (bool changed = true; changed;) {
        changed = false;
        for (const std::string_view m : {"**", "~~", "*", "_", "`"}) {
            if (!head().ends_with(m) || !rest().starts_with(m)) continue;
            e.source.erase(e.caret - m.size(), 2 * m.size());
            e.caret -= m.size();
            changed = true;
            break;
        }
        if (const size_t wiki = head().rfind("[["); wiki != std::string::npos && rest().starts_with("]]") && (head().ends_with("[[") || head().ends_with('|')) && !head().substr(wiki).contains('\n') && !head().substr(wiki).contains("]]")) {
            e.source.erase(wiki, e.caret + 2 - wiki);
            e.caret = wiki;
            changed = true;
        }
        if (const auto tail = link_tail(e.source, e.caret); tail.size() > 1 && head().ends_with("[")) {
            e.source.erase(e.caret - 1, tail.size() + 1);
            e.caret--;
            changed = true;
        }
    }
    size_t spaces = e.caret;
    while (spaces > 0 && e.source[spaces - 1] == ' ') spaces--;
    size_t closing = e.caret;
    while (closing < e.source.size() && std::string_view("*_~").contains(e.source[closing])) closing++;
    if (spaces < e.caret && closing > e.caret && spaces > 0) { std::rotate(e.source.begin() + spaces, e.source.begin() + e.caret, e.source.begin() + closing); e.caret = closing; return; }
    size_t after = e.caret, opening = e.caret;
    while (after < e.source.size() && e.source[after] == ' ') after++;
    while (opening > 0 && std::string_view("*_~").contains(e.source[opening - 1])) opening--;
    if (after > e.caret && opening < e.caret) { std::rotate(e.source.begin() + opening, e.source.begin() + e.caret, e.source.begin() + after); e.caret = opening; }
}

// Joins block `b` onto block `a`, dropping the prefix of `b` and everything between them.
EditResult join_patches(const EditContext &c, const Block &a, const Block &b, Patches first, const Patches &last) {
    const auto end_of_a = source_before(c.doc, a.text_end), start_of_b = source_after(c.doc, b.text_begin);
    if (!end_of_a || !start_of_b) return {};
    const size_t from = line_end(c.source, *end_of_a), start = line_start(c.source, *start_of_b);
    const size_t to = std::min(*start_of_b, start + parse_line_prefix(line_at(c.source, start)).content);
    if (to < from) return {};
    first.push_back({from, to, {}});
    first.insert(first.end(), last.begin(), last.end());
    return Edited{apply(c.source, first), from};
}

// Replaces a selection. Within one block the new text takes over the style of what it replaces.
EditResult replace_range(const EditContext &c, TextRange range, const std::string &inserted) {
    const Document &doc = c.doc;
    if (range.empty() || doc.blocks.empty()) return {};
    if (doc.plain) return replace(c.source, range.begin, range.end, inserted);
    const bool everything = range.begin <= doc.blocks.front().text_begin && range.end >= doc.blocks.back().text_end;
    const Block &a = doc.blocks[block_at(doc, range.begin)], &b = doc.blocks[block_at(doc, range.end)];
    if (everything && &a != &b) return Edited{inserted, inserted.size()};
    const auto at = range.begin > a.text_begin ? source_before(doc, range.begin) : source_after(doc, range.begin);
    if (!at) return {};

    if (&a != &b && can_merge(a) && can_merge(b)) {
        Patches first, last;
        erase_pieces(doc, range.begin, a.text_end, first);
        erase_pieces(doc, b.text_begin, range.end, last);
        if (auto joined = join_patches(c, a, b, first, last)) {
            joined->caret = *at;
            if (is_styled(span_before(doc, range.begin))) tidy_markers(*joined);
            return inserted.empty() ? joined : replace(joined->source, joined->caret, joined->caret, inserted);
        }
    }
    Patches pieces;
    erase_pieces(doc, range.begin, range.end, pieces);
    if (pieces.empty()) return {};
    size_t last = pieces.back().begin + inserted.size(); // where the final piece was, in the new source
    for (size_t i = 0; i + 1 < pieces.size(); i++) last -= pieces[i].end - pieces[i].begin;
    const size_t caret = pieces.front().begin;
    pieces.front().text = inserted;
    Edited e{apply(c.source, pieces), caret};
    if (a.kind != BlockKind::Code) {
        const Span *right = span_after(doc, range.end); // styled text that lost its beginning
        if (pieces.size() > 1 && is_styled(right) && right->begin < range.end) { e.caret = last; tidy_markers(e); e.caret = caret; }
        if (inserted.empty() && (is_styled(span_before(doc, range.begin)) || is_styled(span_after(doc, range.begin)))) { tidy_markers(e); return e; }
    }
    e.caret = caret + inserted.size();
    return e;
}

EditResult erase_range(const EditContext &c, TextRange range) { return replace_range(c, range, {}); }

// Turns the line at `at` into a plain paragraph, separated from its neighbours. The caret goes to its start.
Edited strip_prefix(std::string_view source, size_t at) {
    const size_t start = line_start(source, at), end = line_end(source, at);
    const LinePrefix p = parse_line_prefix(source.substr(start, end - start));
    size_t from = start, to = start + p.content;
    if (p.heading && p.has_list()) from = start + p.task_end;
    else if (p.heading) from = start + p.container;
    else if (p.has_list()) { // keep quote marks, drop the indentation of the item
        const size_t quote = source.substr(start, p.container).rfind('>');
        from = quote == source.npos ? start : std::min(start + quote + 2, start + p.container);
    } else if (const size_t quote = source.substr(start, p.container).rfind('>'); quote != source.npos) from = start + quote;
    const std::string container(source.substr(start, from - start));
    std::string before, after;
    if (start > 0 && !is_blank(line_at(source, start - 1))) before = container + "\n";
    if (end + 1 < source.size() && !is_blank(line_at(source, end + 1))) after = "\n" + container;
    Patches patches{{start, start, before}, {from, to, {}}};
    if (!after.empty()) patches.push_back({end, end, after});
    return {apply(source, patches), from + before.size()};
}

std::string escape_for_cell(std::string_view text) {
    std::string out;
    for (const char ch : text) { if (ch == '\n') out += "<br>"; else if (ch == '|') out += "\\|"; else out += ch; }
    return out;
}

bool is_wiki_link(const Document &doc, const Span &s) { return s.link != kNoLink && doc.links[s.link].starts_with(kWikiScheme); }

// An address that cannot end the link early.
std::string safe_address(std::string_view address, bool in_cell) {
    int depth = 0;
    bool balanced = true;
    for (const char ch : address) { depth += (ch == '(') - (ch == ')'); balanced &= depth >= 0; }
    balanced &= depth == 0;
    std::string out = address.starts_with("www.") ? "https://" : "";
    for (const char ch : address) {
        constexpr char kHex[] = "0123456789ABCDEF";
        const bool unsafe = (unsigned char)ch <= ' ' || ch == '<' || ch == '>' || ch == '\\' || (in_cell && ch == '|') || (!balanced && (ch == '(' || ch == ')'));
        if (unsafe) { out += '%'; out += kHex[(unsigned char)ch >> 4]; out += kHex[ch & 15]; }
        else out += ch;
    }
    return out;
}

// Styles in nesting order, outermost first.
constexpr std::array<std::pair<Style, std::string_view>, 4> kNesting{{{kBold, "**"}, {kItalic, "*"}, {kStrike, "~~"}, {kCode, "`"}}};

std::string markers(uint16_t style, bool closing) {
    std::string out;
    for (const auto &[bit, m] : kNesting) if (style & bit) closing ? (void)out.insert(0, m) : (void)out.append(m);
    return out;
}

// A stretch of source text with uniform style, used to rebuild a line with different markers.
struct Piece { uint16_t style = 0, link = kNoLink; std::string raw; std::string_view tail; bool bracketed = false; };

// Spaces at the edge of a style move outside it, because "**a **" is not bold.
std::vector<Piece> separate_edge_spaces(const std::vector<Piece> &pieces) {
    std::vector<Piece> out;
    for (size_t i = 0; i < pieces.size(); i++) {
        const Piece &p = pieces[i];
        const uint16_t before = i ? pieces[i - 1].style : 0, after = i + 1 < pieces.size() ? pieces[i + 1].style : 0;
        const size_t first = p.raw.find_first_not_of(' '), last = p.raw.find_last_not_of(' ');
        const auto add = [&](size_t from, size_t to, uint16_t style) {
            if (from >= to) return;
            Piece part = p;
            part.raw = p.raw.substr(from, to - from);
            part.style = style;
            out.push_back(std::move(part));
        };
        if ((p.style & kCode) || first == p.raw.npos) { out.push_back(p); if (first == p.raw.npos) out.back().style = p.style & before & after; continue; }
        add(0, first, p.style & before);
        add(first, last + 1, p.style);
        add(last + 1, p.raw.size(), p.style & after);
    }
    return out;
}

std::string emit(const std::vector<Piece> &pieces) {
    std::string out;
    std::vector<std::pair<uint16_t, uint16_t>> open; // {style bit, 0} or {0, link}
    std::string_view tail;
    const auto close_from = [&](size_t depth) {
        while (open.size() > depth) {
            if (open.back().first) { for (const auto &[bit, m] : kNesting) if (bit == open.back().first) out += m; }
            else out += tail;
            open.pop_back();
        }
    };
    uint16_t link = kNoLink, around_link = 0; // styles that continue before or after the link go around it
    for (size_t at = 0; at < pieces.size(); at++) {
        const Piece &p = pieces[at];
        if (p.link != link) {
            link = p.link;
            uint16_t common = kBold | kItalic | kStrike;
            size_t end = at;
            for (; end < pieces.size() && pieces[end].link == link; end++) common &= pieces[end].style;
            around_link = common & ((at ? pieces[at - 1].style : 0) | (end < pieces.size() ? pieces[end].style : 0));
        }
        std::vector<std::pair<uint16_t, uint16_t>> wanted;
        if (p.link != kNoLink) {
            for (const auto &[bit, m] : kNesting) if (around_link & bit) wanted.push_back({bit, 0});
            wanted.push_back({0, p.link});
        }
        for (const auto &[bit, m] : kNesting) if (p.style & bit && !(p.link != kNoLink && around_link & bit)) wanted.push_back({bit, 0});
        size_t same = 0;
        while (same < open.size() && same < wanted.size() && open[same] == wanted[same]) same++;
        close_from(same);
        for (size_t i = same; i < wanted.size(); i++) {
            open.push_back(wanted[i]);
            if (!wanted[i].first) { tail = p.tail; out += p.bracketed ? "<" : tail.empty() ? "" : "["; }
            for (const auto &[bit, m] : kNesting) if (bit == wanted[i].first) out += m;
        }
        out += p.raw;
    }
    close_from(0);
    return out;
}

constexpr uint16_t kNewLink = kNoLink - 1;

// Rewrites one paragraph, heading or table cell so that `range` gains or loses `style`, or becomes a link that ends with `new_tail`.
bool restyle_unit(const EditContext &c, TextRange unit, TextRange range, uint16_t style, bool add, Patches &out, std::string_view new_tail = {}) {
    const Document &doc = c.doc;
    uint32_t begin = std::max(unit.begin, range.begin), end = std::min(unit.end, range.end);
    while (begin < end && doc.text[begin] == ' ') begin++;
    while (end > begin && doc.text[end - 1] == ' ') end--;
    if (begin >= end) return false;
    for (const Span &s : doc.spans) { // [[links]] are styled as a whole; markers inside would change where they lead
        if (s.begin >= end || s.end <= begin || !is_wiki_link(doc, s)) continue;
        const auto link = link_in(doc, c.source, {s.begin, s.end});
        if (!link || link->form != LinkSource::Form::Wiki || link->text_begin != source_after(doc, link->text.begin)) return false;
        begin = std::min(begin, link->text.begin);
        end = std::max(end, link->text.end);
    }
    // Neighbouring styled text is rewritten too, because its markers may have to move.
    TextRange group{begin, end};
    for (const Span *s = span_after(doc, group.begin); s && s->begin >= unit.begin && is_styled(s); s = span_before(doc, group.begin)) {
        if (s->begin == group.begin && (group.begin == unit.begin || !is_styled(span_before(doc, group.begin)) || span_before(doc, group.begin) == s)) break;
        group.begin = s->begin;
        if (group.begin <= unit.begin) break;
    }
    if (group.begin > unit.begin && span_before(doc, group.begin) && is_styled(span_before(doc, group.begin)) && span_before(doc, group.begin)->end == group.begin) group.begin = span_before(doc, group.begin)->begin;
    for (const Span *s = span_before(doc, group.end); s && is_styled(s) && s->end > group.end; ) group.end = s->end;
    while (group.end < unit.end && is_styled(span_after(doc, group.end)) && span_after(doc, group.end)->begin == group.end) group.end = span_after(doc, group.end)->end;

    std::vector<Piece> pieces;
    size_t first_source = c.source.npos, last_source = 0;
    for (const SourceSegment &m : doc.map) {
        if (!m.length || m.text + m.length <= group.begin) continue;
        if (m.text >= group.end) break;
        for (uint32_t at = std::max(m.text, group.begin); at < std::min(m.text + m.length, group.end);) {
            const Span *span = span_after(doc, at);
            if (!span) return false;
            if (is_wiki_link(doc, *span)) {
                const auto link = link_in(doc, c.source, {span->begin, span->end});
                if (!link || link->text_begin != source_after(doc, link->text.begin)) return false;
                if (at > link->text.begin && !pieces.empty() && last_source == link->end) { at = std::min(m.text + m.length, link->text.end); continue; } // the rest of one that is done
                uint16_t outside = span->style;
                if (at >= begin && at < end) outside = add ? outside | style : outside & ~style;
                if (first_source == c.source.npos) first_source = link->begin;
                pieces.push_back({.style = outside, .raw = std::string(c.source.substr(link->begin, link->end - link->begin))});
                last_source = link->end;
                at = std::min(m.text + m.length, link->text.end);
                continue;
            }
            uint32_t stop = std::min({m.text + m.length, group.end, span->end});
            if (at < begin) stop = std::min(stop, begin);
            else if (at < end) stop = std::min(stop, end);
            const size_t from = m.verbatim() ? m.source + (at - m.text) : m.source, to = m.verbatim() ? m.source + (stop - m.text) : m.source + m.source_length;
            Piece p{.style = span->style, .link = span->link, .raw = std::string(c.source.substr(from, to - from))};
            if (at >= begin && at < end) p.style = add ? p.style | style : p.style & ~style;
            if (p.link != kNoLink) {
                const auto link_end = source_before(doc, span->end);
                size_t close = link_end.value_or(to);
                while (close < c.source.size() && kStyleMarkers.contains(c.source[close])) close++;
                p.tail = link_tail(c.source, close);
                p.bracketed = p.tail == ">";
            } else if (!new_tail.empty() && at >= begin && at < end) {
                p.link = kNewLink;
                p.tail = new_tail;
            }
            if (first_source == c.source.npos) first_source = from;
            else if (from > last_source) { // keep escapes and line breaks that sit between two pieces
                const std::string_view gap = c.source.substr(last_source, from - last_source);
                if (gap.contains('\n')) return false;
                if (gap.ends_with('\\')) p.raw.insert(0, "\\");
            }
            last_source = to;
            pieces.push_back(std::move(p));
            at = m.verbatim() ? stop : m.text + m.length;
        }
    }
    if (pieces.empty()) return false;
    size_t from = first_source, to = last_source;
    if (is_styled(span_after(doc, group.begin))) from = before_markers(c.source, from);
    if (is_styled(span_before(doc, group.end))) to = after_markers(c.source, to);
    if (from > 0 && c.source[from - 1] == '\\' && !pieces.front().raw.starts_with('\\')) { from--; pieces.front().raw.insert(0, "\\"); }
    out.push_back({from, to, emit(separate_edge_spaces(pieces))});
    return true;
}

// ---- Tables ----

struct Row { std::string head; std::vector<std::string> cells; std::string tail; }; // cells keep their padding
struct Table { size_t begin = 0, end = 0; std::vector<Row> rows; };                 // rows[1] is the delimiter row

Row split_row(std::string_view line) {
    size_t at = parse_line_prefix(line).content;
    if (at < line.size() && line[at] == '|') at++;
    Row row{.head = std::string(line.substr(0, at)), .cells = {}, .tail = {}};
    size_t cell = at;
    for (; at < line.size(); at++) {
        if (line[at] == '\\') { at++; continue; }
        if (line[at] == '|') { row.cells.emplace_back(line.substr(cell, at - cell)); cell = at + 1; }
    }
    const std::string_view rest = line.substr(std::min(cell, line.size()));
    if (is_blank(rest) && !row.cells.empty()) row.tail = "|" + std::string(rest);
    else row.cells.emplace_back(rest);
    return row;
}

std::string join_row(const Row &row) {
    std::string out = row.head;
    for (size_t i = 0; i < row.cells.size(); i++) out += (i ? "|" : "") + row.cells[i];
    return out + row.tail;
}

std::optional<Table> read_table(const EditContext &c, const Block &b) {
    const auto inside = source_after(c.doc, b.text_begin);
    if (!inside) return {};
    const auto is_row = [&](size_t at) { return line_at(c.source, at).contains('|'); };
    Table t{.begin = line_start(c.source, *inside), .end = 0, .rows = {}};
    while (t.begin > 0 && is_row(t.begin - 1)) t.begin = line_start(c.source, t.begin - 1);
    for (size_t at = t.begin; at <= c.source.size() && is_row(at);) {
        t.rows.push_back(split_row(line_at(c.source, at)));
        t.end = line_end(c.source, at);
        at = t.end + 1;
    }
    if (t.rows.size() < 2) return {};
    return t;
}

} // namespace

// ---- Positions ----

size_t block_at(const Document &doc, uint32_t text) {
    const auto after = std::ranges::partition_point(doc.blocks, [&](const Block &b) { return b.text_begin <= text; });
    return after == doc.blocks.begin() ? 0 : (size_t)(after - doc.blocks.begin()) - 1;
}

std::optional<size_t> cell_at(const Document &doc, uint32_t text) {
    const Block *b = block_ptr(doc, text);
    if (!b || b->kind != BlockKind::Table) return {};
    for (uint32_t i = b->first; i < b->last; i++) {
        const Cell &cell = doc.cells[i];
        if (cell.last_span > cell.first_span && doc.spans[cell.last_span - 1].end >= text) return i;
    }
    return {};
}

bool is_caret_stop(const Document &doc, uint32_t text) {
    if (text < doc.text.size() && ((unsigned char)doc.text[text] & 0xC0) == 0x80) return false; // inside a character
    const auto next = std::ranges::partition_point(doc.spans, [&](const Span &s) { return s.end < text; });
    return next != doc.spans.end() && next->begin <= text && source_before(doc, text).has_value();
}

std::optional<size_t> source_before(const Document &doc, uint32_t text) {
    if (doc.plain) return text;
    const Block *b = block_ptr(doc, text);
    if (!b) return {};
    const auto next = std::ranges::partition_point(doc.map, [&](const SourceSegment &m) { return m.text < text; });
    if (next != doc.map.begin()) {
        const SourceSegment &m = *(next - 1);
        if (m.text >= b->text_begin && m.text + m.length >= text) return m.source + (m.verbatim() ? text - m.text : text == m.text + m.length ? m.source_length : 0);
    }
    if (next != doc.map.end() && next->text == text && text <= b->text_end) return next->source;
    return {};
}

std::optional<size_t> source_after(const Document &doc, uint32_t text) {
    if (doc.plain) return text;
    const Block *b = block_ptr(doc, text);
    if (!b) return {};
    const auto at = std::ranges::partition_point(doc.map, [&](const SourceSegment &m) { return m.text + m.length < text || (m.length && m.text + m.length == text); });
    if (at != doc.map.end() && at->text <= text && text <= b->text_end) return at->source + (at->verbatim() ? text - at->text : 0);
    return source_before(doc, text);
}

uint32_t text_from_source(const Document &doc, size_t source) {
    if (doc.plain) return (uint32_t)std::min(source, doc.text.size());
    const auto next = std::ranges::partition_point(doc.map, [&](const SourceSegment &m) { return m.source <= source; });
    if (next == doc.map.begin()) return doc.map.empty() ? 0 : doc.map.front().text;
    const SourceSegment &m = *(next - 1);
    const size_t within = source - m.source;
    return m.text + (within >= m.source_length ? m.length : m.verbatim() ? (uint32_t)within : 0);
}

// ---- Typing ----

EditResult insert_text(const EditContext &c, std::string_view text) {
    const Block *block = block_ptr(c.doc, c.caret);
    const bool in_table = block && !c.doc.plain && block->kind == BlockKind::Table;
    const std::string inserted = in_table ? escape_for_cell(text) : std::string(text);
    if (!c.selection.empty()) return replace_range(c, c.selection, inserted);
    if (inserted.empty()) return {};
    size_t at = c.caret_source;
    if (!c.doc.plain && block) {
        const bool in_block = c.caret >= block->text_begin && c.caret <= block->text_end;
        const Span *left = span_before(c.doc, c.caret), *right = span_after(c.doc, c.caret);
        // A space at the edge of styled text belongs outside: "**bold **" would not be bold.
        if (block->kind != BlockKind::Code && inserted == " " && in_block) {
            if (is_styled(left) && left->end == c.caret && left->begin < c.caret && !(right && right != left && right->style == left->style)) at = std::max(at, after_markers(c.source, at));
            else if (is_styled(right) && right->begin == c.caret) at = before_markers(c.source, at);
        }
        const bool empty_code = block->kind == BlockKind::Code && block->text_begin == block->text_end && in_block;
        if (empty_code && line_at(c.source, at).substr(parse_line_prefix(line_at(c.source, at)).container).starts_with(kFence)) {
            Edited e = replace(c.source, at, at, inserted + "\n");
            e.caret--;
            return e;
        }
    }
    return replace(c.source, at, at, inserted);
}

EditResult insert_line_break(const EditContext &c) {
    const Block *block = block_ptr(c.doc, c.caret);
    if (c.doc.plain || !block || !can_merge(*block) || block->kind == BlockKind::Heading) return insert_paragraph(c);
    const std::string_view line = line_at(c.source, c.caret_source);
    const LinePrefix p = parse_line_prefix(line);
    std::string prefix(line.substr(0, p.container));
    prefix.append(p.task_end - p.container, ' ');
    return insert_text(c, "\\\n" + prefix);
}

EditResult insert_paragraph(const EditContext &c) {
    if (!c.selection.empty()) { // the caller parses the result and splits it next
        return erase_range(c, c.selection);
    }
    const size_t at = c.caret_source, start = line_start(c.source, at), end = line_end(c.source, at);
    const std::string_view line = c.source.substr(start, end - start);
    const std::string indent(line.substr(0, std::min(line.find_first_not_of(" \t"), at - start)));
    if (c.doc.plain) return replace(c.source, at, at, "\n" + indent);

    const Block *block = block_ptr(c.doc, c.caret);
    const bool in_block = block && c.caret >= block->text_begin && c.caret <= block->text_end;
    if (in_block && (block->kind == BlockKind::Table || block->html)) return replace(c.source, at, at, "<br>");
    const LinePrefix here = parse_line_prefix(line);
    if (in_block && block->kind == BlockKind::Code) {
        const size_t code_indent = std::min(line.find_first_not_of(" \t", here.container), at - start);
        return insert_text(c, "\n" + std::string(line.substr(0, std::max(here.container, std::min(code_indent, line.size())))));
    }
    const std::string_view typed = line.substr(std::min(here.content, line.size()));
    const std::string container(line.substr(0, here.container));
    if (at == end && typed.starts_with(kFence) && !typed.substr(kFence.size()).contains('`')) {
        const std::string inner = std::string(line.substr(0, here.container)) + std::string(here.task_end - here.container, ' ');
        Edited e = replace(c.source, at, at, "\n" + inner + "\n" + inner + std::string(kFence));
        e.caret = at + 1 + inner.size();
        return e;
    }

    // The first line of the block tells whether this is a list item.
    const auto first = in_block ? source_after(c.doc, block->text_begin) : std::optional<size_t>{};
    const std::string_view first_line = first && *first <= at ? line_at(c.source, *first) : line;
    const LinePrefix p = parse_line_prefix(first_line);
    const bool empty = is_blank(typed) && here.content > 0;
    if (empty && (here.has_list() || here.heading || line.substr(0, here.container).contains('>'))) return strip_prefix(c.source, at);

    std::string separator;
    if (p.has_list()) {
        const std::string_view marker = first_line.substr(p.container, p.list_end - p.container);
        std::string next = p.bullet == '.' || p.bullet == ')' ? std::to_string(p.number + 1) + p.bullet + " " : std::string(marker);
        if (!next.ends_with(' ')) next += ' ';
        separator = "\n" + std::string(first_line.substr(0, p.container)) + next + (p.has_task() ? "[ ] " : "");
    } else {
        const size_t quote = container.find_last_of('>');
        separator = "\n" + (quote == container.npos ? "" : container.substr(0, quote + 1)) + "\n" + container;
    }

    // Styled text that is split needs its markers closed before the break and reopened after it.
    const Span *left = span_before(c.doc, c.caret), *right = span_after(c.doc, c.caret);
    if (!in_block || c.caret == block->text_end) {
        const size_t outside = in_block && is_styled(left) ? after_markers(c.source, at) : at;
        return replace(c.source, outside, outside, separator);
    }
    if (is_styled(right) && right->begin == c.caret && left != right && !(left && left->end == c.caret && left->style == right->style && left->begin < c.caret)) {
        const size_t outside = before_markers(c.source, source_after(c.doc, c.caret).value_or(at));
        return replace(c.source, outside, outside, separator);
    }
    if (left && left == right && left->style && left->link == kNoLink) {
        const std::string reopened = markers(left->style, false);
        Edited e = replace(c.source, at, at, markers(left->style, true) + separator + reopened);
        return e;
    }
    size_t outside = at;
    if (is_styled(left)) outside = after_markers(c.source, at);
    size_t next = outside; // a new paragraph must not start with a space
    while (next < c.source.size() && c.source[next] == ' ') next++;
    return replace(c.source, outside, next, separator);
}

EditResult erase_backward(const EditContext &c) {
    if (!c.selection.empty()) return erase_range(c, c.selection);
    const Document &doc = c.doc;
    if (doc.plain) return c.caret == 0 ? EditResult{} : replace(c.source, previous_cluster(doc.text, c.caret), c.caret, "");
    if (doc.blocks.empty()) return {};
    const size_t index = block_at(doc, c.caret);
    const Block &block = doc.blocks[index];
    const uint32_t start = block.kind == BlockKind::Table ? doc.spans[doc.cells[cell_at(doc, c.caret).value_or(block.first)].first_span].begin : block.text_begin;
    if (c.caret > start) return erase_range(c, {(uint32_t)previous_cluster(doc.text, c.caret), c.caret});
    if (block.kind == BlockKind::Table) return {};

    const std::string_view line = line_at(c.source, c.caret_source);
    const LinePrefix p = parse_line_prefix(line);
    if (block.kind == BlockKind::Code) {
        if (block.text_begin != block.text_end) return {};
        const size_t here = line_start(c.source, c.caret_source), open = here ? line_start(c.source, here - 1) : 0;
        size_t close = line_end(c.source, here);
        if (!line.substr(p.container).starts_with(kFence) && close < c.source.size()) close = line_end(c.source, close + 1);
        return Edited{apply(c.source, {{open, close, {}}}), open};
    }
    if (p.content > 0 && (p.has_list() || p.heading || line.substr(0, p.container).contains('>'))) return strip_prefix(c.source, c.caret_source);
    if (index == 0) return {};
    const Block &previous = doc.blocks[index - 1];
    if (can_merge(previous) && can_merge(block)) return join_patches(c, previous, block, {}, {});

    const size_t here = line_start(c.source, c.caret_source);
    size_t above = here;
    while (above > 0 && is_blank(line_at(c.source, above - 1))) above = line_start(c.source, above - 1);
    if (above == 0) return {};
    if (previous.kind == BlockKind::Rule || previous.kind == BlockKind::Image) { // delete the picture or line above
        const size_t victim = line_start(c.source, above - 1);
        return Edited{apply(c.source, {{victim, here, {}}}), c.caret_source - (here - victim)};
    }
    const auto target = source_before(doc, previous.kind == BlockKind::Table ? doc.spans[doc.cells[previous.last - 1].last_span - 1].end : previous.text_end);
    if (!target) return {};
    if (block.text_begin != block.text_end) return Edited{std::string(c.source), *target};
    return Edited{apply(c.source, {{above - 1, line_end(c.source, here), {}}}), *target};
}

EditResult erase_forward(const EditContext &c) {
    if (!c.selection.empty()) return erase_range(c, c.selection);
    const Document &doc = c.doc;
    if (doc.plain) return c.caret >= doc.text.size() ? EditResult{} : replace(c.source, c.caret, next_cluster(doc.text, c.caret), "");
    if (doc.blocks.empty()) return {};
    const size_t index = block_at(doc, c.caret);
    const Block &block = doc.blocks[index];
    const uint32_t end = block.kind == BlockKind::Table ? doc.spans[doc.cells[cell_at(doc, c.caret).value_or(block.first)].last_span - 1].end : block.text_end;
    if (c.caret < end) return erase_range(c, {c.caret, (uint32_t)next_cluster(doc.text, c.caret)});
    if (index + 1 >= doc.blocks.size() || !can_merge(block) || !can_merge(doc.blocks[index + 1])) return {};
    auto joined = join_patches(c, block, doc.blocks[index + 1], {}, {});
    if (joined) joined->caret = c.caret_source;
    return joined;
}

// ---- Styles ----

uint16_t common_style(const Document &doc, TextRange range) {
    uint16_t style = kBold | kItalic | kStrike | kCode;
    bool any = false;
    for (const Span &s : doc.spans) {
        const uint32_t begin = std::max(s.begin, range.begin), end = std::min(s.end, range.end);
        if (begin >= end || is_blank(doc.slice(begin, end))) continue;
        style &= s.style;
        any = true;
    }
    return any ? style : 0;
}

bool can_style(const Document &doc, TextRange range) {
    if (doc.plain || doc.blocks.empty()) return false;
    for (size_t i = block_at(doc, range.begin); i < doc.blocks.size() && doc.blocks[i].text_begin <= range.end; i++) if (can_merge(doc.blocks[i]) || doc.blocks[i].kind == BlockKind::Table) return true;
    return false;
}

TextRange word_at(const Document &doc, uint32_t text) {
    TextRange range{text, text};
    const auto is_word = [&](uint32_t at) { const char ch = doc.text[at]; return (unsigned char)ch >= 0x80 || isalnum((unsigned char)ch) || ch == '_'; };
    while (range.begin > 0 && is_word(range.begin - 1)) range.begin--;
    while (range.end < doc.text.size() && is_word(range.end)) range.end++;
    return range;
}

// ---- Links ----

std::optional<LinkSource> link_in(const Document &doc, std::string_view source, TextRange range) {
    const auto touches = [&](const Span &s) { return s.link != kNoLink && (range.empty() ? s.begin <= range.begin && s.end >= range.begin : s.begin < range.end && s.end > range.begin); };
    const auto found = std::ranges::find_if(doc.spans, touches);
    if (found == doc.spans.end() || doc.plain || doc.blocks[block_at(doc, found->begin)].html) return {};
    auto first = found, last = found;
    while (first != doc.spans.begin() && (first - 1)->link == found->link) --first;
    while (last + 1 != doc.spans.end() && (last + 1)->link == found->link) ++last;
    const auto inner_begin = source_after(doc, first->begin), inner_end = source_before(doc, last->end);
    if (!inner_begin || !inner_end) return {};

    using Form = LinkSource::Form;
    const std::string &address = doc.links[found->link];
    LinkSource out{.text = {first->begin, last->end}, .text_begin = *inner_begin, .text_end = *inner_end, .address = address};
    while (out.text_begin > 0 && kStyleMarkers.contains(source[out.text_begin - 1])) out.text_begin--;
    while (out.text_end < source.size() && kStyleMarkers.contains(source[out.text_end])) out.text_end++;
    const auto before = source.substr(0, out.text_begin), after = source.substr(out.text_end);
    if (address.starts_with(kWikiScheme)) {
        out.form = Form::Wiki;
        out.address = address.substr(kWikiScheme.size());
        out.begin = before.rfind("[[");
        if (out.begin == before.npos || !after.starts_with("]]")) return {};
        out.end = out.text_end + 2;
        out.address_begin = out.begin + 2;
        out.address_end = before.ends_with("\\|") ? out.text_begin - 2 : before.ends_with('|') ? out.text_begin - 1 : out.text_end; // "\|" in tables
        return out;
    }
    const std::string_view tail = link_tail(source, out.text_end), shown = doc.slice(out.text.begin, out.text.end);
    if (before.ends_with('[') && tail.size() > 1) {
        out.form = tail[1] == '(' ? Form::Inline : Form::Reference;
        out.begin = out.text_begin - 1;
        out.end = out.text_end + tail.size();
        if (out.form == Form::Reference) return out;
        size_t at = out.text_end + 2;
        const size_t close = out.end - 1;
        while (at < close && (source[at] == ' ' || source[at] == '\n')) at++;
        out.address_begin = at;
        if (at < close && source[at] == '<') at = std::min(source.find('>', at) + 1, close);
        else for (int depth = 0; at < close && source[at] != ' ' && source[at] != '\n'; at++) { if (source[at] == '\\' && at + 1 < close) at++; depth += (source[at] == '(') - (source[at] == ')'); }
        out.address_end = at;
        return out;
    }
    if (address.ends_with(shown)) { // written out
        out.form = before.ends_with('<') && after.starts_with('>') ? Form::Angle : Form::Bare;
        out.begin = *inner_begin - (out.form == Form::Angle);
        out.end = *inner_end + (out.form == Form::Angle);
        out.text_begin = *inner_begin;
        out.text_end = *inner_end;
        return out;
    }
    if (!before.ends_with('[') || !after.starts_with(']')) return {};
    out.form = Form::Reference;
    out.begin = out.text_begin - 1;
    out.end = out.text_end + 1;
    return out;
}

namespace {

// The paragraph, heading or table cell that holds all of `range`.
std::optional<TextRange> unit_of(const Document &doc, TextRange range) {
    if (doc.plain || doc.blocks.empty()) return {};
    const size_t index = block_at(doc, range.begin);
    const Block &b = doc.blocks[index];
    if (index != block_at(doc, range.end)) return {};
    if (can_merge(b)) return TextRange{b.text_begin, b.text_end};
    const auto cell = cell_at(doc, range.begin);
    if (!cell || cell != cell_at(doc, range.end) || doc.cells[*cell].last_span == doc.cells[*cell].first_span) return {};
    return TextRange{doc.spans[doc.cells[*cell].first_span].begin, doc.spans[doc.cells[*cell].last_span - 1].end};
}

EditResult change_link(const EditContext &c, const LinkSource &link, std::string_view address, bool in_cell) {
    using Form = LinkSource::Form;
    if (address == link.address) return {};
    const std::string tail = "](" + safe_address(address, in_cell) + ")";
    Patches patches;
    if (address.empty()) {
        if (!link.can_remove()) return {};
        patches = {{link.begin, link.text_begin, {}}, {link.text_end, link.end, {}}};
    } else if (link.form == Form::Wiki && !address.contains("://") && !address.starts_with("mailto:")) {
        if (address.find_first_of("[]|") != address.npos) return {};
        patches = {{link.address_begin, link.address_end, std::string(address)}};
    } else if (link.form == Form::Inline) patches = {{link.address_begin, link.address_end, safe_address(address, in_cell)}}; // keeps a title
    else patches = {{link.begin, link.text_begin, "["}, {link.text_end, link.end, tail}};
    return Edited{apply(c.source, patches), link.form == Form::Wiki ? link.begin : std::min(c.caret_source, link.text_begin)};
}

} // namespace

bool can_link(const Document &doc, TextRange range) { return unit_of(doc, range).has_value(); }

EditResult set_link(const EditContext &c, std::string_view address) {
    while (address.starts_with(' ')) address.remove_prefix(1);
    while (address.ends_with(' ')) address.remove_suffix(1);
    const bool in_cell = cell_at(c.doc, c.caret).has_value();
    if (const auto link = link_in(c.doc, c.source, c.selection)) return change_link(c, *link, address, in_cell);
    const TextRange range = c.selection.empty() ? word_at(c.doc, c.caret) : c.selection;
    const auto unit = unit_of(c.doc, range);
    if (!unit || address.empty()) return {};
    const std::string tail = "](" + safe_address(address, in_cell) + ")";
    if (range.empty()) { // nothing to turn into a link: the address stands for itself
        std::string text;
        for (const char ch : address) { if (std::string_view("\\[]*_`~<>|").contains(ch)) text += '\\'; text += ch; }
        return replace(c.source, c.caret_source, c.caret_source, "[" + text + tail);
    }
    Patches patches;
    if (!restyle_unit(c, *unit, range, 0, true, patches, tail)) return {};
    return Edited{apply(c.source, patches), c.caret_source};
}

// ---- Styles ----

EditResult toggle_style(const EditContext &c, Style style) {
    const Document &doc = c.doc;
    if (doc.plain || doc.blocks.empty()) return {};
    TextRange range = c.selection;
    if (range.empty()) range = word_at(doc, range.begin); // without a selection, the word at the caret
    if (range.empty()) return {};
    std::vector<TextRange> units;
    for (size_t i = block_at(doc, range.begin); i < doc.blocks.size() && doc.blocks[i].text_begin < range.end; i++) {
        const Block &b = doc.blocks[i];
        if (can_merge(b)) units.push_back({b.text_begin, b.text_end});
        for (uint32_t cell = b.first; b.kind == BlockKind::Table && cell < b.last; cell++)
            if (doc.cells[cell].last_span > doc.cells[cell].first_span) units.push_back({doc.spans[doc.cells[cell].first_span].begin, doc.spans[doc.cells[cell].last_span - 1].end});
    }
    bool all_have_it = true;
    for (const TextRange &u : units)
        for (const Span &s : doc.spans) if (s.begin < std::min(u.end, range.end) && s.end > std::max(u.begin, range.begin) && !(s.style & style)) all_have_it = is_blank(doc.slice(s.begin, s.end)) && all_have_it;
    Patches patches;
    for (const TextRange &u : units) if (u.begin < range.end && u.end > range.begin) restyle_unit(c, u, range, style, !all_have_it, patches);
    if (patches.empty()) return {};
    return Edited{apply(c.source, patches), c.caret_source};
}

EditResult toggle_block_style(const EditContext &c, BlockStyle style) {
    const Document &doc = c.doc;
    if (doc.plain) return {};
    constexpr std::string_view kMarkers[] = {"# ", "## ", "### ", "- ", "1. ", "- [ ] ", "> "};
    std::vector<size_t> lines{line_start(c.source, c.caret_source)};
    if (!c.selection.empty()) {
        lines.clear();
        for (size_t i = block_at(doc, c.selection.begin); i < doc.blocks.size() && doc.blocks[i].text_begin <= c.selection.end; i++)
            if (const auto at = source_after(doc, doc.blocks[i].text_begin); at && can_merge(doc.blocks[i])) lines.push_back(line_start(c.source, *at));
        lines.erase(std::ranges::unique(lines).begin(), lines.end());
    } else if (!doc.blocks.empty() && holds_structure(doc.blocks[block_at(doc, c.caret)]) && doc.blocks[block_at(doc, c.caret)].text_end >= c.caret) return {};
    if (lines.empty()) return {};
    if (style == BlockStyle::Code) {
        const size_t begin = lines.front(), end = line_end(c.source, std::max(c.caret_source, lines.back()));
        const size_t content = begin + parse_line_prefix(line_at(c.source, begin)).content;
        return Edited{apply(c.source, {{begin, content, "```\n"}, {end, end, "\n```"}}), std::max(c.caret_source, content) - (content - begin) + 4};
    }
    const auto has_style = [&](size_t at) {
        const std::string_view line = line_at(c.source, at);
        const LinePrefix p = parse_line_prefix(line);
        const bool ordered = p.bullet == '.' || p.bullet == ')';
        switch (style) {
            case BlockStyle::Bullet: return p.has_list() && !ordered && !p.has_task();
            case BlockStyle::Numbered: return ordered;
            case BlockStyle::Task: return p.has_task();
            case BlockStyle::Quote: return line.substr(0, p.container).contains('>');
            default: return p.heading == (int)style + 1;
        }
    };
    if (lines.size() == 1 && has_style(lines[0])) {
        Edited e = strip_prefix(c.source, lines[0]);
        const size_t content = lines[0] + parse_line_prefix(line_at(c.source, lines[0])).content;
        e.caret += c.caret_source > content ? c.caret_source - content : 0;
        return e;
    }
    Patches patches;
    size_t caret = c.caret_source;
    for (const size_t at : lines) {
        if (has_style(at)) continue;
        const LinePrefix p = parse_line_prefix(line_at(c.source, at));
        const size_t from = at + p.container, to = style == BlockStyle::Quote ? from : at + p.content;
        const std::string marker(kMarkers[(size_t)style]);
        if (c.caret_source >= from) caret = caret - (std::min(to, c.caret_source) - from) + marker.size();
        patches.push_back({from, to, marker});
    }
    if (patches.empty()) return {};
    return Edited{apply(c.source, patches), caret};
}

EditResult toggle_task(const EditContext &c, size_t block) {
    const auto at = source_after(c.doc, c.doc.blocks[block].text_begin);
    if (!at) return {};
    const size_t start = line_start(c.source, *at);
    const LinePrefix p = parse_line_prefix(line_at(c.source, start));
    if (!p.has_task()) return {};
    const size_t mark = start + p.list_end + 1;
    Edited e = replace(c.source, mark, mark + 1, c.source[mark] == ' ' ? "x" : " ");
    e.caret = c.caret_source;
    return e;
}

EditResult indent_item(const EditContext &c, bool outdent) {
    const size_t start = line_start(c.source, c.caret_source);
    const std::string_view line = line_at(c.source, start);
    const LinePrefix p = parse_line_prefix(line);
    if (!p.has_list() || c.doc.plain) return {};
    for (size_t above = start; above > 0;) { // nest under, or move level with, the nearest suitable item above
        above = line_start(c.source, above - 1);
        const LinePrefix q = parse_line_prefix(line_at(c.source, above));
        if (!q.has_list()) { if (outdent || is_blank(line_at(c.source, above))) continue; return {}; }
        if (outdent ? q.container >= p.container : q.container > p.container) continue;
        const size_t target = outdent ? q.container : q.list_end;
        if (!outdent && target <= p.container) return {};
        Edited e = target > p.container ? replace(c.source, start + p.container, start + p.container, std::string(target - p.container, ' '))
                                        : replace(c.source, start + target, start + p.container, "");
        e.caret = c.caret_source + target - p.container;
        return e;
    }
    return {};
}

// ---- Tables and rules ----

static Edited insert_block(const EditContext &c, std::string_view block, size_t caret_offset) {
    const size_t start = line_start(c.source, c.caret_source), end = line_end(c.source, c.caret_source);
    const bool replaces = is_blank(c.source.substr(start, end - start));
    const size_t at = replaces ? start : end;
    std::string before = replaces ? "" : "\n\n";
    if (replaces && start > 0 && !is_blank(line_at(c.source, start - 1))) before = "\n";
    const bool crowded = end + 1 < c.source.size() && !is_blank(line_at(c.source, end + 1));
    return {apply(c.source, {{at, end, before + std::string(block) + (crowded ? "\n" : "")}}), at + before.size() + caret_offset};
}

EditResult insert_table(const EditContext &c) {
    if (c.doc.plain) return {};
    if (const Block *b = block_ptr(c.doc, c.caret); b && holds_structure(*b) && c.caret <= b->text_end) return {};
    return insert_block(c, "| Column 1 | Column 2 |\n| --- | --- |\n|  |  |\n|  |  |", 2);
}

EditResult insert_rule(const EditContext &c) {
    if (c.doc.plain) return {};
    if (const Block *b = block_ptr(c.doc, c.caret); b && holds_structure(*b) && c.caret <= b->text_end) return {};
    constexpr std::string_view kRule = "---\n\n";
    return insert_block(c, kRule, kRule.size());
}

EditResult edit_table(const EditContext &c, TableEdit edit) {
    const auto index = cell_at(c.doc, c.caret);
    if (!index) return {};
    const Block &b = c.doc.blocks[block_at(c.doc, c.caret)];
    auto table = read_table(c, b);
    if (!table) return {};
    auto &rows = table->rows;
    size_t row = (*index - b.first) / b.columns, column = (*index - b.first) % b.columns; // rendered, without the delimiter row
    size_t line = row == 0 ? 0 : row + 1;
    if (line >= rows.size()) return {};
    const auto new_row = [&](size_t at) {
        Row added{.head = rows.back().head, .cells = std::vector<std::string>(b.columns, "  "), .tail = "|"};
        if (!added.head.ends_with('|')) added.head += '|';
        rows.insert(rows.begin() + (ptrdiff_t)at, std::move(added));
        line = at;
    };
    switch (edit) {
        case TableEdit::RowAbove: new_row(std::max<size_t>(line, 2)); break; // the header stays on top
        case TableEdit::RowBelow: new_row(std::max<size_t>(line + 1, 2)); break;
        case TableEdit::DeleteRow:
            if (line == 0) return {};
            rows.erase(rows.begin() + (ptrdiff_t)line);
            line = line < rows.size() ? line : rows.size() - 1;
            if (line == 1) line = 0;
            break;
        case TableEdit::ColumnLeft:
        case TableEdit::ColumnRight:
            column += edit == TableEdit::ColumnRight;
            for (size_t r = 0; r < rows.size(); r++) {
                while (rows[r].cells.size() < column) rows[r].cells.push_back("  ");
                rows[r].cells.insert(rows[r].cells.begin() + (ptrdiff_t)column, r == 1 ? " --- " : "  ");
            }
            break;
        case TableEdit::DeleteColumn:
            if (b.columns < 2) return {};
            for (Row &r : rows) if (column < r.cells.size()) r.cells.erase(r.cells.begin() + (ptrdiff_t)column);
            column = column ? column - 1 : 0;
            break;
        case TableEdit::AlignLeft:
        case TableEdit::AlignCenter:
        case TableEdit::AlignRight:
            if (column < rows[1].cells.size()) rows[1].cells[column] = edit == TableEdit::AlignLeft ? " :--- " : edit == TableEdit::AlignCenter ? " :---: " : " ---: ";
            break;
    }
    std::string text;
    size_t caret = 0;
    for (size_t r = 0; r < rows.size(); r++) {
        if (r == line) {
            caret = text.size() + rows[r].head.size();
            for (size_t i = 0; i < column && i < rows[r].cells.size(); i++) caret += rows[r].cells[i].size() + 1;
            if (column < rows[r].cells.size() && rows[r].cells[column].starts_with(' ')) caret++;
        }
        text += join_row(rows[r]) + (r + 1 < rows.size() ? "\n" : "");
    }
    return Edited{apply(c.source, {{table->begin, table->end, text}}), table->begin + caret};
}
