// Positions every block of a document for one width. Results are flat arrays; the text itself is never copied.
#pragma once
#include "document.h"
#include "font.h"
#include "theme.h"

#include <span>
#include <vector>

struct Run { // a piece of one line in a single style
    uint32_t begin = 0, end = 0;  // bytes in Document::text
    float x = 0, baseline = 0, width = 0, size = 0;
    float top = 0, height = 0;    // of the line box
    uint16_t link = kNoLink, image = kNoImage, formula = kNoFormula; // image: the run is this picture, centered in the line
    Face face = Face::Sans;
    Role role = Role::Text;
    bool strike = false, chip = false; // chip: inline-code background
    bool marker = false;          // list marker, not part of the content
};

struct Box { Rect rect; float radius = 0; Role role = Role::Border; };

struct BlockLayout {
    float y = 0, height = 0;
    uint32_t first_run = 0, last_run = 0, first_box = 0, last_box = 0;
};

struct Layout {
    std::vector<BlockLayout> blocks; // parallel to Document::blocks
    std::vector<Run> runs;           // ascending text offsets
    std::vector<Box> boxes;
    float height = 0;

    size_t first_block_below(float y) const; // first block whose bottom edge is below y
};

struct LayoutStyle {
    float x = 0, width = 0;   // text column
    float text_size = 0, line_height = 0;
    Typeface typeface = Typeface::Sans;
    float unit = 1;           // physical pixels per logical pixel, including zoom
};

constexpr float kFormulaScale = 1.21f; // makes its letters as high as those around it; the same as in KaTeX

Layout layout_document(const Document &doc, Fonts &fonts, const LayoutStyle &style);

float char_advance(Fonts &fonts, Face face, float size, char32_t cp, char32_t previous);
float kerning_shift(Fonts &fonts, Face face, float size, char32_t cp, char32_t previous); // how much closer `cp` is drawn to `previous`; part of its advance
float run_advance(Fonts &fonts, const Run &run, char32_t cp, char32_t previous);
float text_x(const Document &doc, Fonts &fonts, const Run &run, uint32_t offset); // x of a byte offset inside a run
uint32_t offset_at(const Document &doc, const Layout &layout, Fonts &fonts, float x, float y); // nearest text position
