// Font files are memory-mapped, so only the pages actually used occupy RAM.
#include "font.h"
#include "images.h"
#include "ligatures.h"
#include "math_fonts.h"
#include "platform/font_files.h"
#include "platform/mapped_file.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <span>
#include <utility>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb/stb_truetype.h"

namespace fs = std::filesystem;

namespace {

struct Style { bool bold = false, italic = false; };

// A collection holds a family's weights and widths in no fixed order; this finds the one of normal width that comes closest.
int font_in_collection(const unsigned char *data, Style wanted) {
    constexpr int kRegularWeight = 400, kBoldWeight = 700, kNormalWidth = 5, kWrongStyle = 10000;
    auto *bytes = const_cast<unsigned char *>(data); // stb_truetype only reads it
    int best = 0, best_distance = std::numeric_limits<int>::max();
    for (int i = 0; i < stbtt_GetNumberOfFonts(data); i++) {
        const auto offset = (stbtt_uint32)stbtt_GetFontOffsetForIndex(data, i);
        const stbtt_uint32 os2 = stbtt__find_table(bytes, offset, "OS/2");
        if (!os2) continue;
        const int weight = ttUSHORT(bytes + os2 + 4), width = ttUSHORT(bytes + os2 + 6);
        const bool italic = ttUSHORT(bytes + os2 + 62) & 1;
        const int distance = std::abs(weight - (wanted.bold ? kBoldWeight : kRegularWeight)) + (width != kNormalWidth ? kWrongStyle : 0) + (italic != wanted.italic ? kWrongStyle : 0);
        if (distance < best_distance) { best = i; best_distance = distance; }
    }
    return best;
}

// stb_truetype rejects fonts that only have pictures, after it has found all tables but these.
bool init_without_outlines(stbtt_fontinfo &info, size_t cmap, size_t maxp) {
    constexpr int kNoOutlines = 2; // an unknown format of the table of outlines, so that every glyph counts as empty
    constexpr int kUnicodeFull = 10;
    if (!cmap || !maxp || !info.head || !info.hhea || !info.hmtx) return false;
    info.numGlyphs = ttUSHORT(info.data + maxp + 4);
    info.indexToLocFormat = kNoOutlines;
    info.svg = -1;
    for (int i = 0; i < ttUSHORT(info.data + cmap + 2); i++) {
        stbtt_uint8 *record = info.data + cmap + 4 + 8 * i;
        if (ttUSHORT(record) == STBTT_PLATFORM_ID_MICROSOFT && ttUSHORT(record + 2) == kUnicodeFull) info.index_map = (int)(cmap + ttULONG(record + 4));
    }
    return info.index_map != 0;
}

} // namespace

struct Fonts::File {
    MappedFile mapped; // unused for fonts inside the program
    std::span<const unsigned char> bytes;
    stbtt_fontinfo info{};
    float unit_scale = 0; // pixels per font unit at size 1
    float ascent = 0, descent = 0;
    PictureTables pictures;
    size_t substitutions = 0; // where the GSUB table starts, 0 if there is none

    static std::unique_ptr<File> open(const std::string &path, int index, Style style) {
        auto file = std::make_unique<File>();
        file->mapped = MappedFile(path);
        file->bytes = {file->mapped.data(), file->mapped.size()};
        return file->read(index, style) ? std::move(file) : nullptr;
    }

    static std::unique_ptr<File> open(std::span<const unsigned char> embedded) {
        auto file = std::make_unique<File>();
        file->bytes = embedded;
        return file->read(0, {}) ? std::move(file) : nullptr;
    }

    bool read(int index, Style style) {
        const unsigned char *data = bytes.data();
        if (!data) return false;
        const bool collection = stbtt_GetNumberOfFonts(data) > 1;
        int offset = stbtt_GetFontOffsetForIndex(data, !collection ? 0 : index == kMatchStyle ? font_in_collection(data, style) : index);
        if (offset < 0) offset = stbtt_GetFontOffsetForIndex(data, 0);
        if (offset < 0) return false;
        const auto table = [&](const char *tag) { return (size_t)stbtt__find_table(const_cast<unsigned char *>(data), (stbtt_uint32)offset, tag); };
        pictures = {.sbix = table("sbix"), .cblc = table("CBLC"), .cbdt = table("CBDT")};
        substitutions = table("GSUB");
        if (!stbtt_InitFont(&info, data, offset) && !(pictures.any() && init_without_outlines(info, table("cmap"), table("maxp")))) return false;
        int ascent_units = 0, descent_units = 0, gap = 0;
        stbtt_GetFontVMetrics(&info, &ascent_units, &descent_units, &gap);
        unit_scale = stbtt_ScaleForMappingEmToPixels(&info, 1.0f);
        ascent = ascent_units * unit_scale;
        descent = -descent_units * unit_scale;
        return true;
    }
};

