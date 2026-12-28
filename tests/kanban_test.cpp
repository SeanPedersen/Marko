// Checks that boards are read correctly and that random edits do exactly what they say and nothing else.
// Usage: kanban_test [OUTPUT_DIRECTORY]   writes the edited boards there, so another program can read them
#include "../src/kanban.h"

#include <cstdio>
#include <fstream>
#include <random>

namespace {

int failures = 0;
void check(bool ok, const std::string &what, const std::string &detail = {}) { if (!ok) { failures++; printf("FAIL %s\n%s\n", what.c_str(), detail.c_str()); } }

const std::string kObsidian =
    "---\n\nkanban-plugin: board\n\n---\n\n## Todo\n\n- [ ] first **card**\n- [/] second [[Note]]\n\tmore of it\n\t\n\t- [ ] nested\n- [x] third\n\n\n## Empty\n\n\n\n## Done\n\n**Complete**\n- [x] old\n\n\n***\n\n"
    "## Archive\n\n- [x] archived\n\n%% kanban:settings\n```\n{\"kanban-plugin\":\"board\",\"list-collapse\":[false,true,false],\"show-checkboxes\":true}\n```\n%%\n";
const std::string kMarko =
    "---\nmarko-kanban-plugin: board\n---\n\n\n\n## Todo\n- [ ] one\n---\n# Plan\n\n## Part\n\ntext\n- [x] two\n\n\n## Doing\n\n\n\n## Done\n- [ ] three\n%% kanban:settings\n{\"marko-kanban-plugin\":\"board\",\"list-collapse\":[false,false,true]}\n%%\n";

struct Card { char mark; std::string text, details; bool operator==(const Card &) const = default; };
struct Column { std::string name; bool collapsed; std::vector<Card> cards; bool operator==(const Column &) const = default; };
using Model = std::vector<Column>;

Model model_of(const std::string &source) {
    Model out;
    for (const BoardColumn &column : parse_board(source).value_or(Board{}).columns) {
        out.push_back({column.name, column.collapsed, {}});
        for (const BoardCard &card : column.cards) out.back().cards.push_back({card.mark, card.text, card.details});
    }
    return out;
}

std::string describe(const Model &model) {
    std::string out;
    for (const Column &column : model) {
        out += "[" + column.name + (column.collapsed ? "] collapsed\n" : "]\n");
        for (const Card &card : column.cards) out += std::string("  (") + card.mark + ") " + card.text + (card.details.empty() ? "" : " => " + card.details) + "\n";
    }
    return out;
}

void test_reading() {
    const Model obsidian = model_of(kObsidian);
    check(obsidian == Model{{"Todo", false, {{' ', "first **card**", ""}, {'/', "second [[Note]]\nmore of it\n\n- [ ] nested", ""}, {'x', "third", ""}}}, {"Empty", true, {}}, {"Done", false, {{'x', "old", ""}}}}, "read Obsidian", describe(obsidian));
    const Model marko = model_of(kMarko);
    check(marko == Model{{"Todo", false, {{' ', "one", "# Plan\n\n## Part\n\ntext"}, {'x', "two", ""}}}, {"Doing", false, {}}, {"Done", true, {{' ', "three", ""}}}}, "read Marko", describe(marko));
    check(parse_board(kMarko)->marko && !parse_board(kObsidian)->marko, "format");
    check(!parse_board("## Todo\n- [ ] x\n") && !parse_board("---\ntitle: board\n---\n## a\n") && !parse_board("---\nkanban-plugin: board\n") && !parse_board(""), "not a board");
    check(parse_board("---\nkanban-plugin: \"basic\"\n---")->columns.empty(), "board without columns");
    check(model_of(new_board()).size() == 3, "new board");
}

void test_small_changes() {
    std::string moved = *move_card(kObsidian, {0, 2}, {2, 0}), back = *move_card(moved, {2, 0}, {0, 2});
    check(back == kObsidian, "moving there and back restores the file", back);
    check(*toggle_collapsed(*toggle_collapsed(kObsidian, 0), 0) == kObsidian, "collapsing and expanding restores the file");
    std::string first = *add_card(kObsidian, 1, false, "x");
    check(*delete_card(first, {1, 0}) == kObsidian, "adding and deleting restores the file", *delete_card(first, {1, 0}));
    for (int i = 0; i < 5; i++) first = *add_card(*delete_card(first, {1, 0}), 1, false, "x");
    check(first == *add_card(kObsidian, 1, false, "x"), "blank lines do not pile up", first);
    check(!set_card(kObsidian, {0, 0}, " first **card** ", "") && !set_card(kObsidian, {0, 0}, "", "") && !move_card(kObsidian, {0, 0}, {0, 1}), "nothing to do");
    const std::string longer = *set_card(kObsidian, {0, 0}, "a\n\nb", "");
    check(longer.contains("- [ ] a\n\n\tb\n- [/]") && !parse_board(longer)->marko, "more lines stay in Obsidian's format", longer);
    const std::string upgraded = *set_card(kObsidian, {2, 0}, "old", "details\n\n\n## Head\n- [ ] task");
    check(parse_board(upgraded)->marko && upgraded.contains("\"marko-kanban-plugin\":\"board\"") && upgraded.contains("**Complete**") && upgraded.contains("## Archive\n\n- [x] archived"), "details need Marko's format", upgraded);
    check(model_of(upgraded)[2].cards.size() == 1 && model_of(upgraded)[2].cards[0].details == "details\n\n## Head\n* [ ] task", "details cannot become cards or columns", upgraded);
    check(model_of(*set_card(kMarko, {0, 1}, "two\nmore", ""))[0].cards[1] == Card{'x', "two", "more"}, "more lines become details in Marko's format");
}

// Performs the same edit on the text and on a plain list, and compares.
void test_random(const std::string &start, unsigned seed, const std::string &out) {
    std::mt19937 random(seed);
    const auto below = [&](size_t n) { return n ? random() % n : 0; };
    const char *const texts[] = {"plain", "with `code` and **bold**", "[link](a.md)", "ünï – cödé", "- dash", "## not a column"};
    const char *const details[] = {"", "short", "# Title\n\ntext\n\n- a\n- b", "## Head\n\n---\n\nend", "```\ncode\n\n\nmore\n```"};
    std::string source = start;
    Model model = model_of(source);
    for (int step = 0; step < 60; step++) {
        const size_t c = below(model.size()), kind = below(8);
        std::vector<Card> *cards = model.empty() ? nullptr : &model[c].cards;
        BoardEdit next;
        if (kind == 0 && model.size() < 6) { next = add_column(source, "New " + std::to_string(step)); model.push_back({"New " + std::to_string(step), false, {}}); }
        else if (kind == 1 && model.size() > 2 && below(3) == 0) { next = delete_column(source, c); model.erase(model.begin() + (long)c); }
        else if (kind == 2 && cards) { next = toggle_collapsed(source, c); model[c].collapsed = !model[c].collapsed; }
        else if (kind == 3 && cards) { const bool top = below(2); const char *text = texts[below(6)]; next = add_card(source, c, top, text); cards->insert(top ? cards->begin() : cards->end(), {' ', text, ""}); }
        else if (kind == 4 && cards && !cards->empty() && below(2)) { const size_t i = below(cards->size()); next = delete_card(source, {c, i}); cards->erase(cards->begin() + (long)i); }
        else if (kind == 5 && cards && !cards->empty()) {
            const size_t i = below(cards->size());
            const std::string text = texts[below(6)], more = start == kMarko ? details[below(5)] : "";
            next = set_card(source, {c, i}, text, more);
            if (!next) continue;
            (*cards)[i].text = text;
            (*cards)[i].details = more;
        } else if (cards && !cards->empty()) {
            const size_t i = below(cards->size()), to = below(model.size()), before = below(model[to].cards.size() + 1);
            next = move_card(source, {c, i}, {to, before});
            if (!next) continue;
            const Card card = (*cards)[i];
            cards->erase(cards->begin() + (long)i);
            model[to].cards.insert(model[to].cards.begin() + (long)(before - (to == c && before > i)), card);
        } else continue;
        check(next.has_value(), "edit " + std::to_string(kind) + " did nothing");
        if (!next) return;
        const Model got = model_of(*next);
        check(got == model, "random edit " + std::to_string(kind) + ", seed " + std::to_string(seed), "--- before\n" + source + "--- after\n" + *next + "--- wanted\n" + describe(model) + "--- got\n" + describe(got));
        if (failures) return;
        source = std::move(*next);
    }
    if (start == kObsidian) check(source.contains("## Archive\n\n- [x] archived") && source.contains("\"show-checkboxes\":true") && source.contains("```\n%%"), "unknown parts are kept", source);
    if (!out.empty()) { std::ofstream(out + "/" + std::to_string(seed) + ".md") << source; std::ofstream(out + "/" + std::to_string(seed) + ".txt") << describe(model); }
}

} // namespace

int main(int count, char **arguments) {
    test_reading();
    test_small_changes();
    for (unsigned seed = 0; seed < 400 && !failures; seed++) test_random(seed % 2 ? kMarko : kObsidian, seed, count > 1 ? arguments[1] : "");
    printf("%s\n", failures ? "boards: failed" : "boards: ok");
    return failures != 0;
}
