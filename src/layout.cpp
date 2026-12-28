// Greedy line breaking with a rewind to the last break opportunity, plus block, list, quote and table placement.
#include "layout.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr float kUnlimited = std::numeric_limits<float>::max();
constexpr float kCodeSizeRatio = 0.88f, kTableSizeRatio = 0.92f;
constexpr float kHeadingScale[] = {1.9f, 1.5f, 1.25f, 1.1f, 1.0f, 0.95f};
constexpr float kHeadingLineHeight = 1.35f, kCodeLineHeight = 1.55f;
constexpr float kListIndentEm = 1.6f, kQuoteIndent = 18, kQuoteBarWidth = 3;
constexpr float kCodePadding = 14, kCornerRadius = 8, kCellPaddingX = 10, kCellPaddingY = 6;
constexpr float kMinColumnEm = 4;
constexpr int kTabColumns = 4;
constexpr float kPictureMargin = 2, kFormulaMargin = 3;

struct TextStyle {
    float size = 0, line_height = 0;
    bool bold = false;
    Role role = Role::Text;
    bool chips = true; // draw a background behind inline code
};

class Engine {
public:
    Engine(const Document &doc, Fonts &fonts, const LayoutStyle &style) : doc_(doc), fonts_(fonts), style_(style) {}

    Layout run() {
        out_.blocks.reserve(doc_.blocks.size());
        out_.runs.reserve(doc_.spans.size());
        for (const Block &b : doc_.blocks) {
            const bool first = out_.blocks.empty();
            y_ += first ? 0 : gap_before(b);
            BlockLayout place{.y = y_, .first_run = run_count(), .first_box = (uint32_t)out_.boxes.size()};
            place_block(b);
            place.height = y_ - place.y;
            place.last_run = run_count();
            if (b.quote_depth) quote_bars(b, place, first);
            place.last_box = (uint32_t)out_.boxes.size();
            out_.blocks.push_back(place);
            previous_ = &b;
        }
        out_.height = y_;
        return std::move(out_);
    }

private:
    struct Cursor { uint32_t span = 0, at = 0; };

    float px(float logical) const { return logical * style_.unit; }
    uint32_t run_count() const { return (uint32_t)out_.runs.size(); }

    float gap_before(const Block &b) const {
        if (b.kind == BlockKind::SourceLine) return 0;
        const float em = style_.text_size;
        if (b.kind == BlockKind::Heading) return em * (b.level <= 2 ? 1.6f : 1.2f);
        if (previous_ && previous_->kind == BlockKind::Heading) return em * 0.55f;
        return em * (b.tight ? 0.25f : 0.85f);
    }

    void place_block(const Block &b) {
        const float indent = b.quote_depth * px(kQuoteIndent) + b.list_depth * style_.text_size * kListIndentEm;
        const float x = style_.x + indent, width = std::max(style_.width - indent, style_.text_size * kMinColumnEm);
        TextStyle text{.size = style_.text_size, .line_height = style_.line_height, .role = b.quote_depth ? Role::Secondary : Role::Text};
        if (b.kind == BlockKind::Heading) {
            text.size *= kHeadingScale[std::clamp<int>(b.level, 1, 6) - 1];
            text.line_height = text.size * kHeadingLineHeight;
            text.bold = true;
        }
        if (b.kind == BlockKind::SourceLine) text.chips = false;
        if (b.marker_end > b.marker_begin) marker(b, x, text);
        switch (b.kind) {
            case BlockKind::Paragraph:
            case BlockKind::Heading:
            case BlockKind::SourceLine:
                y_ += flow(b.first, b.last, x, y_, width, text, is_displayed_formula(b) ? Align::Center : Align::Left);
                if (b.kind == BlockKind::Heading && b.level <= 2) {
                    y_ += px(6);
                    out_.boxes.push_back({{x, y_, width, std::max(1.0f, px(1))}, 0, Role::Border});
                    y_ += px(1);
                }
                break;
            case BlockKind::Code: code(b, x, width); break;
            case BlockKind::Rule:
                out_.boxes.push_back({{x, y_ + px(8), width, std::max(1.0f, px(1))}, 0, Role::BorderStrong});
                y_ += px(17);
                break;
            case BlockKind::Table: table(b, x, width); break;
            case BlockKind::Image: {
                const ImageRef &image = doc_.images[b.first];
                y_ += std::round(image.height * std::min(style_.unit, width / image.width));
                break;
            }
        }
    }

