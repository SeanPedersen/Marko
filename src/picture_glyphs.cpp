// See picture_glyphs.h. Every read is checked, as fonts may be damaged.
#include "picture_glyphs.h"
#include "font_reader.h"

namespace {

constexpr float kDescent = 0.125f; // of the text size; the table does not say it, this is where macOS puts them
constexpr uint32_t kPng = 0x706E6720; // "png "
constexpr size_t kStrikeCount = 4, kStrikeOffsets = 8;  // in the table
constexpr size_t kGlyphOffsets = 4;                     // in a strike, after its size
constexpr size_t kGlyphType = 4, kGlyphHeader = 8;      // in a glyph, after its position
constexpr size_t kPngWidth = 16, kPngHeight = 20, kPngHeader = 24;

// In the CBLC table, and in its strikes, index subtables and pictures:
constexpr size_t kBitmapStrikeCount = 4, kBitmapStrikes = 8, kBitmapStrikeSize = 48;
constexpr size_t kIndexArray = 0, kIndexCount = 8, kPixelsPerEm = 45;
constexpr size_t kIndexEntrySize = 8, kIndexHeader = 8;
constexpr uint32_t kLongOffsets = 1, kShortOffsets = 3;      // kinds of index
constexpr uint32_t kSmallMetricsPng = 17, kBigMetricsPng = 18; // kinds of picture
constexpr size_t kSmallMetrics = 5, kBigMetrics = 8;

PictureGlyph picture_in_strike(const FontReader &in, size_t strike, uint32_t glyph) {
    const size_t entry = strike + kGlyphOffsets + (size_t)glyph * 4;
    const uint32_t begin = in.u32(entry), end = in.u32(entry + 4);
    const size_t at = strike + begin;
    if (end <= begin || end - begin < kGlyphHeader + kPngHeader || !in.holds(at, end - begin) || in.u32(at + kGlyphType) != kPng) return {};
    const size_t png = at + kGlyphHeader;
    const auto em = (float)in.u16(strike);
    const float width = (float)in.u32(png + kPngWidth) / em, height = (float)in.u32(png + kPngHeight) / em;
    const float left = (float)(int16_t)in.u16(at) / em, bottom = (float)(int16_t)in.u16(at + 2) / em - kDescent;
    return {in.bytes.subspan(png, end - begin - kGlyphHeader), {left, -bottom - height, width, height}};
}

PictureGlyph bitmap_in_strike(const FontReader &in, const PictureTables &tables, size_t strike, uint32_t glyph) {
    const size_t array = tables.cblc + in.u32(strike + kIndexArray);
    for (uint32_t i = 0, count = in.u32(strike + kIndexCount); i < count && in.holds(array + (size_t)i * kIndexEntrySize, kIndexEntrySize); i++) {
        const size_t entry = array + (size_t)i * kIndexEntrySize;
        const uint32_t first = in.u16(entry), last = in.u16(entry + 2);
        if (glyph < first || glyph > last) continue;
        const size_t index = array + in.u32(entry + 4), offsets = index + kIndexHeader, position = glyph - first;
        const uint32_t index_kind = in.u16(index), picture_kind = in.u16(index + 2);
        if ((index_kind != kLongOffsets && index_kind != kShortOffsets) || (picture_kind != kSmallMetricsPng && picture_kind != kBigMetricsPng)) return {};
        const bool long_offsets = index_kind == kLongOffsets;
        const uint32_t begin = long_offsets ? in.u32(offsets + position * 4) : in.u16(offsets + position * 2) * 2;
        const uint32_t end = long_offsets ? in.u32(offsets + position * 4 + 4) : in.u16(offsets + position * 2 + 2) * 2;
        const size_t at = tables.cbdt + in.u32(index + 4) + begin, png = at + (picture_kind == kSmallMetricsPng ? kSmallMetrics : kBigMetrics) + 4;
        const uint32_t length = in.u32(png - 4);
        if (end <= begin || length < kPngHeader || !in.holds(png, length)) return {};
        const auto em = (float)in.u8(strike + kPixelsPerEm);
        const float height = (float)in.u8(at) / em, width = (float)in.u8(at + 1) / em;
        const float left = (float)(int8_t)in.u8(at + 2) / em, top = (float)(int8_t)in.u8(at + 3) / em;
        return {in.bytes.subspan(png, length), {left, -top, width, height}};
    }
    return {};
}

// Whether a strike of `candidate` pixels suits the text size better than the best one so far.
bool suits_better(uint32_t candidate, uint32_t best, float size) {
    return candidate && ((float)best < size ? candidate > best : (float)candidate >= size && candidate < best);
}

} // namespace

PictureGlyph find_picture_glyph(std::span<const uint8_t> file, const PictureTables &tables, uint32_t glyph, uint32_t glyph_count, float size) {
    const FontReader in{file};
    if (glyph >= glyph_count || !tables.any()) return {};
    const bool apple = tables.sbix != 0;
    const size_t list = apple ? tables.sbix + kStrikeOffsets : tables.cblc + kBitmapStrikes, entry_size = apple ? 4 : kBitmapStrikeSize;
    const uint32_t strikes = in.u32(apple ? tables.sbix + kStrikeCount : tables.cblc + kBitmapStrikeCount);
    PictureGlyph best;
    uint32_t best_size = 0;
    for (uint32_t i = 0; i < strikes && in.holds(list + (size_t)i * entry_size, entry_size); i++) {
        const size_t entry = list + (size_t)i * entry_size, strike = apple ? tables.sbix + in.u32(entry) : entry;
        const uint32_t strike_size = apple ? in.u16(strike) : in.u8(strike + kPixelsPerEm);
        if (!suits_better(strike_size, best_size, size)) continue;
        const PictureGlyph found = apple ? picture_in_strike(in, strike, glyph) : bitmap_in_strike(in, tables, strike, glyph);
        if (found.png.empty()) continue;
        best = found;
        best_size = strike_size;
    }
    return best;
}