namespace {

constexpr int16_t kKernUnknown = std::numeric_limits<int16_t>::min();
constexpr int kSubpixelSteps = 4;
constexpr float kSizeSteps = 8.0f;
constexpr size_t kGlyphBlockBytes = 64 * 1024, kMaxGlyphBlocks = 16;

using FontIndex = std::unordered_map<std::string, std::string>; // file name -> path

const FontFiles &files_for(size_t face) {
    const SystemFonts &fonts = system_fonts();
    if (face < (size_t)Face::Mono) return fonts.sans[face];
    if (face < (size_t)Face::Serif) return fonts.mono[face - (size_t)Face::Mono];
    return fonts.serif[face - (size_t)Face::Serif];
}

FontIndex index_font_files() {
    const SystemFonts &fonts = system_fonts();
    std::vector<std::string> wanted;
    const auto want = [&](const FontFiles &files) { for (const FontFile &file : files) wanted.push_back(file.name); };
    for (size_t face = 0; face < (size_t)Face::Math; face++) want(files_for(face));
    want(fonts.fallback);
    want(fonts.fallback_bold);
    want(fonts.emoji);
    FontIndex index;
    for (const std::string &root : fonts.directories) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().generic_string();
            const auto match = std::ranges::find_if(wanted, [&](const std::string &w) { return equal_ignoring_ascii_case(w, name); }); // Windows writes them in either case
            if (match != wanted.end()) index.try_emplace(*match, it->path().generic_string());
        }
    }
    return index;
}

bool is_bold(Face f) { return f == Face::Bold || f == Face::BoldItalic || f == Face::MonoBold || f == Face::SerifBold || f == Face::SerifBoldItalic; }
bool is_italic(Face f) { return f == Face::Italic || f == Face::BoldItalic || f == Face::SerifItalic || f == Face::SerifBoldItalic; }
bool is_mono(Face f) { return f == Face::Mono || f == Face::MonoBold; }

} // namespace

Fonts::Fonts() = default;
Fonts::~Fonts() = default;

int Fonts::open_file(const FontFile &font, Face face) {
    const auto path = index_.find(font.name);
    if (path == index_.end()) return -1;
    const Style style{.bold = is_bold(face), .italic = is_italic(face)};
    const std::string key = std::string(font.name) + (style.bold ? "b" : "") + (style.italic ? "i" : ""); // a collection is opened once per style
    if (const auto it = opened_.find(key); it != opened_.end()) return it->second;
    auto file = File::open(path->second, font.index, style);
    if (!file) return -1;
    files_.push_back(std::move(file));
    return opened_[key] = (uint8_t)(files_.size() - 1);
}

bool Fonts::load_face(size_t face) {
    int found = -1;
    for (const FontFile &font : files_for(face)) if ((found = open_file(font, (Face)face)) >= 0) break;
    primary_[face] = found >= 0 ? (uint8_t)found : primary_[0];
    return found >= 0;
}

bool Fonts::load(std::string &error) {
    index_ = index_font_files();
    for (size_t face = 0; face < (size_t)Face::Serif; face++) {
        if (load_face(face) || face > 0) continue;
        error = std::string("no usable font found; ") + system_fonts().advice;
        return false;
    }
    for (const FontFile &font : system_fonts().fallback_bold) if (const int f = open_file(font, Face::Bold); f >= 0) fallback_bold_.push_back((uint8_t)f);
    for (const FontFile &font : system_fonts().fallback) if (const int f = open_file(font, Face::Sans); f >= 0) fallback_.push_back((uint8_t)f);
    load_emoji();
    for (size_t face = 0; face < (size_t)Face::Serif; face++)
        for (char32_t cp = 0; cp < kAscii; cp++) ascii_[face][cp] = find((Face)face, cp);
    return true;
}

