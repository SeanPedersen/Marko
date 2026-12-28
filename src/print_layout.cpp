// See print_layout.h.
#include "print_layout.h"
#include "platform/system.h"
#include "layout.h"
#include "pdf.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace {

constexpr float kMargin = 72, kPrintedTextSize = 11, kPrintedLineHeight = 1.5f;
constexpr float kScale = kPrintedTextSize / kTextSize; // points per logical pixel; the layout is made in the latter
constexpr float kChipPadding = 3, kChipRadius = 4, kChipHeight = 1.4f;

struct Strip { float top = 0, bottom = 0; bool stays_with_next = false; }; // never split between pages
struct PageRange { float top = 0, bottom = 0; };

// Lines of text, rows of a table, whole headings and pictures. The strips of a block cover all of it.
void add_strips(const Document &doc, const Layout &layout, size_t index, std::vector<Strip> &out) {
    const BlockLayout &place = layout.blocks[index];
    const Block &block = doc.blocks[index];
    const float bottom = place.y + place.height;
    if (block.kind == BlockKind::Heading) { out.push_back({place.y, bottom, true}); return; }
    const size_t first = out.size();
    if (block.kind == BlockKind::Table) {
        float top = place.y;
        for (uint32_t b = place.first_box; b < place.last_box; b++) {
            const Box &box = layout.boxes[b];
            if (box.role != Role::Border && box.role != Role::BorderStrong) continue; // the line below each row
            out.push_back({top, box.rect.y + box.rect.h, box.role == Role::BorderStrong});
            top = out.back().bottom;
        }
    } else {
        for (uint32_t r = place.first_run; r < place.last_run; r++) {
            const Run &run = layout.runs[r];
            if (run.marker) continue;
            if (out.size() > first && run.top < out.back().bottom) out.back().bottom = std::max(out.back().bottom, run.top + run.height);
            else out.push_back({run.top, run.top + run.height});
        }
    }
    if (out.size() == first) out.push_back({});
    out[first].top = place.y;
    for (size_t i = first; i + 1 < out.size(); i++) out[i].bottom = out[i + 1].top;
    out.back().bottom = bottom;
}

std::vector<PageRange> split_pages(const std::vector<Strip> &strips, float height) {
    std::vector<PageRange> pages;
    for (size_t i = 0; i < strips.size();) {
        size_t last = i;
        while (last + 1 < strips.size() && strips[last].stays_with_next && strips[last + 1].bottom - strips[i].top <= height) last++;
        if (pages.empty() || strips[last].bottom - pages.back().top > height) pages.push_back({strips[i].top, strips[i].top});
        pages.back().bottom = strips[last].bottom;
        i = last + 1;
    }
    if (pages.empty()) pages.push_back({});
    return pages;
}

class Printer {
public:
    Printer(const Document &doc, Fonts &fonts, const Layout &layout, float width, Pdf &pdf) : doc_(doc), fonts_(fonts), layout_(layout), width_(width), pdf_(pdf) {}

    void page(const PageRange &range) {
        range_ = range;
        for (size_t i = layout_.first_block_below(range.top); i < layout_.blocks.size() && layout_.blocks[i].y < range.bottom; i++) block(i);
    }

private:
    static constexpr const Theme &kTheme = kThemes[0];

    Rect on_page(const Rect &r) const { return {kMargin + r.x * kScale, kMargin + (r.y - range_.top) * kScale, r.w * kScale, r.h * kScale}; }

    void box(const Rect &r, float radius, Color color) { // cut where the page ends
        const float top = std::max(r.y, range_.top), bottom = std::min(r.y + r.h, range_.bottom);
        const bool cut = top > r.y || bottom < r.y + r.h;
        if (bottom > top) pdf_.fill(on_page({r.x, top, r.w, bottom - top}), cut ? 0 : radius * kScale, color);
    }

    void block(size_t index) {
        const BlockLayout &place = layout_.blocks[index];
        const Block &block = doc_.blocks[index];
        for (uint32_t b = place.first_box; b < place.last_box; b++) box(layout_.boxes[b].rect, layout_.boxes[b].radius, kTheme[layout_.boxes[b].role]);
        if (block.kind == BlockKind::Image) {
            const ImageRef &image = doc_.images[block.first];
            const float width = (float)image.width * place.height / (float)image.height;
            pdf_.image(image.path, on_page({(width_ - width) / 2, place.y, width, place.height}));
        }
        for (uint32_t r = place.first_run; r < place.last_run; r++) if (const float middle = layout_.runs[r].top + layout_.runs[r].height / 2; middle >= range_.top && middle < range_.bottom) run(layout_.runs[r]);
    }

