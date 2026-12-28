// See kanban.h.
#include "kanban.h"
#include "line_prefix.h"

#include <algorithm>
#include <utility>

namespace {

constexpr std::string_view kObsidianKey = "kanban-plugin", kMarkoKey = "marko-kanban-plugin", kCollapseKey = "\"list-collapse\"";
constexpr std::string_view kFence = "---\n", kSeparator = "---";
constexpr size_t kBlankLinesBeforeColumn = 2; // in Marko's format, where details may contain "## " themselves

std::string_view trimmed(std::string_view text) {
    const size_t begin = text.find_first_not_of(" \t\n");
    return begin == text.npos ? std::string_view{} : text.substr(begin, text.find_last_not_of(" \t\n") - begin + 1);
}

std::string_view without_blank_lines(std::string_view text) { // around it; indentation stays
    while (!text.empty() && is_blank(line_at(text, 0))) text.remove_prefix(std::min(line_end(text, 0) + 1, text.size()));
    const size_t last = text.find_last_not_of(" \t\n");
    return last == text.npos ? std::string_view{} : text.substr(0, last + 1);
}

struct Line { size_t begin = 0, end = 0, next = 0; std::string_view text; };

Line read_line(std::string_view source, size_t at) {
    const size_t end = line_end(source, at);
    return {at, end, std::min(end + 1, source.size()), source.substr(at, end - at)};
}

// ---- Front matter and settings ----

struct Key { size_t begin = 0, end = 0; bool marko = false; }; // the line that makes a file a board

std::optional<Key> board_key(std::string_view source, size_t &front_end) {
    if (!source.starts_with(kFence)) return {};
    std::optional<Key> found;
    for (size_t at = kFence.size(); at < source.size();) {
        const Line line = read_line(source, at);
        if (trimmed(line.text) == kSeparator) { front_end = line.next; return found; }
        at = line.next;
        const size_t colon = line.text.find(':');
        if (colon == line.text.npos) continue;
        const std::string_view key = trimmed(line.text.substr(0, colon));
        std::string_view value = trimmed(line.text.substr(colon + 1));
        if (value.size() > 1 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) value = value.substr(1, value.size() - 2);
        const bool is_board = value == "board" || value == "basic" || value == "list" || value == "table"; // Obsidian: the view last used
        if (is_board && (key == kObsidianKey || key == kMarkoKey)) found = {line.begin, line.end, key == kMarkoKey};
    }
    return {};
}

bool starts_settings(std::string_view line) {
    if (!line.starts_with("%%")) return false;
    return trimmed(line.substr(2)).starts_with("kanban:settings");
}

bool starts_archive(std::string_view source, const Line &line) {
    if (line.text != "***") return false;
    Line next = line;
    do next = read_line(source, next.next); while (next.next < source.size() && is_blank(next.text));
    return trimmed(next.text) == "## Archive";
}

struct Range { size_t begin = 0, end = 0; };

std::optional<Range> collapse_list(std::string_view source, size_t from) { // between the brackets
    const size_t key = source.find(kCollapseKey, from);
    if (key == source.npos) return {};
    const size_t begin = source.find('[', key), end = source.find(']', key);
    if (begin == source.npos || end == source.npos || end < begin) return {};
    return Range{begin + 1, end};
}

void read_collapsed(std::string_view source, Board &board) {
    const auto list = collapse_list(source, board.end);
    if (!list) return;
    std::string_view values = source.substr(list->begin, list->end - list->begin);
    for (BoardColumn &column : board.columns) {
        const std::string_view value = values.substr(0, values.find(','));
        column.collapsed = trimmed(value) == "true";
        values.remove_prefix(std::min(value.size() + 1, values.size()));
    }
}

void write_collapsed(std::string &source, const std::vector<bool> &collapsed) {
    size_t front_end = 0;
    const auto key = board_key(source, front_end);
    std::string list;
    for (const bool c : collapsed) list += std::string(list.empty() ? "" : ",") + (c ? "true" : "false");
    const size_t end = parse_board(source)->end;
    if (const auto old = collapse_list(source, end)) { source.replace(old->begin, old->end - old->begin, list); return; }
    if (std::ranges::find(collapsed, true) == collapsed.end()) return;
    const std::string entry = std::string(kCollapseKey) + ":[" + list + "]";
    size_t settings = end;
    while (settings < source.size() && !starts_settings(line_at(source, settings))) settings = read_line(source, settings).next;
    if (const size_t brace = settings < source.size() ? source.find('{', settings) : source.npos; brace != source.npos) {
        const bool empty = source.substr(brace + 1).starts_with('}');
        source.insert(brace + 1, entry + (empty ? "" : ","));
        return;
    }
    source += "\n%% kanban:settings\n{\"" + std::string(key->marko ? kMarkoKey : kObsidianKey) + "\":\"board\"," + entry + "}\n%%\n";
}

// ---- Cards ----

bool is_card(std::string_view line) { return line.starts_with("- [") && line.size() >= 5 && line[4] == ']' && (line.size() == 5 || line[5] == ' '); }
bool is_indented(std::string_view line) { return line.starts_with(' ') || line.starts_with('\t'); }

// Joins the lines that belong to a card's text without their common indentation.
void append_more_text(std::string_view more, BoardCard &card) {
    std::optional<std::string_view> common;
    for (size_t at = 0; at < more.size(); at = read_line(more, at).next) {
        const std::string_view line = read_line(more, at).text;
        if (is_blank(line)) continue;
        const std::string_view indent = line.substr(0, line.find_first_not_of(" \t"));
        if (!common) common = indent;
        else common = common->substr(0, (size_t)(std::ranges::mismatch(*common, indent).in1 - common->begin()));
    }
    card.indent = common.value_or("");
    for (size_t at = 0; at < more.size(); at = read_line(more, at).next) {
        const std::string_view line = read_line(more, at).text;
        card.text += '\n';
        if (!is_blank(line)) card.text += line.substr(card.indent.size());
    }
}

// Marko starts a card at every "- [ ] " and a column at a "## " after two blank lines, even inside details.
std::string safe_details(std::string_view details) {
    std::string out;
    size_t blank = 0;
    for (size_t at = 0; at < details.size();) {
        const Line line = read_line(details, at);
        at = line.next;
        if (is_blank(line.text)) { blank++; continue; }
        if (line.text.starts_with("## ")) blank = std::min(blank, kBlankLinesBeforeColumn - 1);
        out.append(blank, '\n');
        blank = 0;
        out += is_card(line.text) ? "*" + std::string(line.text.substr(1)) : std::string(line.text);
        out += '\n';
    }
    return out;
}

std::string format_card(char mark, std::string_view text, std::string_view indent, std::string_view details) {
    std::string out = std::string("- [") + mark + "] ";
    for (size_t at = 0; at < text.size();) {
        const Line line = read_line(text, at);
        if (at > 0 && !is_blank(line.text)) out += indent;
        if (!is_blank(line.text)) out += line.text;
        out += '\n';
        at = line.next;
    }
    if (!details.empty()) out += "---\n" + safe_details(details);
    return out;
}

// ---- Editing ----

struct Draft { std::string source; Board board; };

std::optional<Draft> start_edit(std::string_view source) {
    Draft draft{std::string(source), {}};
    if (!draft.source.ends_with('\n')) draft.source += '\n';
    auto board = parse_board(draft.source);
    if (!board) return {};
    draft.board = std::move(*board);
    return draft;
}

void reparse(Draft &draft) { draft.board = *parse_board(draft.source); }

// Makes room before every column, so that details in front of it cannot swallow it.
void separate_columns(Draft &draft) {
    for (size_t i = draft.board.columns.size(); i-- > 0;) {
        size_t blank = 0, at = draft.board.columns[i].begin;
        while (at > 0 && is_blank(line_at(draft.source, at - 1))) { at = line_start(draft.source, at - 1); blank++; }
        if (blank < kBlankLinesBeforeColumn) draft.source.insert(draft.board.columns[i].begin, kBlankLinesBeforeColumn - blank, '\n');
    }
    reparse(draft);
}

void use_marko_format(Draft &draft) {
    size_t front_end = 0;
    const auto key = board_key(draft.source, front_end);
    if (key->marko) return;
    const std::string old = "\"" + std::string(kObsidianKey) + "\"";
    if (const size_t setting = draft.source.find(old, draft.board.end); setting != std::string::npos) draft.source.replace(setting, old.size(), "\"" + std::string(kMarkoKey) + "\"");
    draft.source.replace(key->begin, key->end - key->begin, std::string(kMarkoKey) + ": board");
    reparse(draft);
}

void insert_card(std::string &source, const BoardColumn &column, size_t index, std::string_view card) {
    if (index < column.cards.size()) source.insert(column.cards[index].begin, card);
    else if (!column.cards.empty()) source.insert(column.cards.back().end, card);
    else source.insert(column.content, "\n" + std::string(card));
}

void remove_card(std::string &source, const BoardColumn &column, size_t index) {
    Range range{column.cards[index].begin, column.cards[index].end};
    const bool leaves_gap = column.cards.size() == 1 && is_blank(line_at(source, range.begin - 1)) && range.end < source.size() && is_blank(line_at(source, range.end));
    if (leaves_gap) range.begin = line_start(source, range.begin - 1);
    source.erase(range.begin, range.end - range.begin);
}

std::vector<bool> collapsed_columns(const Board &board) {
    std::vector<bool> out;
    for (const BoardColumn &column : board.columns) out.push_back(column.collapsed);
    return out;
}

bool exists(const Board &board, CardPlace place) { return place.column < board.columns.size() && place.card < board.columns[place.column].cards.size(); }

} // namespace

