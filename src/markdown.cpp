// Turns MD4C callbacks into the flat Document arrays and records where in the source each piece came from.
// Raw HTML is reduced to its text, line breaks and images.
#include "document.h"
#include "paths.h"
#include "highlight.h"
#include "images.h"
#include "line_prefix.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <charconv>
#include <filesystem>
#include <utility>

extern "C" {
#include "../third_party/md4c/md4c.h"
}

namespace {

constexpr uint8_t kMaxDepth = 12;
constexpr std::string_view kCaretMarker = "\u2060"; // invisible, counts as text for Markdown, and is dropped from the result

std::string_view decode_named_entity(std::string_view name) {
    constexpr std::pair<std::string_view, std::string_view> kEntities[] = {
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", "\u00A0"}, {"copy", "©"}, {"reg", "®"}, {"trade", "™"},
        {"hellip", "…"}, {"mdash", "—"}, {"ndash", "–"}, {"larr", "←"}, {"rarr", "→"}, {"uarr", "↑"}, {"darr", "↓"}, {"times", "×"}, {"middot", "·"},
        {"bull", "•"}, {"laquo", "«"}, {"raquo", "»"}, {"deg", "°"}, {"plusmn", "±"}, {"euro", "€"}, {"auml", "ä"}, {"ouml", "ö"}, {"uuml", "ü"}, {"szlig", "ß"}};
    for (const auto &[key, value] : kEntities) if (key == name) return value;
    return {};
}

std::string decode_entity(std::string_view entity) { // "&...;"
    if (entity.size() < 3) return std::string(entity);
    std::string_view body = entity.substr(1, entity.size() - 2);
    if (body[0] != '#') {
        const auto value = decode_named_entity(body);
        return std::string(value.empty() ? entity : value);
    }
    body.remove_prefix(1);
    const bool hex = !body.empty() && (body[0] == 'x' || body[0] == 'X');
    if (hex) body.remove_prefix(1);
    uint32_t cp = 0;
    std::from_chars(body.data(), body.data() + body.size(), cp, hex ? 16 : 10);
    std::string out;
    append_utf8(out, cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000) ? 0xFFFD : (char32_t)cp);
    return out;
}

std::string attribute_text(const MD_ATTRIBUTE &a) {
    std::string out;
    for (int i = 0; a.text && a.substr_offsets[i] < a.size; i++) {
        const std::string_view part(a.text + a.substr_offsets[i], a.substr_offsets[i + 1] - a.substr_offsets[i]);
        out += a.substr_types[i] == MD_TEXT_ENTITY ? decode_entity(part) : std::string(part);
    }
    return out;
}

std::string percent_decode(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        int value = 0;
        if (s[i] == '%' && i + 2 < s.size() && std::from_chars(&s[i + 1], &s[i + 1] + 2, value, 16).ptr == &s[i + 1] + 2) { out += (char)value; i += 2; }
        else out += s[i];
    }
    return out;
}

std::string html_attribute(std::string_view tag, std::string_view name) {
    for (size_t at = tag.find(name); at != tag.npos; at = tag.find(name, at + 1)) {
        const size_t open = at + name.size() + 1;
        if (at == 0 || tag[at - 1] != ' ' || open >= tag.size() || tag[open - 1] != '=') continue;
        const char quote = tag[open];
        if (quote != '"' && quote != '\'') continue;
        return std::string(tag.substr(open + 1, tag.find(quote, open + 1) - open - 1));
    }
    return {};
}

int html_length(std::string_view tag, std::string_view name) { // 0 if missing or relative, such as "50%"
    constexpr int kMaxLength = 16384;
    const std::string value = html_attribute(tag, name);
    int length = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), length);
    const std::string_view unit(end, (size_t)(value.data() + value.size() - end));
    return error == std::errc{} && (unit.empty() || unit == "px") ? std::clamp(length, 0, kMaxLength) : 0;
}

class Builder {
public:
    // `marker` is the offset of kCaretMarker inside `source`, or npos.
    Builder(Document &doc, const std::string &base_dir, std::string_view source, const ParseOptions &options, size_t marker)
        : doc_(doc), base_dir_(base_dir), source_(source), marker_(marker), open_formula_(options.open_formula), editable_(options.editable) {}