    bool is_displayed_formula(const Block &b) const {
        if (b.last != b.first + 1 || b.kind != BlockKind::Paragraph) return false;
        const uint16_t formula = doc_.spans[b.first].formula;
        return formula != kNoFormula && doc_.formulas[formula].display;
    }

    void marker(const Block &b, float x, const TextStyle &text) {
        const float em = style_.text_size;
        if (b.task != Task::None) {
            const float side = std::round(em * 0.95f), left = std::round(x - em * 1.4f), top = std::round(y_ + (text.line_height - side) / 2), line = std::max(1.0f, std::round(px(1.5f)));
            const bool done = b.task == Task::Done;
            out_.boxes.push_back({{left, top, side, side}, px(4), done ? Role::Accent : Role::Muted});
            out_.boxes.push_back({{left + line, top + line, side - 2 * line, side - 2 * line}, px(3), done ? Role::Accent : Role::Canvas});
            if (done) out_.boxes.push_back({{left + side * 0.3f, top + side * 0.3f, side * 0.4f, side * 0.4f}, side, Role::Canvas});
            return;
        }
        const float width = measure(b.marker_begin, b.marker_end, face(false, false), em);
        out_.runs.push_back({.begin = b.marker_begin, .end = b.marker_end, .x = x - width - em * 0.45f, .baseline = y_ + fonts_.baseline(face(false, false), em, style_.line_height),
                             .width = width, .size = em, .top = y_, .height = style_.line_height, .face = face(false, false), .role = Role::Muted, .marker = true});
    }

    void quote_bars(const Block &b, const BlockLayout &place, bool first) {
        const bool joined = !first && previous_ && previous_->quote_depth;
        const BlockLayout *before = joined ? &out_.blocks.back() : nullptr;
        const float top = before ? before->y + before->height : place.y;
        for (int depth = 0; depth < b.quote_depth; depth++)
            out_.boxes.push_back({{style_.x + depth * px(kQuoteIndent), top, px(kQuoteBarWidth), y_ - top}, px(1.5f), Role::Accent});
    }

    void code(const Block &b, float x, float width) {
        const float size = style_.text_size * kCodeSizeRatio, padding = px(kCodePadding), top = y_;
        const size_t background = out_.boxes.size();
        out_.boxes.push_back({});
        y_ += padding + flow(b.first, b.last, x + padding, y_ + padding, width - 2 * padding, {.size = size, .line_height = size * kCodeLineHeight, .role = Role::Text, .chips = false}, Align::Left) + padding;
        out_.boxes[background] = {{x, top, width, y_ - top}, px(kCornerRadius), Role::CodeBackground};
    }

    // Columns keep their natural width when they fit; otherwise wide ones shrink first.
    std::vector<float> column_widths(std::span<const Cell> cells, uint32_t columns, float available, const TextStyle &text) {
        std::vector<float> widths(columns, 0);
        const float padding = 2 * px(kCellPaddingX);
        for (size_t i = 0; i < cells.size(); i++) {
            const uint32_t mark = run_count();
            TextStyle cell_style = text;
            cell_style.bold = cells[i].header;
            flow(cells[i].first_span, cells[i].last_span, 0, 0, kUnlimited, cell_style, Align::Left);
            float right = 0;
            for (uint32_t r = mark; r < run_count(); r++) right = std::max(right, out_.runs[r].x + out_.runs[r].width);
            out_.runs.resize(mark);
            widths[i % columns] = std::max(widths[i % columns], std::ceil(right) + padding + 1);
        }
        float low = 0, high = available;
        const auto total = [&](float cap) { float sum = 0; for (const float w : widths) sum += std::min(w, cap); return sum; };
        if (total(kUnlimited) <= available) return widths;
        for (int i = 0; i < 24; i++) { const float middle = (low + high) / 2; (total(middle) <= available ? low : high) = middle; }
        for (float &w : widths) w = std::floor(std::min(w, low));
        return widths;
    }

