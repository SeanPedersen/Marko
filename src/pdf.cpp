// See pdf.h.
#include "pdf.h"
#include "deflate.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <optional>

namespace {

constexpr size_t kLettersPerFont = 256;
constexpr float kPrintDpi = 300, kPointsPerInch = 72;
constexpr size_t kMaxJpegBytes = 64u << 20;
constexpr size_t kNoFont = (size_t)-1;

template <typename... T> std::string format(const char *pattern, T... values) {
    char buffer[256];
    const int length = snprintf(buffer, sizeof buffer, pattern, values...);
    return {buffer, (size_t)std::clamp(length, 0, (int)sizeof buffer - 1)};
}

void append_utf16(std::string &hex, char32_t cp) {
    if (cp >= 0x10000) hex += format("%04X%04X", 0xD800 + (unsigned)((cp - 0x10000) >> 10), 0xDC00 + (unsigned)((cp - 0x10000) & 0x3FF));
    else hex += format("%04X", (unsigned)cp);
}

void append_utf16(std::string &hex, std::string_view text) {
    for (size_t at = 0; at < text.size();) {
        const Decoded d = decode_utf8(text, at);
        append_utf16(hex, d.cp);
        at += d.length;
    }
}

std::string escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '(' || c == ')' || c == '\\') out += '\\';
        if ((unsigned char)c >= ' ') out += c;
    }
    return out;
}

struct Jpeg { std::string data; int width = 0, height = 0, channels = 0; };

// JPEG files go into the PDF as they are.
std::optional<Jpeg> read_jpeg(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    char start[2] = {};
    if (!file.read(start, 2) || (uint8_t)start[0] != 0xFF || (uint8_t)start[1] != 0xD8) return {};
    Jpeg out;
    file.seekg(0, std::ios::end);
    const auto size = file.tellg();
    if (size <= 0 || (size_t)size > kMaxJpegBytes) return {};
    out.data.resize((size_t)size);
    file.seekg(0);
    if (!file.read(out.data.data(), size)) return {};
    const auto byte = [&](size_t at) { return (int)(uint8_t)out.data[at]; };
    for (size_t at = 2; at + 9 < out.data.size() && byte(at) == 0xFF;) {
        const int marker = byte(at + 1);
        if (marker == 0xFF) { at++; continue; }
        if (marker >= 0xC0 && marker <= 0xC2) { // the frame headers that every reader knows
            out.height = byte(at + 5) << 8 | byte(at + 6);
            out.width = byte(at + 7) << 8 | byte(at + 8);
            out.channels = byte(at + 9);
            const bool usable = byte(at + 4) == 8 && out.width > 0 && out.height > 0 && (out.channels == 1 || out.channels == 3);
            return usable ? std::optional(std::move(out)) : std::nullopt;
        }
        at += 2 + (size_t)(byte(at + 2) << 8 | byte(at + 3));
    }
    return {};
}

// Each row as differences to the pixel on the left, which compresses much better.
std::string filtered_rows(const Bitmap &bitmap) {
    constexpr char kSubFilter = 1;
    constexpr size_t kChannels = 3;
    std::string out;
    out.reserve((size_t)bitmap.h * ((size_t)bitmap.w * kChannels + 1));
    for (int y = 0; y < bitmap.h; y++) {
        out += kSubFilter;
        uint8_t left[kChannels] = {};
        for (int x = 0; x < bitmap.w; x++) {
            const uint32_t p = bitmap.argb[(size_t)y * bitmap.w + x], alpha = p >> 24;
            for (size_t c = 0; c < kChannels; c++) {
                const uint32_t value = p >> (16 - 8 * c) & 0xFF;
                const auto on_white = (uint8_t)((value * alpha + 255 * (255 - alpha) + 127) / 255);
                out += (char)(uint8_t)(on_white - left[c]);
                left[c] = on_white;
            }
        }
    }
    return out;
}

} // namespace

size_t Pdf::add(std::string object) {
    objects_.push_back(std::move(object));
    return objects_.size();
}