    void front_matter(std::string_view yaml) {
        begin_block(BlockKind::Code);
        language_ = "yaml";
        append(yaml, yaml);
        finish_code();
    }

    void enter_block(MD_BLOCKTYPE type, void *detail) {
        switch (type) {
            case MD_BLOCK_QUOTE: end_block(); quote_depth_++; break;
            case MD_BLOCK_UL: end_block(); lists_.push_back({.tight = static_cast<MD_BLOCK_UL_DETAIL *>(detail)->is_tight != 0}); break;
            case MD_BLOCK_OL: {
                const auto *ol = static_cast<MD_BLOCK_OL_DETAIL *>(detail);
                end_block();
                lists_.push_back({.ordered = true, .tight = ol->is_tight != 0, .number = ol->start});
                break;
            }
            case MD_BLOCK_LI: {
                const auto *li = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
                end_block();
                item_pending_ = true;
                task_ = !li->is_task ? Task::None : li->task_mark == ' ' ? Task::Open : Task::Done;
                break;
            }
            case MD_BLOCK_HR: begin_block(BlockKind::Rule); end_block(); break;
            case MD_BLOCK_H:
                begin_block(BlockKind::Heading);
                doc_.blocks.back().level = (uint8_t)static_cast<MD_BLOCK_H_DETAIL *>(detail)->level;
                break;
            case MD_BLOCK_CODE:
                begin_block(BlockKind::Code);
                language_ = attribute_text(static_cast<MD_BLOCK_CODE_DETAIL *>(detail)->lang);
                if (static_cast<MD_BLOCK_CODE_DETAIL *>(detail)->fence_char) skip_to_fence_content();
                break;
            case MD_BLOCK_HTML: end_block(); html_ = {}; break;
            case MD_BLOCK_P: end_block(); break; // opened by its first text
            case MD_BLOCK_TABLE:
                begin_block(BlockKind::Table);
                doc_.blocks.back().columns = static_cast<MD_BLOCK_TABLE_DETAIL *>(detail)->col_count;
                table_cell_ = 0;
                break;
            case MD_BLOCK_TH:
            case MD_BLOCK_TD: {
                const auto align = static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align;
                doc_.cells.push_back({.first_span = span_count(), .align = align == MD_ALIGN_CENTER ? Align::Center : align == MD_ALIGN_RIGHT ? Align::Right : Align::Left, .header = type == MD_BLOCK_TH});
                break;
            }
            default: break;
        }
    }

    void leave_block(MD_BLOCKTYPE type) {
        switch (type) {
            case MD_BLOCK_QUOTE: end_block(); quote_depth_--; break;
            case MD_BLOCK_UL:
            case MD_BLOCK_OL: end_block(); lists_.pop_back(); item_pending_ = false; break;
            case MD_BLOCK_LI: if (item_pending_) empty_item(); end_block(); break;
            case MD_BLOCK_H:
            case MD_BLOCK_P:
            case MD_BLOCK_TABLE: end_block(); break;
            case MD_BLOCK_CODE: finish_code(); break;
            case MD_BLOCK_HTML: from_html_ = true; html(html_); end_block(); from_html_ = false; break;
            case MD_BLOCK_TH:
            case MD_BLOCK_TD: finish_cell(); break;
            case MD_BLOCK_TR: doc_.text += '\n'; break;
            default: break;
        }
    }

    void enter_span(MD_SPANTYPE type, void *detail) {
        switch (type) {
            case MD_SPAN_STRONG: bold_++; break;
            case MD_SPAN_EM: italic_++; break;
            case MD_SPAN_CODE: code_++; break;
            case MD_SPAN_DEL: strike_++; break;
            case MD_SPAN_LATEXMATH:
            case MD_SPAN_LATEXMATH_DISPLAY: math_ = {}; break;
            case MD_SPAN_A: link_ = add_link(attribute_text(static_cast<MD_SPAN_A_DETAIL *>(detail)->href)); break;
            case MD_SPAN_WIKILINK: {
                std::string target = attribute_text(static_cast<MD_SPAN_WIKILINK_DETAIL *>(detail)->target);
                const size_t bar = target.find('|'); // MD4C leaves "[[file\|label]]", the form for tables, in one piece
                wiki_target_shown_ = bar != target.npos;
                target.resize(std::min(bar, target.size()));
                if (target.ends_with('\\')) target.pop_back();
                link_ = add_link(std::string(kWikiScheme) + target);
                break;
            }
            case MD_SPAN_IMG:
                if (image_depth_++ == 0) {
                    const std::string address = attribute_text(static_cast<MD_SPAN_IMG_DETAIL *>(detail)->src);
                    const std::string_view origin = image_source(address);
                    if (!origin.empty()) image_end_ = offset_of(origin) + origin.size();
                    image_shown_ = image(address, origin);
                }
                break;
            default: break;
        }
    }