    void table(const Block &b, float x, float width) {
        const auto cells = std::span(doc_.cells).subspan(b.first, b.last - b.first);
        if (!b.columns || cells.empty()) return;
        const TextStyle text{.size = style_.text_size * kTableSizeRatio, .line_height = style_.line_height * kTableSizeRatio * 0.92f};
        const auto widths = column_widths(cells, b.columns, width, text);
        float table_width = 0;
        for (const float w : widths) table_width += w;
        const float line = std::max(1.0f, std::round(px(1)));
        for (size_t row = 0; row < cells.size(); row += b.columns) {
            const float top = y_;
            const size_t background = out_.boxes.size();
            if (cells[row].header) out_.boxes.push_back({});
            float left = x, height = text.line_height;
            for (size_t c = 0; c < b.columns && row + c < cells.size(); c++) {
                const Cell &cell = cells[row + c];
                TextStyle cell_style = text;
                cell_style.bold = cell.header;
                height = std::max(height, flow(cell.first_span, cell.last_span, left + px(kCellPaddingX), top + px(kCellPaddingY), widths[c] - 2 * px(kCellPaddingX), cell_style, cell.align));
                left += widths[c];
            }
            y_ = std::round(top + height + 2 * px(kCellPaddingY));
            if (cells[row].header) out_.boxes[background] = {{x, top, table_width, y_ - top}, px(4), Role::CodeBackground};
            out_.boxes.push_back({{x, y_ - line, table_width, line}, 0, cells[row].header ? Role::BorderStrong : Role::Border});
        }
    }

    float measure(uint32_t begin, uint32_t end, Face face, float size) {
        float width = 0;
        char32_t previous = 0;
        const std::string_view piece = std::string_view(doc_.text).substr(0, end);
        for (uint32_t at = begin; at < end;) {
            const Decoded d = fonts_.next_char(piece, at);
            width += char_advance(fonts_, face, size, d.cp, previous);
            previous = d.cp;
            at += d.length;
        }
        return width;
    }

    Face face(bool bold, bool italic) const {
        static constexpr Face kFaces[][4] = { // regular, bold, italic, both
            {Face::Sans, Face::Bold, Face::Italic, Face::BoldItalic}, {Face::Serif, Face::SerifBold, Face::SerifItalic, Face::SerifBoldItalic}, {Face::Mono, Face::MonoBold, Face::Mono, Face::MonoBold}};
        return kFaces[(size_t)style_.typeface][(italic ? 2 : 0) + (bold ? 1 : 0)];
    }

    Face face_of(const Span &s, bool bold) const {
        bold |= (s.style & kBold) != 0;
        if (s.style & kCode) return bold ? Face::MonoBold : Face::Mono;
        return face(bold, (s.style & kItalic) != 0);
    }

    static Role role_of(const Span &s, const TextStyle &text) {
        if (s.style & kMuted) return Role::Muted;
        if (s.style & kString) return Role::String;
        if (s.style & kNumber) return Role::Number;
        if (s.style & kKeyword) return Role::Accent;
        if (s.link != kNoLink) return Role::Accent;
        return (s.style & kCode) && text.chips ? Role::CodeText : text.role;
    }

