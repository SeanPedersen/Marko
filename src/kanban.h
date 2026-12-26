// Kanban boards stored as Markdown, in the format of the Obsidian Kanban plugin or in Marko's, which adds details to cards.
// Like source_edit, every edit is pure and changes only the bytes it needs, so whatever marko does not know stays in the file.
//
//     ---                              Marko writes "marko-kanban-plugin: board", two blank lines before each column,
//     kanban-plugin: board             and the details of a card below a "---" line:
//     ---
//     ## Column                            - [ ] Card
//     - [ ] Card                           ---
//         more lines of it (Obsidian)      Any Markdown
//     %% kanban:settings ... %%
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct BoardCard {
    size_t begin = 0, end = 0; // whole lines in the source
    char mark = ' ';           // between the brackets
    std::string text, details; // Markdown; further lines of `text` without their indentation
    std::string indent;        // of those lines
};

struct BoardColumn {
    size_t begin = 0, end = 0; // from the heading to the last line that is not blank
    size_t content = 0;        // where the first card goes
    std::string name;
    std::vector<BoardCard> cards;
    bool collapsed = false;
};

struct Board {
    bool marko = false;
    size_t end = 0; // of the columns; the archive and settings follow
    std::vector<BoardColumn> columns;
};

struct CardPlace { size_t column = 0, card = 0; bool operator==(const CardPlace &) const = default; };

std::optional<Board> parse_board(std::string_view source); // empty if the file is not a board
std::string new_board();

// Each returns the new source, or nothing if there is nothing to do.
using BoardEdit = std::optional<std::string>;
BoardEdit set_card(std::string_view source, CardPlace place, std::string_view text, std::string_view details); // details turn an Obsidian board into a Marko one
BoardEdit add_card(std::string_view source, size_t column, bool on_top, std::string_view text);
BoardEdit move_card(std::string_view source, CardPlace from, CardPlace before);
BoardEdit delete_card(std::string_view source, CardPlace place);
BoardEdit add_column(std::string_view source, std::string_view name);
BoardEdit delete_column(std::string_view source, size_t column);
BoardEdit toggle_collapsed(std::string_view source, size_t column);