    void leave_span(MD_SPANTYPE type) {
        switch (type) {
            case MD_SPAN_STRONG: bold_--; break;
            case MD_SPAN_EM: italic_--; break;
            case MD_SPAN_CODE: code_--; break;
            case MD_SPAN_DEL: strike_--; break;
            case MD_SPAN_LATEXMATH: formula(1); break;
            case MD_SPAN_LATEXMATH_DISPLAY: formula(2); break;
            case MD_SPAN_A:
            case MD_SPAN_WIKILINK: link_ = kNoLink; wiki_target_shown_ = false; break;
            case MD_SPAN_IMG:
                if (--image_depth_ > 0) break;
                image_shown_ = false;
                last_source_ = std::max(last_source_, std::exchange(image_end_, 0));
                break;
            default: break;
        }
    }

    void text(MD_TEXTTYPE type, std::string_view s) {
        if (image_shown_) return; // alt text of an image that is shown
        if (wiki_target_shown_) { // only the label counts
            const size_t bar = s.find('|');
            if (bar == s.npos) return;
            wiki_target_shown_ = false;
            s.remove_prefix(bar + 1);
            if (s.empty()) return;
        }
        switch (type) {
            case MD_TEXT_NULLCHAR: append("\uFFFD", {}); break;
            case MD_TEXT_BR: append("\n", line_break(true)); break;
            case MD_TEXT_SOFTBR: append(" ", line_break(false)); break;
            case MD_TEXT_ENTITY: append(decode_entity(s), s); break;
            case MD_TEXT_HTML: if (open_) html(s); else extend_html(s); break;
            case MD_TEXT_LATEXMATH: if (in_source(s)) math_ = math_.empty() ? s : source_.substr(offset_of(math_), offset_of(s) + s.size() - offset_of(math_)); break;
            case MD_TEXT_CODE: append(s, in_source(s) ? s : s == "\n" ? next_newline() : code_ && s == " " ? line_break(false) : std::string_view{}); break;
            default: append(s, s); break;
        }
    }

private:
    struct List { bool ordered = false, tight = false; unsigned number = 0; bool first = true; };

    uint32_t span_count() const { return (uint32_t)doc_.spans.size(); }
    uint32_t text_size() const { return (uint32_t)doc_.text.size(); }

    void begin_block(BlockKind kind) {
        end_block();
        Block b{.kind = kind, .list_depth = (uint8_t)std::min<size_t>(lists_.size(), kMaxDepth), .quote_depth = std::min(quote_depth_, kMaxDepth)};
        if (item_pending_ && !lists_.empty()) {
            List &list = lists_.back();
            b.task = task_;
            b.tight = list.tight && (!list.first || lists_.size() > 1);
            b.marker_begin = text_size();
            doc_.text += list.ordered ? std::to_string(list.number++) + ". " : lists_.size() % 2 ? "• " : "◦ ";
            b.marker_end = text_size() - 1;
            list.first = false;
            item_pending_ = false;
        }
        b.text_begin = text_size();
        b.html = from_html_;
        b.first = kind == BlockKind::Table ? (uint32_t)doc_.cells.size() : span_count();
        doc_.blocks.push_back(b);
        open_ = true;
    }

    void end_block() {
        if (!open_) return;
        Block &b = doc_.blocks.back();
        if (b.kind == BlockKind::Paragraph) separate_picture(b);
        const bool holds_text = b.kind == BlockKind::Paragraph || b.kind == BlockKind::Heading || b.kind == BlockKind::Code;
        if (holds_text && b.first == span_count()) doc_.spans.push_back({text_size(), text_size(), (uint16_t)(b.kind == BlockKind::Code ? kCode : 0)});
        b.text_end = text_size();
        if (b.kind != BlockKind::Image) b.last = b.kind == BlockKind::Table ? (uint32_t)doc_.cells.size() : span_count();
        doc_.text += '\n';
        open_ = false;
    }