    // Lays out spans [first, last) from (x, y) and returns the height used.
    float flow(uint32_t first, uint32_t last, float x, float y, float width, const TextStyle &text, Align align) {
        if (first >= last) return text.line_height;
        Cursor at{first, doc_.spans[first].begin};
        const float top = y;
        while (at.span < last) {
            const uint32_t line_start = run_count();
            const Cursor start = at;
            float used = 0;
            at = line(at, last, width, text, used);
            if (run_count() == line_start) { // empty lines still need a place for the caret
                const Face face = face_of(doc_.spans[start.span], text.bold);
                out_.runs.push_back({.begin = start.at, .end = start.at, .size = text.size, .face = face, .role = text.role});
            }
            const Face own = face(false, false);
            const float ascent = fonts_.baseline(own, text.size, text.line_height), descent = text.line_height - ascent;
            float up = ascent, down = descent; // room above and below the baseline
            for (uint32_t i = line_start; i < run_count(); i++) if (const Run &r = out_.runs[i]; r.formula != kNoFormula) {
                up = std::max(up, std::ceil(doc_.formulas[r.formula].height * r.size + px(kFormulaMargin)));
                down = std::max(down, std::ceil(doc_.formulas[r.formula].depth * r.size + px(kFormulaMargin)));
            }
            float height = up + down;
            for (uint32_t i = line_start; i < run_count(); i++) if (const Run &r = out_.runs[i]; r.image != kNoImage) height = std::max(height, std::ceil(r.width * picture_ratio(r.image) + 2 * px(kPictureMargin)));
            const float shift = align == Align::Left || width == kUnlimited ? 0 : (width - used) * (align == Align::Center ? 0.5f : 1.0f);
            for (uint32_t i = line_start; i < run_count(); i++) {
                Run &r = out_.runs[i];
                r.x += x + shift;
                r.top = y;
                r.height = height;
                r.baseline = y + (height - up - down) / 2 + up;
            }
            y += height;
        }
        return y - top;
    }

    float picture_ratio(uint16_t image) const { return (float)doc_.images[image].height / (float)doc_.images[image].width; }

    // Emits the runs of one line and returns where the next one starts.
    Cursor line(Cursor at, uint32_t last, float width, const TextStyle &text, float &used) {
        struct Break { Cursor next; uint32_t runs = 0, end = 0; float pen = 0; } brk;
        const uint32_t line_start = run_count();
        float pen = 0;
        char32_t previous = 0;
        uint32_t open_span = UINT32_MAX;
        auto close_at = [&](float position) { if (run_count() > line_start) out_.runs.back().width = position - out_.runs.back().x; };
        while (true) {
            if (at.at >= doc_.spans[at.span].end) {
                if (++at.span >= last) break;
                at.at = doc_.spans[at.span].begin;
                continue;
            }
            const Span &span = doc_.spans[at.span];
            const Decoded d = fonts_.next_char(std::string_view(doc_.text).substr(0, span.end), at.at);
            const bool picture = span.image != kNoImage;
            const Formula *const formula = span.formula != kNoFormula ? &doc_.formulas[span.formula] : nullptr;
            if (d.cp == '\n') { at.at += d.length; break; }
            if (open_span != at.span) {
                close_at(pen);
                open_span = at.span;
                previous = 0;
                const bool chip = (span.style & kCode) && text.chips;
                const float formula_size = !formula ? 0 : std::min(text.size * kFormulaScale, formula->width > 0 ? width / formula->width : kUnlimited); // shrinks to fit
                out_.runs.push_back({.begin = at.at, .end = at.at, .x = pen, .width = picture ? std::min(px((float)doc_.images[span.image].width), width) : formula ? formula->width * formula_size : 0, .size = formula ? formula_size : text.size * (chip ? kCodeSizeRatio : 1.0f), .link = span.link, .image = span.image, .formula = span.formula, .face = face_of(span, text.bold),
                                     .role = role_of(span, text), .strike = (span.style & kStrike) != 0, .chip = chip});
            }
            Run &run = out_.runs.back();
            const float advance = run_advance(fonts_, run, d.cp, previous);
            const bool space = d.cp == ' ' || d.cp == '\t';
            if (!space && previous && breaks_anywhere(d.cp) && !forbids_line_start(d.cp)) brk = {at, run_count(), at.at, pen};
            if (!space && pen + advance > width && pen > 0) {
                if (brk.runs) {
                    out_.runs.resize(brk.runs);
                    out_.runs.back().end = brk.end;
                    close_at(brk.pen);
                    used = brk.pen;
                    return brk.next;
                }
                close_at(pen);
                used = pen;
                return at;
            }
            const float before = pen;
            pen += advance;
            at.at += d.length;
            run.end = at.at;
            if (space) brk = {at, run_count(), at.at, before};
            previous = d.cp;
        }
        close_at(pen);
        used = pen;
        return at;
    }

