// Matrices, cases and aligned equations, by the rules of LaTeX's array as KaTeX applies them.
#include "math_setter.h"

#include <vector>

namespace {

constexpr float kLineThickness = 0.04f, kLineDistance = 0.2f, kRowLineDistance = 0.25f; // lines next to each other
constexpr float kColumnGap = 0.5f, kNarrowColumnGap = 0.2778f, kPairGap = 1, kCasesGap = 1;
constexpr float kLineSkip = 1.2f, kRowHeight = 0.7f, kRowDepth = 0.3f; // of an empty row, the last two as shares
constexpr float kLooseGap = 0.3f;

struct Column { char alignment = 'c'; std::string_view lines_before; };

std::vector<Column> read_columns(std::string_view spec, size_t count, std::string_view &lines_after) { // of at least `count` columns
    std::vector<Column> out;
    size_t from = 0;
    for (size_t at = 0; at < spec.size(); at++) {
        if (spec[at] == '|' || spec[at] == ':') continue;
        out.push_back({spec[at], spec.substr(from, at - from)});
        from = at + 1;
    }
    lines_after = spec.substr(from);
    const size_t given = out.size();
    while (out.size() < count) out.push_back({given == 1 ? out[0].alignment : 'c', {}});
    return out;
}

} // namespace

void Setter::array_line(float y, float width, float thickness, bool dashed) {
    constexpr float kDash = 0.12f, kDashStep = 0.2f;
    if (!dashed) { out_.bars.push_back({0, y, width, thickness}); return; }
    for (float x = 0; x < width; x += kDashStep) out_.bars.push_back({x, y, std::min(kDash, width - x), thickness});
}

Placed Setter::array(const MathNode &n, MathStyle style) {
    const MathArray &a = tree_.arrays[n.second];
    const Mark from = mark();
    const float size = size_of(style), skip = a.stretch * kLineSkip * size, line = kLineThickness * size;

    // ---- Rows ----

    struct Cell { Placed placed; size_t column = 0; float baseline = 0; };
    struct RowLine { float y = 0; bool dashed = false; };
    std::vector<Cell> cells;
    std::vector<float> widths;
    std::vector<RowLine> row_lines;
    float total = 0;
    const auto add_lines = [&](std::string_view lines) {
        for (size_t i = 0; i < lines.size(); i++) {
            if (i) total += kRowLineDistance * size;
            row_lines.push_back({total, lines[i] == ':'});
        }
    };
    add_lines(a.lines[0]);
    size_t r = 0;
    for (MathIndex row = n.first; row != kNoMath && !failed_; row = at(row).next, r++) {
        const size_t first_cell = cells.size();
        float height = kRowHeight * skip, depth = kRowDepth * skip;
        size_t c = 0;
        for (MathIndex cell = at(row).first; cell != kNoMath; cell = at(cell).next, c++) {
            const Placed p = node(cell, style);
            height = std::max(height, p.height);
            depth = std::max(depth, p.depth);
            if (c == widths.size()) widths.push_back(0);
            widths[c] = std::max(widths[c], p.width);
            cells.push_back({p, c});
        }
        float gap = measure(a.row_gaps[r], style);
        if (gap > 0) {
            depth = std::max(depth, gap + kRowDepth * skip);
            gap = 0;
        }
        if (a.loose && at(row).next != kNoMath) depth += kLooseGap * size;
        total += height;
        for (size_t i = first_cell; i < cells.size(); i++) cells[i].baseline = total;
        total += depth + gap;
        add_lines(a.lines[r + 1]);
    }

    // ---- Columns ----

    std::string_view lines_after;
    const std::vector<Column> columns = read_columns(a.gaps == MathArray::Gaps::Pairs || a.gaps == MathArray::Gaps::None ? std::string_view{"c"} : a.columns, widths.size(), lines_after);
    const float top = total / 2 + kAxis * size; // the whole stands around the axis
    float x = 0;
    const auto add_column_lines = [&](std::string_view lines) {
        for (size_t i = 0; i < lines.size(); i++) {
            if (i) x += kLineDistance * size;
            constexpr float kDash = 0.12f, kDashStep = 0.2f;
            if (lines[i] == '|') out_.bars.push_back({x - line / 2, -top, line, total});
            else for (float y = 0; y < total; y += kDashStep) out_.bars.push_back({x - line / 2, y - top, line, std::min(kDash, total - y)});
        }
    };
    const auto gap_beside = [&](size_t c, bool before) -> float { // of column `c`
        using enum MathArray::Gaps;
        const bool inner = before ? c > 0 : c + 1 < widths.size();
        switch (a.gaps) {
            case Around: return kColumnGap * size;
            case Between: return inner ? kColumnGap * size : 0;
            case Narrow: return inner ? kNarrowColumnGap * size_of(MathStyle::Script) : 0;
            case Pairs: return before && inner && c % 2 == 0 ? kPairGap * size : 0;
            case None: return 0;
            case Cases: return c > 1 ? (inner ? kColumnGap * size : 0) : !before && inner ? kCasesGap * size : 0;
        }
        return 0;
    };
    std::vector<float> lefts(widths.size());
    for (size_t c = 0; c < columns.size(); c++) {
        add_column_lines(columns[c].lines_before);
        if (c >= widths.size()) continue;
        x += gap_beside(c, true);
        lefts[c] = x;
        x += widths[c] + gap_beside(c, false);
    }
    add_column_lines(lines_after);

    const bool sides = a.columns == "rl" && (a.gaps == MathArray::Gaps::Pairs || a.gaps == MathArray::Gaps::None); // of equations
    for (const Cell &cell : cells) {
        const char alignment = sides ? (cell.column % 2 ? 'l' : 'r') : columns[cell.column].alignment;
        const float spare = widths[cell.column] - cell.placed.width;
        move(cell.placed, lefts[cell.column] + (alignment == 'l' ? 0 : alignment == 'r' ? spare : spare / 2), cell.baseline - top);
    }
    for (const RowLine &l : row_lines) array_line(l.y - top - line, x, line, l.dashed);
    const float above_lines = !row_lines.empty() && row_lines.front().y == 0 ? line : 0;
    return {.width = x, .height = top + above_lines, .depth = total - top, .from = from, .to = mark()};
}