    // A picture that is alone in its paragraph becomes a block, which is centered and has no text.
    void separate_picture(Block &b) {
        uint16_t image = kNoImage;
        for (uint32_t i = b.first; i < span_count(); i++) {
            const Span &s = doc_.spans[i];
            const bool blank = from_html_ && doc_.slice(s.begin, s.end).find_first_not_of(" \n") == std::string_view::npos;
            if (s.image == kNoImage ? !blank : image != kNoImage) return;
            if (s.image != kNoImage) image = s.image;
        }
        if (image == kNoImage) return;
        doc_.spans.resize(b.first);
        doc_.text.resize(b.text_begin);
        while (!doc_.map.empty() && doc_.map.back().text >= b.text_begin) doc_.map.pop_back();
        b.kind = BlockKind::Image;
        b.first = image;
    }

    void finish_code() {
        if (!open_) return;
        const uint32_t begin = doc_.blocks.back().text_begin;
        if (text_size() > begin && doc_.text.back() == '\n') {
            doc_.text.pop_back();
            while (!doc_.map.empty() && !doc_.map.back().length && doc_.map.back().text > begin) doc_.map.pop_back(); // the caret marker
            if (editable_ && !doc_.map.empty() && doc_.map.back().length && doc_.map.back().text + doc_.map.back().length > text_size()) { // the caret can still stand before that line break
                SourceSegment &last = doc_.map.back();
                last.length--;
                last.source_length = last.length ? last.source_length - 1 : 0;
            }
        } else if (text_size() == begin) add_segment(0, last_source_, 0);
        highlight_code(doc_, begin, text_size(), language_);
        end_block();
    }

    // ---- Source positions, as offsets into source_ including the caret marker ----

    bool in_source(std::string_view s) const { return s.data() >= source_.data() && s.data() + s.size() <= source_.data() + source_.size(); }
    size_t offset_of(std::string_view s) const { return (size_t)(s.data() - source_.data()); }
    bool has_marker(size_t begin, size_t length) const { return marker_ != source_.npos && marker_ >= begin && marker_ + kCaretMarker.size() <= begin + length; }

    std::string_view next_newline() const {
        const size_t at = source_.find('\n', last_source_);
        return at == source_.npos ? std::string_view{} : source_.substr(at, 1);
    }

    // A line break inside a paragraph, together with the quote marks and indentation of the next line.
    std::string_view line_break(bool hard) const {
        size_t begin = source_.find('\n', last_source_);
        if (begin == source_.npos) return {};
        size_t end = begin + 1;
        while (end < source_.size() && (source_[end] == ' ' || source_[end] == '\t' || source_[end] == '>')) end++;
        while (hard && begin > last_source_ && (source_[begin - 1] == ' ' || source_[begin - 1] == '\\')) begin--;
        return source_.substr(begin, end - begin);
    }

    void skip_to_fence_content() {
        for (size_t at = line_start(source_, last_source_); at < source_.size();) {
            const size_t end = line_end(source_, at);
            const std::string_view line = source_.substr(at, end - at);
            const std::string_view content = line.substr(parse_line_prefix(line).content);
            if (content.starts_with("```") || content.starts_with("~~~")) { last_source_ = std::min(end + 1, source_.size()); return; }
            at = end + 1;
        }
    }

    // MD4C reports nothing for "- ", so look for the next line that is only a list marker.
    void empty_item() {
        begin_block(BlockKind::Paragraph);
        for (size_t at = line_start(source_, last_source_); editable_ && at < source_.size();) {
            const size_t end = line_end(source_, at);
            const std::string_view line = source_.substr(at, end - at);
            const LinePrefix prefix = parse_line_prefix(line);
            if (prefix.has_list() && prefix.content == line.size() && end > last_source_) { add_segment(0, end, 0); last_source_ = end; return; }
            at = end + 1;
        }
    }

    // Empty cells are found by counting column separators from the previous cell.
    void finish_cell() {
        Cell &cell = doc_.cells.back();
        const Block &table = doc_.blocks.back();
        const uint32_t column = table_cell_ % table.columns, row = table_cell_ / table.columns;
        table_cell_++;
        if (cell.first_span == span_count()) {
            doc_.spans.push_back({text_size(), text_size()});
            const bool located = !doc_.map.empty() && doc_.map.back().text == text_size(); // by the caret marker
            if (editable_ && !located) locate_empty_cell(row, column);
        }
        cell.last_span = span_count();
        doc_.text += '\t';
    }