size_t Pdf::add_stream(std::string_view entries, std::string_view data, bool compress) {
    const std::string packed = compress ? zlib_compress(data) : std::string();
    const std::string_view body = compress ? std::string_view(packed) : data;
    return add("<<" + std::string(entries) + (compress ? "/Filter/FlateDecode" : "") + "/Length " + std::to_string(body.size()) + ">>\nstream\n" + std::string(body) + "\nendstream");
}

// ---- Drawing ----

void Pdf::new_page() {
    pages_.emplace_back();
    pages_.back().content = format("1 0 0 -1 0 %.2f cm\n", height_); // from now on, y grows downwards
    font_ = kNoFont;
}

void Pdf::set_color(Color color) {
    const float alpha = (float)(color >> 24) / 255;
    const auto channel = [&](int shift) { return ((float)(color >> shift & 0xFF) / 255) * alpha + 1 - alpha; }; // on white paper
    pages_.back().content += format("%.3f %.3f %.3f rg\n", channel(16), channel(8), channel(0));
}

void Pdf::fill(const Rect &r, float radius, Color color) {
    if (r.w <= 0 || r.h <= 0) return;
    set_color(color);
    std::string &out = pages_.back().content;
    radius = std::min({radius, r.w / 2, r.h / 2});
    if (radius <= 0) { out += format("%.2f %.2f %.2f %.2f re f\n", r.x, r.y, r.w, r.h); return; }
    constexpr float kArc = 0.5523f; // control points that make a cubic curve a quarter circle
    const float c = radius * (1 - kArc), x1 = r.x + r.w, y1 = r.y + r.h;
    out += format("%.2f %.2f m %.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c\n", r.x + radius, r.y, x1 - radius, r.y, x1 - c, r.y, x1, r.y + c, x1, r.y + radius);
    out += format("%.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c\n", x1, y1 - radius, x1, y1 - c, x1 - c, y1, x1 - radius, y1);
    out += format("%.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c\n", r.x + radius, y1, r.x + c, y1, r.x, y1 - c, r.x, y1 - radius);
    out += format("%.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c f\n", r.x, r.y + radius, r.x, r.y + c, r.x + c, r.y, r.x + radius, r.y);
}

void Pdf::line(float x0, float y0, float x1, float y1, float thickness, Color color) { // a thin filled shape, so that one colour is enough
    const float length = std::hypot(x1 - x0, y1 - y0);
    if (length <= 0) return;
    const float across_x = (y1 - y0) / length * thickness / 2, across_y = (x0 - x1) / length * thickness / 2;
    set_color(color);
    pages_.back().content += format("%.2f %.2f m %.2f %.2f l %.2f %.2f l %.2f %.2f l f\n", x0 + across_x, y0 + across_y, x1 + across_x, y1 + across_y, x1 - across_x, y1 - across_y, x0 - across_x, y0 - across_y);
}

void Pdf::link(const Rect &r, std::string_view address) {
    pages_.back().links += format("<</Type/Annot/Subtype/Link/Border[0 0 0]/Rect[%.2f %.2f %.2f %.2f]/A<</S/URI/URI(", r.x, height_ - r.y - r.h, r.x + r.w, height_ - r.y) + escaped(address) + ")>>>>";
}

size_t Pdf::add_bitmap(const Bitmap &bitmap) {
    if (bitmap.argb.empty()) return 0;
    return add_stream(format("/Type/XObject/Subtype/Image/Width %d/Height %d/BitsPerComponent 8/ColorSpace/DeviceRGB/DecodeParms<</Predictor 15/Colors 3/Columns %d>>", bitmap.w, bitmap.h, bitmap.w), filtered_rows(bitmap));
}

size_t Pdf::add_image(const std::string &path, const Rect &area) {
    if (const auto jpeg = read_jpeg(path))
        return add_stream(format("/Type/XObject/Subtype/Image/Width %d/Height %d/BitsPerComponent 8/ColorSpace/%s/Filter/DCTDecode", jpeg->width, jpeg->height, jpeg->channels == 1 ? "DeviceGray" : "DeviceRGB"), jpeg->data, false);
    int width = 0, height = 0;
    const int most_wide = std::max(1, (int)std::lround(area.w / kPointsPerInch * kPrintDpi)), most_high = std::max(1, (int)std::lround(area.h / kPointsPerInch * kPrintDpi));
    if (!image_size(path, width, height)) return 0;
    if (is_vector_image(path) || width > most_wide || height > most_high) { width = most_wide; height = most_high; }
    const size_t object = add_bitmap(images_.get(path, width, height));
    images_.clear();
    return object;
}