std::optional<Board> parse_board(std::string_view source) {
    size_t at = 0;
    const auto key = board_key(source, at);
    if (!key) return {};
    Board board{.marko = key->marko, .end = source.size()};
    BoardColumn *column = nullptr;
    BoardCard *card = nullptr;
    size_t blank = 0, more_begin = 0, more_end = 0, details_begin = 0; // details_begin: 0 outside of details
    const auto finish_card = [&] {
        if (!card) return;
        if (more_end > more_begin) append_more_text(source.substr(more_begin, more_end - more_begin), *card);
        if (details_begin && card->end > details_begin) card->details = without_blank_lines(source.substr(details_begin, card->end - details_begin));
        card = nullptr;
        details_begin = 0;
    };
    for (; at < source.size();) {
        const Line line = read_line(source, at);
        at = line.next;
        if (is_blank(line.text)) { blank++; continue; }
        if (starts_settings(line.text) || starts_archive(source, line)) { board.end = line.begin; break; }
        const size_t blank_before = std::exchange(blank, 0);
        if (line.text.starts_with("## ") && !trimmed(line.text.substr(3)).empty() && (!details_begin || blank_before >= kBlankLinesBeforeColumn)) {
            finish_card();
            board.columns.push_back({.begin = line.begin, .end = line.next, .content = line.next, .name = std::string(trimmed(line.text.substr(3)))});
            column = &board.columns.back();
            continue;
        }
        if (!column) continue;
        column->end = line.next;
        if (is_card(line.text)) {
            finish_card();
            column->cards.push_back({.begin = line.begin, .end = line.next, .mark = line.text[3], .text = std::string(trimmed(line.text.substr(5)))});
            card = &column->cards.back();
            more_begin = more_end = line.next;
        } else if (details_begin) card->end = line.next;
        else if (card && line.text == kSeparator) details_begin = card->end = line.next;
        else if (card && is_indented(line.text)) more_end = card->end = line.next;
        else if (card) finish_card(); // text that belongs to no card
        else if (column->cards.empty()) column->content = line.next; // such as Obsidian's "**Complete**"
    }
    finish_card();
    read_collapsed(source, board);
    return board;
}