    void locate_empty_cell(uint32_t row, uint32_t column) {
        size_t at = last_source_;
        if (column == 0) {
            for (uint32_t lines = row == 1 ? 2 : row == 0 ? 0 : 1; lines > 0; lines--) at = std::min(line_end(source_, at) + 1, source_.size());
            at += parse_line_prefix(line_at(source_, at)).container;
            if (row == 0) at = std::min(source_.find('|', last_source_), source_.size());
            if (at < source_.size() && source_[at] == '|') at++;
        } else {
            while (at < source_.size() && source_[at] != '\n' && source_[at] != '|') at += source_[at] == '\\' ? 2 : 1;
            if (at >= source_.size() || source_[at] == '\n') return; // the row is shorter than the header
            at++;
        }
        if (at + 1 < source_.size() && source_[at] == ' ') at++;
        add_segment(0, at, 0);
        last_source_ = at;
    }

    size_t file_offset(size_t at) const { return marker_ != source_.npos && at > marker_ ? at - kCaretMarker.size() : at; }

    void add_segment(size_t length, size_t source, size_t source_length, bool stand_in = false) {
        if (!editable_) return;
        const SourceSegment next{(uint32_t)(text_size() - length), (uint32_t)file_offset(source), (uint32_t)length, (uint32_t)source_length, stand_in};
        // Places for empty items and cells are inferred; real text proves a wrong guess.
        while (next.length && !doc_.map.empty() && !doc_.map.back().length && doc_.map.back().source > next.source) doc_.map.pop_back();
        if (!doc_.map.empty()) {
            SourceSegment &last = doc_.map.back();
            if (next.source < last.source) return;
            if (last.verbatim() && next.verbatim() && last.text + last.length == next.text && last.source + last.source_length == next.source) {
                last.length += next.length;
                last.source_length += next.source_length;
                return;
            }
        }
        doc_.map.push_back(next);
    }

    // Adds text to the open block. `origin` is the source it stands for; empty if there is none.
    void append(std::string_view s, std::string_view origin) {
        if (!open_) begin_block(BlockKind::Paragraph);
        const bool known = origin.data() && in_source(origin);
        const size_t source = known ? offset_of(origin) : last_source_;
        if (known && has_marker(source, origin.size()) && s.data() == origin.data()) {
            const size_t before = marker_ - source, after = before + kCaretMarker.size();
            append_piece(s.substr(0, before), source, before);
            append_piece({}, marker_, 0);
            append_piece(s.substr(after), marker_ + kCaretMarker.size(), s.size() - after);
        } else append_piece(s, source, known ? origin.size() : 0);
        if (known) last_source_ = source + origin.size();
    }

    // The formula just read, in `source_` and with its dollar signs. MD4C leaves out line breaks at the ends, and says nothing about an empty one.
    std::string_view formula_source(size_t delimiter) const {
        const std::string_view signs = std::string_view("$$").substr(0, delimiter);
        const size_t begin = math_.empty() ? source_.find(signs, last_source_) : source_.rfind(signs, offset_of(math_) - 1);
        const size_t end = begin == source_.npos ? begin : source_.find(signs, math_.empty() ? begin + delimiter : offset_of(math_) + math_.size());
        return end == source_.npos ? std::string_view{} : source_.substr(begin, end + delimiter - begin);
    }