void Pdf::place_picture(size_t object, const Rect &r) {
    if (object) pages_.back().content += format("q %.2f 0 0 %.2f %.2f %.2f cm/I%zu Do Q\n", r.w, -r.h, r.x, r.y + r.h, object);
}

void Pdf::image(const std::string &path, const Rect &r) {
    const std::string key = path + format("\n%.0fx%.0f", r.w, r.h);
    const auto known = pictures_.find(key);
    place_picture(known != pictures_.end() ? known->second : pictures_[key] = add_image(path, r), r);
}

// ---- Text ----

void Pdf::begin_text(Face face, float size, Color color, float x, float baseline) {
    set_color(color);
    face_ = face;
    size_ = size;
    baseline_ = baseline;
    pen_ = x;
    font_ = kNoFont;
    pages_.back().content += format("BT 1 0 0 -1 %.2f %.2f Tm\n", x, baseline);
}

void Pdf::select_font(size_t font) {
    std::string &out = pages_.back().content;
    if (in_string_) out += '>';
    if (in_array_) out += "]TJ\n";
    out += format("/F%zu %.3f Tf[", font, size_);
    font_ = font;
    in_array_ = true;
    in_string_ = false;
}

void Pdf::letter(char32_t cp, float x, std::string_view source) {
    constexpr float kNoticeable = 0.0015f; // of the text size
    const uint32_t glyph = fonts_.glyph_id(face_, cp);
    const auto [entry, is_new] = letter_index_.try_emplace((uint64_t)glyph << 32 | cp, (uint32_t)letters_.size());
    if (is_new) {
        std::string text;
        if (Fonts::is_sequence(cp)) text = source;
        else append_utf8(text, cp);
        letters_.push_back({glyph, std::move(text)});
    }
    if (fonts_.has_pictures(glyph)) picture_glyphs_.push_back({glyph, x});
    const size_t index = entry->second;
    if (index / kLettersPerFont != font_) select_font(index / kLettersPerFont);
    std::string &out = pages_.back().content;
    if (const float gap = (x - pen_) / size_; std::abs(gap) > kNoticeable) {
        if (in_string_) out += '>';
        in_string_ = false;
        const auto thousandths = (int)std::lround(-gap * 1000);
        out += std::to_string(thousandths);
        pen_ -= (float)thousandths / 1000 * size_;
    }
    if (!in_string_) out += '<';
    in_string_ = true;
    out += format("%02X", (unsigned)(index % kLettersPerFont));
    pen_ += std::round(fonts_.outline(glyph).advance * 1000) / 1000 * size_;
}

void Pdf::end_text() {
    std::string &out = pages_.back().content;
    if (in_string_) out += '>';
    if (in_array_) out += "]TJ\n";
    in_string_ = in_array_ = false;
    out += "ET\n";
    const float pixels = size_ / kPointsPerInch * kPrintDpi;
    for (const PlacedGlyph &placed : picture_glyphs_) {
        const PictureGlyph picture = fonts_.picture(placed.glyph, pixels);
        if (picture.png.empty()) continue;
        const Rect &box = picture.box;
        const auto [entry, is_new] = pictures_.try_emplace(format("glyph %u\n%.0f", placed.glyph, pixels));
        if (is_new) entry->second = add_bitmap(decode_picture(picture.png, (int)std::lround(box.w * pixels), (int)std::lround(box.h * pixels)));
        place_picture(entry->second, {placed.x + box.x * size_, baseline_ + box.y * size_, box.w * size_, box.h * size_});
    }
    picture_glyphs_.clear();
}

