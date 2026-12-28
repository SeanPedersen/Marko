// What the board shows: every card parsed and laid out, and where things were drawn last.
#pragma once
#include "editor.h"
#include "kanban.h"
#include "layout.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

struct CardView {
    Document doc;
    Layout layout;       // relative to the text's corner
    std::string preview; // first line of the details
    Rect area;           // as drawn last, even where it is scrolled out of view
};

struct ColumnView {
    std::vector<CardView> cards;
    float scroll = 0, overflow = 0; // overflow: how far it can scroll
    Rect area;
};

struct OpenCard { // being edited, in its place on the board or in a window with its details
    CardPlace place;
    bool window = false;
    std::string text, details;               // as they were when it was opened
    std::string stored_title, stored_source; // what has been written to the board already
    std::optional<std::pair<float, float>> click; // where the caret goes once the text has its place
};

struct CardDrag {
    CardPlace card;
    float start_x = 0, start_y = 0;
    bool moving = false; // otherwise it may still become a click
    std::optional<CardPlace> before;
};

struct BoardView {
    std::vector<ColumnView> columns;
    std::vector<std::string> links; // of the cards drawn last
    float scroll = 0, overflow = 0; // sideways
    std::optional<OpenCard> open;
    std::optional<CardDrag> drag;
    size_t new_card_column = 0;
    bool new_card_on_top = false;
    CardPlace deleting; // while the question is shown

    Editor editor; // of the open card
    Layout layout;
    uint32_t laid_out_revision = 0;
    float x = 0, y = 0;    // the corner of its text in the window
    Rect visible;          // the part of the window it can be seen in
    float window_scroll = 0;
};