    // A formula stands in the text as one character. What cannot be set stays as it was typed.
    void formula(size_t delimiter) { // the number of dollar signs on each side
        const bool empty = math_.empty();
        const std::string_view whole = formula_source(delimiter);
        if (whole.empty()) return append(delimiter == 1 ? "$$" : "$$$$", {});
        const size_t begin = offset_of(whole);
        std::string latex(whole.substr(delimiter, whole.size() - 2 * delimiter));
        for (size_t at = latex.find("\n"); at != latex.npos; at = latex.find("\n", at + 1)) latex.erase(at + 1, parse_line_prefix(std::string_view(latex).substr(at + 1)).container); // quote marks
        const bool display = delimiter == 2, spaced = !display && (latex.starts_with(' ') || latex.ends_with(' ')); // "5 $ or 6 $" is about money
        const size_t file_begin = file_offset(begin), file_end = file_offset(begin + whole.size());
        const bool marked = has_marker(begin, whole.size()), open = marked || (open_formula_ != kNoCaret && open_formula_ >= file_begin && open_formula_ <= file_end);
        auto set = empty || spaced || open || doc_.formulas.size() >= kNoFormula ? std::nullopt : set_math(latex, display);
        if (!set) {
            if (!open_) begin_block(BlockKind::Paragraph);
            const uint32_t text_begin = text_size();
            for (size_t at = 0; at < whole.size();) {
                const size_t end = std::min(whole.find('\n', at), whole.size());
                append(whole.substr(at, end - at), whole.substr(at, end - at));
                if (end == whole.size()) break;
                at = end + 1 + parse_line_prefix(whole.substr(end + 1)).container;
                append("\n", whole.substr(end, at - end));
            }
            if (open) doc_.open_formula = {.text_begin = text_begin, .text_end = text_size(), .begin = file_begin, .end = file_end, .display = display};
            return;
        }
        set->source = whole;
        doc_.formulas.push_back(std::move(*set));
        if (!open_) begin_block(BlockKind::Paragraph);
        append_piece(kImageCharacter, begin, whole.size(), kNoImage, (uint16_t)(doc_.formulas.size() - 1));
        last_source_ = begin + whole.size();
    }

    void append_piece(std::string_view s, size_t source, size_t source_length, uint16_t image = kNoImage, uint16_t formula = kNoFormula) {
        const uint32_t begin = text_size();
        doc_.text += s;
        if (s.empty() || source_length) add_segment(s.size(), source, source_length, image != kNoImage || formula != kNoFormula);
        if (s.empty() || doc_.blocks.back().kind == BlockKind::Code) return; // code is coloured when it is complete
        const auto style = (uint16_t)((bold_ ? kBold : 0) | (italic_ ? kItalic : 0) | (code_ ? kCode : 0) | (strike_ ? kStrike : 0));
        const bool mergeable = image == kNoImage && formula == kNoFormula && span_count() > first_open_span() && doc_.spans.back().end == begin && doc_.spans.back().style == style && doc_.spans.back().link == link_ && doc_.spans.back().is_text();
        if (mergeable) doc_.spans.back().end = text_size();
        else doc_.spans.push_back({begin, text_size(), style, link_, image, formula});
    }

    uint32_t first_open_span() const {
        const Block &b = doc_.blocks.back();
        if (b.kind != BlockKind::Table) return b.first;
        return doc_.cells.empty() ? 0 : doc_.cells.back().first_span;
    }

    uint16_t add_link(std::string href) {
        if (doc_.links.size() >= kNoLink) return kNoLink;
        doc_.links.push_back(std::move(href));
        return (uint16_t)(doc_.links.size() - 1);
    }

    // The Markdown of the next image, which MD4C does not report. Empty if it cannot be told for sure.
    std::string_view image_source(std::string_view address) const {
        for (size_t begin = source_.find("![", last_source_); begin != source_.npos; begin = source_.find("![", begin + 1)) {
            const size_t alt_end = closing_bracket(begin + 1, '[', ']');
            if (alt_end == source_.npos) continue;
            const char next = alt_end + 1 < source_.size() ? source_[alt_end + 1] : '\0';
            const size_t end = next == '(' ? closing_bracket(alt_end + 1, '(', ')') : next == '[' ? closing_bracket(alt_end + 1, '[', ']') : alt_end;
            if (end == source_.npos) continue;
            const std::string_view whole = source_.substr(begin, end + 1 - begin);
            if (next != '(' || whole.contains(address)) return whole;
        }
        return {};
    }

    size_t closing_bracket(size_t at, char open, char close) const { // `at` is the opening one
        int depth = 0;
        for (; at < source_.size(); at++) {
            const char c = source_[at];
            if (c == '\\') at++;
            else if (c == '<' && open == '(') at = std::min(source_.find('>', at), source_.size());
            else if (c == open) depth++;
            else if (c == close && --depth == 0) return at;
        }
        return source_.npos;
    }

