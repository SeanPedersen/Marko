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

struct Edited { std::string source; size_t caret = 0; };
using EditResult = std::optional<Edited>; // empty: nothing to do

enum class BlockStyle : uint8_t { Heading1, Heading2, Heading3, Bullet, Numbered, Task, Quote, Code };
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
EditResult toggle_block_style(const EditContext &c, BlockStyle style);
EditResult toggle_task(const EditContext &c, size_t block);
EditResult indent_item(const EditContext &c, bool outdent);
EditResult insert_table(const EditContext &c);
EditResult insert_rule(const EditContext &c);
EditResult edit_table(const EditContext &c, TableEdit edit);