std::string new_board() {
    return "---\nkanban-plugin: board\n---\n\n## Todo\n\n- [ ] Add your first card\n\n## In Progress\n\n## Done\n\n%% kanban:settings\n{\"kanban-plugin\":\"board\"}\n%%\n";
}

BoardEdit set_card(std::string_view source, CardPlace place, std::string_view text, std::string_view details) {
    auto draft = start_edit(source);
    if (!draft || !exists(draft->board, place)) return {};
    const BoardCard before = draft->board.columns[place.column].cards[place.card];
    std::string next_text(trimmed(text)), next_details(without_blank_lines(details));
    if (next_text.empty()) next_text = before.text;
    if (next_text == before.text && next_details == before.details) return {};
    if (!next_details.empty()) use_marko_format(*draft);
    if (const size_t first_end = next_text.find('\n'); draft->board.marko && first_end != next_text.npos) { // Marko's format has no other place for more lines
        const std::string more(without_blank_lines(std::string_view(next_text).substr(first_end)));
        next_details = more + (next_details.empty() ? "" : "\n\n") + next_details;
        next_text.resize(first_end);
    }
    if (draft->board.marko) separate_columns(*draft);
    const BoardCard &card = draft->board.columns[place.column].cards[place.card];
    draft->source.replace(card.begin, card.end - card.begin, format_card(card.mark, next_text, card.indent.empty() ? "\t" : card.indent, next_details));
    return std::move(draft->source);
}