    // Shows a local image; for anything else the caller falls back to its description.
    bool image(const std::string &source, std::string_view origin, int shown_width = 0, int shown_height = 0) { // 0: as large as it is
        if (source.empty() || source.contains("://") || doc_.images.size() >= kNoImage) return false;
        const std::string address = percent_decode(source.substr(0, source.find_first_of("?#")));
        if (is_network_path(address)) return false; // a document must not make this computer contact another one
        const auto above = address.starts_with('/') ? find_from_above(base_dir_, address, {""}) : std::nullopt;
        ImageRef ref{.path = above ? *above : (std::filesystem::path(base_dir_) / address).generic_string()};
        if (!image_size(ref.path, ref.width, ref.height)) return false;
        const float ratio = (float)ref.height / (float)ref.width;
        if (shown_width > 0) { ref.width = shown_width; ref.height = shown_height > 0 ? shown_height : std::max(1, (int)std::lround(shown_width * ratio)); }
        else if (shown_height > 0) { ref.height = shown_height; ref.width = std::max(1, (int)std::lround(shown_height / ratio)); }
        doc_.images.push_back(std::move(ref));
        if (!open_) begin_block(BlockKind::Paragraph);
        const bool known = origin.data() && in_source(origin);
        const size_t begin = known ? offset_of(origin) : last_source_;
        append_piece(kImageCharacter, begin, known ? origin.size() : 0, (uint16_t)(doc_.images.size() - 1));
        if (known) last_source_ = begin + origin.size();
        return true;
    }

    void extend_html(std::string_view s) { // MD4C delivers HTML blocks line by line
        if (!in_source(s)) return;
        if (html_.empty()) html_ = s;
        else html_ = source_.substr(offset_of(html_), offset_of(s) + s.size() - offset_of(html_));
    }

    void html(std::string_view s) {
        while (!s.empty()) {
            if (s.starts_with("<!--")) { const size_t end = s.find("-->"); s.remove_prefix(end == s.npos ? s.size() : end + 3); continue; }
            if (s[0] == '<') {
                const size_t end = std::min(s.find('>'), s.size() - 1);
                html_tag(s.substr(1, end - 1 + (s[end] != '>')), s.substr(0, end + 1));
                s.remove_prefix(end + 1);
                continue;
            }
            const size_t end = std::min(s.find('<'), s.size());
            html_text(s.substr(0, end));
            s.remove_prefix(end);
        }
    }

    void html_text(std::string_view s) {
        for (size_t i = 0; i < s.size();) {
            const size_t semicolon = s[i] == '&' ? s.find(';', i) : s.npos;
            size_t end = i + 1;
            if (semicolon != s.npos && semicolon - i < 10) {
                end = semicolon + 1;
                append(decode_entity(s.substr(i, end - i)), s.substr(i, end - i));
            } else if (s[i] == ' ' || s[i] == '\n' || s[i] == '\t') {
                const bool redundant = !open_ || text_size() == doc_.blocks.back().text_begin || doc_.text.back() == ' ' || doc_.text.back() == '\n';
                if (!redundant || (open_ && !from_html_)) append(" ", s.substr(i, 1));
            } else {
                end = std::min(s.find_first_of(" \n\t&", i + 1), s.size());
                append(s.substr(i, end - i), s.substr(i, end - i));
            }
            i = end;
        }
    }

    void html_tag(std::string_view tag, std::string_view origin) {
        const bool closing = tag.starts_with('/');
        if (closing) tag.remove_prefix(1);
        const std::string_view name = tag.substr(0, tag.find_first_of(" \t\n/"));
        const auto is = [&](std::string_view expected) { return equal_ignoring_ascii_case(name, expected); };
        const auto toggle = [&](int &depth) { depth = std::max(0, depth + (closing ? -1 : 1)); };
        if (is("br")) { if (open_) append("\n", origin); }
        else if (is("img")) { if (const std::string alt = html_attribute(tag, "alt"); !image(html_attribute(tag, "src"), origin, html_length(tag, "width"), html_length(tag, "height")) && !alt.empty()) append(alt + " ", {}); }
        else if (is("b") || is("strong")) toggle(bold_);
        else if (is("i") || is("em")) toggle(italic_);
        else if (is("code") || is("kbd")) toggle(code_);
        else if (is("a")) link_ = closing ? kNoLink : add_link(html_attribute(tag, "href"));
        else if (is("p") || is("div") || is("li") || is("tr") || is("summary") || is("details")) { if (open_ && doc_.blocks.back().kind == BlockKind::Paragraph) end_block(); }
        else if (name.size() == 2 && (name[0] == 'h' || name[0] == 'H') && name[1] >= '1' && name[1] <= '6') {
            if (closing) { end_block(); return; }
            begin_block(BlockKind::Heading);
            doc_.blocks.back().level = (uint8_t)(name[1] - '0');
        }
    }

