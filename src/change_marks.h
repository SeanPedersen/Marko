// Finds the place in the laid out document for changed lines of its source.
#pragma once
#include "layout.h"
#include "line_diff.h"

#include <span>
#include <vector>

enum class ChangeKind : uint8_t { Added, Modified, Deleted };

struct ChangeMark { // in the space of the layout
    ChangeKind kind = ChangeKind::Modified;
    float top = 0, bottom = 0;
    bool between() const { return top == bottom; } // nothing of the change is shown, so it only has a place between two rows
};

ChangeKind kind_of(const LineChange &change, const Lines &before);
std::vector<ChangeMark> place_changes(const Document &doc, const Layout &layout, const Lines &before, const Lines &source, std::span<const LineChange> changes); // one for each; `doc` has to be editable