void Fonts::load_emoji() {
    for (const FontFile &font : system_fonts().emoji) {
        const int file = open_file(font, Face::Sans);
        if (file < 0 || !files_[(size_t)file]->pictures.any()) continue;
        emoji_ = (uint8_t)file;
        fallback_.push_back(*emoji_); // for symbols that no other font has
        return;
    }
}

void Fonts::load_serif() {
    if (std::exchange(serif_loaded_, true)) return;
    for (size_t face = (size_t)Face::Serif; face < (size_t)Face::Math; face++) {
        load_face(face);
        for (char32_t cp = 0; cp < kAscii; cp++) ascii_[face][cp] = find((Face)face, cp);
    }
}

void Fonts::load_math() {
    if (std::exchange(math_loaded_, true)) return;
    for (size_t font = 0; font < (size_t)MathFont::Count; font++) {
        const Face face = math_face((MathFont)font);
        auto file = File::open(math_font_file((MathFont)font));
        if (!file) continue;
        files_.push_back(std::move(file));
        primary_[(size_t)face] = (uint8_t)(files_.size() - 1);
        for (char32_t cp = 0; cp < kAscii; cp++) ascii_[(size_t)face][cp] = find(face, cp);
    }
}

Decoded Fonts::next_char(std::string_view text, size_t at) const {
    constexpr char32_t kFirstSymbol = 0x2000, kFirstIdeograph = 0x3400, kFirstPicture = 0x1F000, kFirstSelector = 0xFE00, kLastSelector = 0xFE0F, kTextStyle = 0xFE0E;
    constexpr unsigned char kSelectorLead = 0xEF; // the first byte of variation selectors
    constexpr size_t kMaxParts = 16;
    const auto byte_at = [&](size_t i) { return i < text.size() ? (unsigned char)text[i] : 0; };
    if (!emoji_ || (byte_at(at) < 0x80 && byte_at(at + 1) != kSelectorLead)) return decode_utf8(text, at); // nearly all text
    const Decoded first = decode_utf8(text, at);
    if ((first.cp >= 0x80 && first.cp < kFirstSymbol && byte_at(at + first.length) != kSelectorLead) || (first.cp >= kFirstIdeograph && first.cp < kFirstPicture)) return first;
    const size_t end = next_cluster(text, at);
    if (end == at + first.length) return first;

    std::array<uint16_t, kMaxParts> glyphs;
    std::array<size_t, kMaxParts> ends; // where each part stops, with the selector that follows it
    size_t parts = 0;
    for (size_t i = at; i < end && parts < kMaxParts;) {
        const Decoded d = decode_utf8(text, i);
        i += d.length;
        if (d.cp == kTextStyle) return first;
        if (d.cp >= kFirstSelector && d.cp <= kLastSelector) { if (parts) ends[parts - 1] = i; continue; } // fonts leave them out of their sequences
        const int glyph = stbtt_FindGlyphIndex(&files_[*emoji_]->info, (int)d.cp);
        if (!glyph) break;
        glyphs[parts] = (uint16_t)glyph;
        ends[parts++] = i;
    }
    if (!parts) return first;
    const File &font = *files_[*emoji_];
    const Ligature whole = find_ligature(font.bytes, font.substitutions, {glyphs.data(), parts});
    if (whole.length > 1) return {kSequence | whole.glyph, (uint32_t)(ends[whole.length - 1] - at)};
    const bool wants_picture = first.cp >= 0x80 && ends[0] > at + first.length;
    return wants_picture ? Decoded{kSequence | glyphs[0], (uint32_t)(ends[0] - at)} : first;
}

Fonts::Resolved Fonts::resolved_glyph(uint8_t file, int glyph) const {
    int advance = 0, bearing = 0;
    stbtt_GetGlyphHMetrics(&files_[file]->info, glyph, &advance, &bearing);
    return {file, (uint16_t)glyph, (uint16_t)std::max(advance, 0)};
}