size_t Pdf::add_font(size_t first) {
    const size_t count = std::min(kLettersPerFont, letters_.size() - first);
    std::string shapes, names, widths, texts;
    for (size_t i = 0; i < count; i++) {
        const Letter &letter = letters_[first + i];
        const GlyphOutline &glyph = fonts_.outline(letter.glyph);
        const auto at = [](float v) { return (int)std::lround(v * 1000); };
        std::string shape = format("%d 0 %d %d %d %d d1\n", at(glyph.advance), at(glyph.x0), at(glyph.y0), at(glyph.x1), at(glyph.y1));
        for (const GlyphOutline::Step &s : glyph.steps) {
            if (s.kind == GlyphOutline::Step::Curve) shape += format("%d %d %d %d %d %d c\n", at(s.ax), at(s.ay), at(s.bx), at(s.by), at(s.x), at(s.y));
            else shape += format("%d %d %c\n", at(s.x), at(s.y), s.kind == GlyphOutline::Step::Move ? 'm' : 'l');
        }
        if (!glyph.steps.empty()) shape += "f\n";
        shapes += format("/g%zu %zu 0 R", i, add_stream("", shape));
        names += format("/g%zu", i);
        widths += format("%d ", at(glyph.advance));
        texts += format("<%02X><", (unsigned)i);
        append_utf16(texts, std::string_view(letter.text));
        texts += ">\n";
    }
    std::string map = "/CIDInit/ProcSet findresource begin\n12 dict begin\nbegincmap\n/CMapName/Letters def\n/CMapType 2 def\n1 begincodespacerange\n<00><FF>\nendcodespacerange\n";
    constexpr size_t kMaxEntries = 100; // in one section
    for (size_t i = 0, line = 0; i < count; i += kMaxEntries) {
        const size_t entries = std::min(kMaxEntries, count - i);
        size_t end = line;
        for (size_t n = 0; n < entries; n++) end = texts.find('\n', end) + 1;
        map += std::to_string(entries) + " beginbfchar\n" + texts.substr(line, end - line) + "endbfchar\n";
        line = end;
    }
    const size_t to_unicode = add_stream("", map + "endcmap\nend\nend\n");
    return add("<</Type/Font/Subtype/Type3/FontBBox[0 0 0 0]/FontMatrix[.001 0 0 .001 0 0]/Resources<<>>/FirstChar 0/LastChar " + std::to_string(count - 1) +
               "/Widths[" + widths + "]/CharProcs<<" + shapes + ">>/Encoding<</Type/Encoding/Differences[0" + names + "]>>/ToUnicode " + std::to_string(to_unicode) + " 0 R>>");
}

// ---- The file ----

std::string Pdf::finish(std::string_view title) {
    std::string fonts, pictures, kids;
    for (size_t first = 0; first < letters_.size(); first += kLettersPerFont) fonts += format("/F%zu %zu 0 R", first / kLettersPerFont, add_font(first));
    for (const auto &[key, object] : pictures_) if (object) pictures += format("/I%zu %zu 0 R", object, object);
    const size_t resources = add("<</Font<<" + fonts + ">>/XObject<<" + pictures + ">>>>"), tree = reserve();
    for (const Page &page : pages_) {
        const size_t content = add_stream("", page.content);
        kids += std::to_string(add(format("<</Type/Page/Parent %zu 0 R/MediaBox[0 0 %.2f %.2f]/Resources %zu 0 R/Contents %zu 0 R/Annots[", tree, width_, height_, resources, content) + page.links + "]>>")) + " 0 R ";
    }
    objects_[tree - 1] = "<</Type/Pages/Count " + std::to_string(pages_.size()) + "/Kids[" + kids + "]>>";
    const size_t catalog = add(format("<</Type/Catalog/Pages %zu 0 R>>", tree));
    std::string name = "FEFF";
    append_utf16(name, title);
    const size_t info = add("<</Title<" + name + ">/Producer(Marko)>>");

    std::string out = "%PDF-1.5\n%\xE2\xE3\xCF\xD3\n", table;
    for (size_t i = 0; i < objects_.size(); i++) {
        table += format("%010zu 00000 n \n", out.size());
        out += std::to_string(i + 1) + " 0 obj\n" + objects_[i] + "\nendobj\n";
        std::string().swap(objects_[i]);
    }
    const size_t table_at = out.size();
    out += format("xref\n0 %zu\n0000000000 65535 f \n", objects_.size() + 1) + table;
    out += format("trailer\n<</Size %zu/Root %zu 0 R/Info %zu 0 R>>\nstartxref\n%zu\n%%%%EOF\n", objects_.size() + 1, catalog, info, table_at);
    return out;
}