BoardEdit add_card(std::string_view source, size_t column, bool on_top, std::string_view text) {
    auto draft = start_edit(source);
    if (!draft || column >= draft->board.columns.size() || trimmed(text).empty()) return {};
    const BoardColumn &target = draft->board.columns[column];
    insert_card(draft->source, target, on_top ? 0 : target.cards.size(), format_card(' ', trimmed(text), "\t", {}));
    return std::move(draft->source);
}

BoardEdit move_card(std::string_view source, CardPlace from, CardPlace before) {
    auto draft = start_edit(source);
    if (!draft || !exists(draft->board, from) || before.column >= draft->board.columns.size()) return {};
    if (from.column == before.column && (before.card == from.card || before.card == from.card + 1)) return {};
    if (draft->board.marko) separate_columns(*draft);
    const BoardColumn &origin = draft->board.columns[from.column], &target = draft->board.columns[before.column];
    const std::string card = draft->source.substr(origin.cards[from.card].begin, origin.cards[from.card].end - origin.cards[from.card].begin);
    const bool target_is_below = before.column > from.column || (before.column == from.column && before.card > from.card);
    if (target_is_below) insert_card(draft->source, target, before.card, card); // the later change first, so positions stay valid
    remove_card(draft->source, origin, from.card);
    if (!target_is_below) insert_card(draft->source, target, before.card, card);
    return std::move(draft->source);
}

BoardEdit delete_card(std::string_view source, CardPlace place) {
    auto draft = start_edit(source);
    if (!draft || !exists(draft->board, place)) return {};
    remove_card(draft->source, draft->board.columns[place.column], place.card);
    return std::move(draft->source);
}

BoardEdit add_column(std::string_view source, std::string_view name) {
    auto draft = start_edit(source);
    if (!draft || trimmed(name).empty()) return {};
    size_t front_end = 0;
    board_key(draft->source, front_end);
    auto collapsed = collapsed_columns(draft->board);
    const size_t at = draft->board.columns.empty() ? front_end : draft->board.columns.back().end;
    draft->source.insert(at, "\n\n## " + std::string(trimmed(name)) + "\n");
    collapsed.push_back(false);
    write_collapsed(draft->source, collapsed);
    return std::move(draft->source);
}

BoardEdit delete_column(std::string_view source, size_t column) {
    auto draft = start_edit(source);
    if (!draft || column >= draft->board.columns.size()) return {};
    const auto &columns = draft->board.columns;
    auto collapsed = collapsed_columns(draft->board);
    const size_t end = column + 1 < columns.size() ? columns[column + 1].begin : columns[column].end;
    draft->source.erase(columns[column].begin, end - columns[column].begin);
    collapsed.erase(collapsed.begin() + (ptrdiff_t)column);
    write_collapsed(draft->source, collapsed);
    return std::move(draft->source);
}

BoardEdit toggle_collapsed(std::string_view source, size_t column) {
    auto draft = start_edit(source);
    if (!draft || column >= draft->board.columns.size()) return {};
    auto collapsed = collapsed_columns(draft->board);
    collapsed[column] = !collapsed[column];
    write_collapsed(draft->source, collapsed);
    return std::move(draft->source);
}