Fonts::Resolved Fonts::find(Face face, char32_t cp) const {
    if (is_sequence(cp)) return resolved_glyph(*emoji_, (int)(cp & 0xFFFF));
    const auto in_file = [&](uint8_t f) { return resolved_glyph(f, stbtt_FindGlyphIndex(&files_[f]->info, (int)cp)); };
    if (emoji_ && is_emoji_by_default(cp)) if (const Resolved r = in_file(*emoji_); r.glyph) return r;
    const Resolved own = in_file(primary_[(size_t)face]);
    if (own.glyph || cp < ' ') return own;
    if (is_bold(face)) for (const uint8_t f : fallback_bold_) if (const Resolved r = in_file(f); r.glyph) return r;
    for (const uint8_t f : fallback_) if (const Resolved r = in_file(f); r.glyph) return r;
    return own;
}

Fonts::Resolved Fonts::resolve(Face face, char32_t cp) {
    if (cp < kAscii) return ascii_[(size_t)face][cp];
    const uint32_t key = (uint32_t)face << 24 | (uint32_t)cp;
    if (const auto it = resolved_.find(key); it != resolved_.end()) return it->second;
    return resolved_[key] = find(face, cp);
}

int Fonts::kerning(Face face, char32_t left, char32_t right) {
    auto &table = kerning_[(size_t)face];
    if (table.empty()) table.assign(kAscii * kAscii, kKernUnknown);
    int16_t &value = table[left * kAscii + right];
    if (value == kKernUnknown) {
        const Resolved l = resolve(face, left), r = resolve(face, right);
        value = l.file == r.file ? (int16_t)stbtt_GetGlyphKernAdvance(&files_[l.file]->info, l.glyph, r.glyph) : 0;
    }
    return value;
}

float Fonts::advance(Face face, float size, char32_t cp, char32_t previous) {
    const Resolved r = resolve(face, cp);
    int units = r.advance;
    if (previous > ' ' && previous < kAscii && cp > ' ' && cp < kAscii && !is_mono(face)) units += kerning(face, previous, cp);
    return units * files_[r.file]->unit_scale * size;
}

float Fonts::baseline(Face face, float size, float line_height) const {
    const File &f = *files_[primary_[(size_t)face]];
    return (line_height - (f.ascent + f.descent) * size) / 2 + f.ascent * size;
}

uint8_t *Fonts::allocate_pixels(size_t bytes) {
    bytes = (bytes + alignof(uint32_t) - 1) / alignof(uint32_t) * alignof(uint32_t);
    if (bytes > kGlyphBlockBytes) {
        glyph_blocks_.insert(glyph_blocks_.begin(), std::make_unique_for_overwrite<uint8_t[]>(bytes));
        return glyph_blocks_.front().get();
    }
    if (glyph_blocks_.empty() || glyph_block_used_ + bytes > kGlyphBlockBytes) {
        glyph_blocks_.push_back(std::make_unique_for_overwrite<uint8_t[]>(kGlyphBlockBytes));
        glyph_block_used_ = 0;
    }
    uint8_t *data = glyph_blocks_.back().get() + glyph_block_used_;
    glyph_block_used_ += bytes;
    return data;
}

void Glyph::draw(Canvas &canvas, int x, int baseline, Color color) const {
    if (picture.empty()) canvas.mask(mask, x + offset_x, baseline + offset_y, color);
    else canvas.image(picture, mask.w, mask.h, x + offset_x, baseline + offset_y);
}

bool Fonts::has_pictures(uint32_t glyph_id) const { return files_[glyph_id >> 16]->pictures.any(); }

PictureGlyph Fonts::picture(uint32_t glyph_id, float size) const {
    if (!has_pictures(glyph_id)) return {};
    const File &file = *files_[glyph_id >> 16];
    return find_picture_glyph({file.bytes.data(), file.bytes.size()}, file.pictures, glyph_id & 0xFFFF, (uint32_t)file.info.numGlyphs, size);
}

Glyph Fonts::draw_picture(const PictureGlyph &picture, float size) {
    const Rect &box = picture.box;
    const Bitmap bitmap = decode_picture(picture.png, (int)std::lround(box.w * size), (int)std::lround(box.h * size));
    if (bitmap.argb.empty()) return {};
    auto *pixels = reinterpret_cast<uint32_t *>(allocate_pixels(bitmap.argb.size() * sizeof(uint32_t)));
    std::ranges::copy(bitmap.argb, pixels);
    return {.mask = {nullptr, bitmap.w, bitmap.h}, .picture = {pixels, bitmap.argb.size()}, .offset_x = (int)std::lround(box.x * size), .offset_y = (int)std::lround(box.y * size)};
}