    void run(const Run &run) {
        const Color color = kTheme[run.role];
        if (run.image != kNoImage) {
            if (run.end == run.begin) return;
            const ImageRef &image = doc_.images[run.image];
            const float height = run.width * (float)image.height / (float)image.width;
            pdf_.image(image.path, on_page({run.x, run.top + (run.height - height) / 2, run.width, height}));
        } else if (run.formula != kNoFormula) {
            if (run.end > run.begin) formula(doc_.formulas[run.formula], run, color);
        } else {
            if (run.chip) box({run.x - kChipPadding, run.top + (run.height - run.size * kChipHeight) / 2, run.width + 2 * kChipPadding, run.size * kChipHeight}, kChipRadius, kTheme[Role::CodeBackground]);
            letters(run, color);
            if (run.strike) box({run.x, run.baseline - run.size * 0.3f, run.width, 1}, 0, color);
        }
        if (run.link == kNoLink) return;
        if (run.image == kNoImage) box({run.x, run.baseline + run.size * 0.15f, run.width, 1}, 0, with_alpha(color, 0.35f));
        if (const std::string &address = doc_.links[run.link]; address.contains("://") || address.starts_with("mailto:")) pdf_.link(on_page({run.x, run.top, run.width, run.height}), address);
    }

    void formula(const Formula &formula, const Run &run, Color color) {
        const auto shown = [color](uint32_t own) { return own ? own : color; };
        for (const MathBar &bar : formula.bars) pdf_.fill(on_page({run.x + bar.x * run.size, run.baseline + bar.y * run.size, bar.width * run.size, bar.height * run.size}), 0, shown(bar.color));
        for (const MathGlyph &g : formula.glyphs) {
            const Rect at = on_page({run.x + g.x * run.size, run.baseline + g.y * run.size, 0, 0});
            pdf_.begin_text(math_face(g.font), g.size * run.size * kScale, shown(g.color), at.x, at.y);
            pdf_.letter(g.cp, at.x);
            pdf_.end_text();
        }
        for (const MathLine &l : formula.lines) {
            const Rect from = on_page({run.x + l.x0 * run.size, run.baseline + l.y0 * run.size, 0, 0}), to = on_page({run.x + l.x1 * run.size, run.baseline + l.y1 * run.size, 0, 0});
            pdf_.line(from.x, from.y, to.x, to.y, l.thickness * run.size * kScale, shown(l.color));
        }
    }

    void letters(const Run &run, Color color) {
        if (run.begin == run.end) return;
        const Rect start = on_page({run.x, run.baseline, 0, 0});
        pdf_.begin_text(run.face, run.size * kScale, color, start.x, start.y);
        float pen = run.x;
        char32_t previous = 0;
        for (uint32_t at = run.begin; at < run.end;) {
            const Decoded d = fonts_.next_char(std::string_view(doc_.text).substr(0, run.end), at);
            const float advance = char_advance(fonts_, run.face, run.size, d.cp, previous);
            if (d.cp == ' ' || d.cp == '\t' || (d.cp > ' ' && advance > 0)) pdf_.letter(d.cp == '\t' ? U' ' : d.cp, kMargin + (pen + kerning_shift(fonts_, run.face, run.size, d.cp, previous)) * kScale, std::string_view(doc_.text).substr(at, d.length));
            pen += advance;
            previous = d.cp;
            at += d.length;
        }
        pdf_.end_text();
    }

    const Document &doc_;
    Fonts &fonts_;
    const Layout &layout_;
    float width_;
    Pdf &pdf_;
    PageRange range_;
};

} // namespace

Paper usual_paper() {
    constexpr Paper kA4{595.28f, 841.89f}, kLetter{612, 792};
    return uses_letter_paper() ? kLetter : kA4;
}

std::string document_as_pdf(const Document &doc, Fonts &fonts, Typeface typeface, std::string_view title, Paper paper) {
    const float width = (paper.width - 2 * kMargin) / kScale, height = (paper.height - 2 * kMargin) / kScale;
    Document fitted = doc;
    for (ImageRef &image : fitted.images) if (image.width > 0 && (float)image.height * std::min(1.0f, width / (float)image.width) > height) { // higher than a page
        image.width = std::max(1, (int)((float)image.width * (height - 8) / (float)image.height));
        image.height = (int)height - 8;
    }
    const Layout layout = layout_document(fitted, fonts, {.x = 0, .width = width, .text_size = kTextSize, .line_height = kTextSize * kPrintedLineHeight, .typeface = typeface, .unit = 1});
    std::vector<Strip> strips;
    for (size_t i = 0; i < layout.blocks.size(); i++) add_strips(fitted, layout, i, strips);
    Pdf pdf(fonts, paper.width, paper.height);
    Printer printer(fitted, fonts, layout, width, pdf);
    for (const PageRange &range : split_pages(strips, height)) {
        pdf.new_page();
        printer.page(range);
    }
    return pdf.finish(title);
}
