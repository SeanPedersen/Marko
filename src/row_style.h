// Headings, lists, tasks, quotes and code blocks as styles of whole rows that can be switched on and off.
// A row is what looks like one: a paragraph, a list item, or the part of them between two forced line breaks.
#pragma once
#include "source_edit.h"

enum class RowStyle : uint8_t { Heading1, Heading2, Heading3, Bullet, Numbered, Task, Quote, Code };

struct RowStyles {
    uint16_t common = 0;            // one bit for each RowStyle that all selected rows have
    bool text = false, code = false; // which kinds of rows are selected
    bool has(RowStyle style) const { return common >> (unsigned)style & 1; }
    bool can_toggle(RowStyle style) const { return text || (code && style == RowStyle::Code); }
};

RowStyles row_styles(const EditContext &c);
EditResult toggle_row_style(const EditContext &c, RowStyle style); // off if all rows have it, otherwise on for the rest