const Glyph &Fonts::glyph(Face face, float size, char32_t cp, float x_fraction) {
    const Resolved r = resolve(face, cp);
    const auto size_key = (uint64_t)std::lround(size * kSizeSteps);
    const File &file = *files_[r.file];
    const uint64_t step = file.pictures.any() ? 0 : (uint64_t)std::clamp((int)(x_fraction * kSubpixelSteps), 0, kSubpixelSteps - 1);
    const uint64_t key = (uint64_t)r.file << 40 | (uint64_t)r.glyph << 24 | size_key << 4 | step;
    if (const auto it = glyphs_.find(key); it != glyphs_.end()) return it->second;

    if (glyph_blocks_.size() > kMaxGlyphBlocks) { // bounded: start over instead of tracking age
        glyphs_.clear();
        glyph_blocks_.clear();
        glyph_block_used_ = 0;
    }
    if (const PictureGlyph found = picture((uint32_t)r.file << 16 | r.glyph, size); !found.png.empty()) return glyphs_[key] = draw_picture(found, size);
    const float scale = file.unit_scale * size_key / kSizeSteps, shift = (float)step / kSubpixelSteps;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBoxSubpixel(&file.info, r.glyph, scale, scale, shift, 0, &x0, &y0, &x1, &y1);
    Glyph g{.offset_x = x0, .offset_y = y0};
    if (x1 > x0 && y1 > y0) {
        const int w = x1 - x0, h = y1 - y0;
        uint8_t *data = allocate_pixels((size_t)w * h);
        stbtt_MakeGlyphBitmapSubpixel(&file.info, data, w, h, w, scale, scale, shift, 0, r.glyph);
        g.mask = {data, w, h};
    }
    return glyphs_[key] = g;
}

uint32_t Fonts::glyph_id(Face face, char32_t cp) {
    const Resolved r = resolve(face, cp);
    return (uint32_t)r.file << 16 | r.glyph;
}

const GlyphOutline &Fonts::outline(uint32_t glyph_id) {
    const auto [entry, is_new] = outlines_.try_emplace(glyph_id);
    GlyphOutline &out = entry->second;
    if (!is_new) return out;
    const File &file = *files_[glyph_id >> 16];
    const int glyph = (int)(glyph_id & 0xFFFF);
    const float scale = file.unit_scale;
    int advance = 0, bearing = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphHMetrics(&file.info, glyph, &advance, &bearing);
    stbtt_GetGlyphBox(&file.info, glyph, &x0, &y0, &x1, &y1);
    out = {.advance = (float)advance * scale, .x0 = (float)x0 * scale, .y0 = (float)y0 * scale, .x1 = (float)x1 * scale, .y1 = (float)y1 * scale};
    stbtt_vertex *vertices = nullptr;
    const int count = stbtt_GetGlyphShape(&file.info, glyph, &vertices);
    float x = 0, y = 0;
    for (const stbtt_vertex &v : std::span(vertices, (size_t)std::max(count, 0))) {
        GlyphOutline::Step step{.x = (float)v.x * scale, .y = (float)v.y * scale};
        const float cx = (float)v.cx * scale, cy = (float)v.cy * scale;
        if (v.type != STBTT_vmove) step.kind = v.type == STBTT_vline ? GlyphOutline::Step::Line : GlyphOutline::Step::Curve;
        if (v.type == STBTT_vcurve) { // a quadratic curve as a cubic one
            step.ax = x + (cx - x) * 2 / 3;
            step.ay = y + (cy - y) * 2 / 3;
            step.bx = step.x + (cx - step.x) * 2 / 3;
            step.by = step.y + (cy - step.y) * 2 / 3;
        } else if (v.type == STBTT_vcubic) {
            step.ax = cx;
            step.ay = cy;
            step.bx = (float)v.cx1 * scale;
            step.by = (float)v.cy1 * scale;
        }
        out.steps.push_back(step);
        x = step.x;
        y = step.y;
    }
    stbtt_FreeShape(&file.info, vertices);
    return out;
}
