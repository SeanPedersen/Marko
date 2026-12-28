// Edits expressed on the Markdown source. Every function is pure: it returns the new source and caret and
// changes only the bytes the edit needs, so untouched parts of a file stay exactly as they were.
#pragma once
#include "document.h"

#include <optional>
#include <string>
#include <string_view>

struct TextRange { uint32_t begin = 0, end = 0; bool empty() const { return begin == end; } }; // in Document::text

struct EditContext {
    const Document &doc;      // parsed from `source` with ParseOptions::editable
    std::string_view source;
    TextRange selection;
    uint32_t caret = 0;       // one end of `selection`
    size_t caret_source = 0;  // exact source position of the caret
};

struct Edited { std::string source; size_t caret = 0; std::optional<size_t> anchor = {}; }; // `anchor`: the other end of what stays selected
using EditResult = std::optional<Edited>; // empty: nothing to do

enum class TableEdit : uint8_t { RowAbove, RowBelow, DeleteRow, ColumnLeft, ColumnRight, DeleteColumn, AlignLeft, AlignCenter, AlignRight };

// Text positions to source positions. At the edge of styled text the first function stays inside it.
std::optional<size_t> source_before(const Document &doc, uint32_t text);
std::optional<size_t> source_after(const Document &doc, uint32_t text);
uint32_t text_from_source(const Document &doc, size_t source);

size_t block_at(const Document &doc, uint32_t text);
std::optional<size_t> cell_at(const Document &doc, uint32_t text); // index into Document::cells
bool is_caret_stop(const Document &doc, uint32_t text);

EditResult insert_text(const EditContext &c, std::string_view text);
EditResult insert_paragraph(const EditContext &c); // Enter
EditResult insert_line_break(const EditContext &c); // Shift+Enter
EditResult erase_backward(const EditContext &c);
EditResult erase_forward(const EditContext &c);
EditResult toggle_style(const EditContext &c, Style style);
uint16_t common_style(const Document &doc, TextRange range); // the styles that all of its text has
bool can_style(const Document &doc, TextRange range);        // paragraphs, headings and tables, not code

// A link and where its parts are written.
struct LinkSource {
    enum class Form : uint8_t { Inline, Reference, Bare, Angle, Wiki } form = Form::Inline; // [a](b), [a][b] or [a], b, <b>, [[b|a]]
    TextRange text;
    size_t begin = 0, end = 0;                 // all of it
    size_t text_begin = 0, text_end = 0;       // with the style markers inside of it
    size_t address_begin = 0, address_end = 0; // Inline and Wiki
    std::string address;
    bool can_remove() const { return form != Form::Bare && form != Form::Angle; } // the others are links because of their text
};
std::optional<LinkSource> link_in(const Document &doc, std::string_view source, TextRange range); // the first one that `range` touches
TextRange word_at(const Document &doc, uint32_t text);
TextRange line_at(const Document &doc, uint32_t text); // up to the next line break in the paragraph, list item or table cell, however it is wrapped
bool can_link(const Document &doc, TextRange range); // within one paragraph or table cell
EditResult set_link(const EditContext &c, std::string_view address); // of the selection or word; an empty address removes the link
bool is_web_address(std::string_view text);
EditResult paste_link(const EditContext &c, std::string_view pasted); // a web address pasted over text becomes its link; empty if it should replace the text instead

EditResult toggle_task(const EditContext &c, size_t block);
EditResult indent_item(const EditContext &c, bool outdent);
EditResult insert_table(const EditContext &c);
EditResult insert_rule(const EditContext &c);
EditResult edit_table(const EditContext &c, TableEdit edit);