    const Document &doc_;
    Fonts &fonts_;
    const LayoutStyle &style_;
    Layout out_;
    const Block *previous_ = nullptr;
    float y_ = 0;
};

} // namespace

float char_advance(Fonts &fonts, Face face, float size, char32_t cp, char32_t previous) {
    if (cp == '\t') return kTabColumns * fonts.advance(face, size, ' ');
    return is_zero_width(cp) ? 0 : fonts.advance(face, size, cp, previous);
}

float kerning_shift(Fonts &fonts, Face face, float size, char32_t cp, char32_t previous) { return cp > ' ' && previous > ' ' ? char_advance(fonts, face, size, cp, previous) - char_advance(fonts, face, size, cp, 0) : 0; }

float run_advance(Fonts &fonts, const Run &run, char32_t cp, char32_t previous) {
    return run.image != kNoImage || run.formula != kNoFormula ? run.width : char_advance(fonts, run.face, run.size, cp, previous);
}

Layout layout_document(const Document &doc, Fonts &fonts, const LayoutStyle &style) {
    if (!doc.formulas.empty()) fonts.load_math();
    return Engine(doc, fonts, style).run();
}

size_t Layout::first_block_below(float y) const {
    return (size_t)(std::ranges::partition_point(blocks, [&](const BlockLayout &b) { return b.y + b.height <= y; }) - blocks.begin());
}

float text_x(const Document &doc, Fonts &fonts, const Run &run, uint32_t offset) {
    float x = run.x;
    char32_t previous = 0;
    const std::string_view piece = std::string_view(doc.text).substr(0, run.end);
    for (uint32_t at = run.begin; at < std::min(offset, run.end);) {
        const Decoded d = fonts.next_char(piece, at);
        x += run_advance(fonts, run, d.cp, previous);
        previous = d.cp;
        at += d.length;
    }
    return x;
}

uint32_t offset_at(const Document &doc, const Layout &layout, Fonts &fonts, float x, float y) {
    if (layout.runs.empty()) return 0;
    const size_t block = std::min(layout.first_block_below(y), layout.blocks.size() - 1);
    const Run *best = nullptr;
    float best_distance = kUnlimited;
    for (size_t b = block > 0 ? block - 1 : 0; b < std::min(block + 2, layout.blocks.size()); b++) {
        for (uint32_t i = layout.blocks[b].first_run; i < layout.blocks[b].last_run; i++) {
            const Run &r = layout.runs[i];
            const float dy = std::max({r.top - y, y - (r.top + r.height), 0.0f}), dx = std::max({r.x - x, x - (r.x + r.width), 0.0f});
            const float distance = dy * 1000 + dx; // the right line matters more than the right column
            if (distance < best_distance) { best_distance = distance; best = &r; }
        }
    }
    if (!best) return 0;
    float left = best->x;
    char32_t previous = 0;
    const std::string_view piece = std::string_view(doc.text).substr(0, best->end);
    for (uint32_t at = best->begin; at < best->end;) {
        const Decoded d = fonts.next_char(piece, at);
        const float advance = run_advance(fonts, *best, d.cp, previous);
        if (x < left + advance / 2) return at;
        left += advance;
        previous = d.cp;
        at += d.length;
    }
    const auto next = (size_t)(best - layout.runs.data()) + 1;
    const bool wrapped = next < layout.runs.size() && layout.runs[next].begin == best->end && layout.runs[next].top > best->top;
    return wrapped && best->end > best->begin ? (uint32_t)previous_char(doc.text, best->end) : best->end; // stay on this line
}