    Document &doc_;
    const std::string &base_dir_;
    std::vector<List> lists_;
    std::string language_;
    std::string_view source_, html_, math_; // math_: the formula being read, without its dollar signs
    size_t marker_, last_source_ = 0; // end of the source consumed so far
    uint32_t table_cell_ = 0;
    uint8_t quote_depth_ = 0;
    int bold_ = 0, italic_ = 0, code_ = 0, strike_ = 0, image_depth_ = 0;
    uint16_t link_ = kNoLink;
    Task task_ = Task::None;
    bool open_ = false, item_pending_ = false, image_shown_ = false, wiki_target_shown_ = false, from_html_ = false;
    size_t open_formula_; // see ParseOptions
    size_t image_end_ = 0; // of the Markdown of the image being read
    bool editable_;
};

Builder &builder(void *user) { return *static_cast<Builder *>(user); }

} // namespace

// Where the parser needs help to see what is being typed: at a trailing space or on a blank line, which Markdown
// would drop, and before a lone marker such as "```", which would otherwise change everything below it.
static size_t caret_marker_offset(std::string_view source, size_t caret) {
    if (caret == kNoCaret || caret > source.size()) return source.npos;
    const size_t start = line_start(source, caret), end = line_end(source, caret);
    const std::string_view before = source.substr(start, caret - start), after = source.substr(caret, end - caret);
    const size_t rest = after.find_first_not_of(' ');
    const std::string_view typed = before.substr(parse_line_prefix(before).container);
    if (rest == after.npos && is_unfinished_marker(typed)) return caret - typed.size();
    const bool at_edge = rest == after.npos || after[rest] == '|';
    return at_edge && (before.empty() || before.back() == ' ' || before.back() == '\t') ? caret : source.npos;
}

void parse_markdown(std::string_view original, const std::string &base_dir, const ParseOptions &options, Document &out) {
    const size_t marker = caret_marker_offset(original, options.caret);
    std::string marked;
    if (marker != original.npos) marked = std::string(original.substr(0, marker)).append(kCaretMarker).append(original.substr(marker));
    std::string_view source = marked.empty() ? original : std::string_view(marked);
    out.text.reserve(source.size());
    Builder b(out, base_dir, source, options, marker);
    if (source.starts_with("---\n")) {
        if (const size_t end = source.find("\n---\n", 3); end != source.npos) {
            b.front_matter(source.substr(4, end > 4 ? end - 4 : 0));
            source.remove_prefix(end + 5);
        }
    }
    MD_PARSER parser{};
    parser.flags = MD_DIALECT_GITHUB | MD_FLAG_WIKILINKS | MD_FLAG_LATEXMATHSPANS;
    parser.enter_block = [](MD_BLOCKTYPE t, void *d, void *u) { builder(u).enter_block(t, d); return 0; };
    parser.leave_block = [](MD_BLOCKTYPE t, void *, void *u) { builder(u).leave_block(t); return 0; };
    parser.enter_span = [](MD_SPANTYPE t, void *d, void *u) { builder(u).enter_span(t, d); return 0; };
    parser.leave_span = [](MD_SPANTYPE t, void *, void *u) { builder(u).leave_span(t); return 0; };
    parser.text = [](MD_TEXTTYPE t, const MD_CHAR *s, MD_SIZE n, void *u) { builder(u).text(t, {s, n}); return 0; };
    md_parse(source.data(), (MD_SIZE)source.size(), &parser, &b);
}

// GitHub's rule: lower-case, spaces to dashes, punctuation dropped.
std::string anchor_slug(std::string_view heading) {
    std::string out;
    for (const char c : heading) {
        if (c >= 'A' && c <= 'Z') out += (char)(c + 32);
        else if (c == ' ') out += '-';
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (unsigned char)c >= 0x80) out += c;
    }
    return out;
}
