// See picture_glyphs.h. Every read is checked, as fonts may be damaged.
#include "picture_glyphs.h"

namespace {

constexpr float kDescent = 0.125f; // of the text size; the table does not say it, this is where macOS puts them
constexpr uint32_t kPng = 0x706E6720; // "png "
constexpr size_t kStrikeCount = 4, kStrikeOffsets = 8;  // in the table
constexpr size_t kGlyphOffsets = 4;                     // in a strike, after its size
constexpr size_t kGlyphType = 4, kGlyphHeader = 8;      // in a glyph, after its position
constexpr size_t kPngWidth = 16, kPngHeight = 20, kPngHeader = 24;

struct Reader {
    std::span<const uint8_t> bytes;
    bool holds(size_t at, size_t count) const { return at <= bytes.size() && count <= bytes.size() - at; }
    uint32_t u16(size_t at) const { return holds(at, 2) ? (uint32_t)bytes[at] << 8 | bytes[at + 1] : 0; }
    uint32_t u32(size_t at) const { return u16(at) << 16 | u16(at + 2); }
};

PictureGlyph picture_in_strike(const Reader &in, size_t strike, uint32_t glyph) {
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

} // namespace

PictureGlyph find_picture_glyph(std::span<const uint8_t> file, size_t table, uint32_t glyph, uint32_t glyph_count, float size) {
    const Reader in{file};
    if (glyph >= glyph_count) return {};
    PictureGlyph best;
    uint32_t best_size = 0;
    const uint32_t strikes = in.u32(table + kStrikeCount);
    for (uint32_t i = 0; i < strikes && in.holds(table + kStrikeOffsets + (size_t)i * 4, 4); i++) {
        const size_t strike = table + in.u32(table + kStrikeOffsets + (size_t)i * 4);
        const uint32_t strike_size = in.u16(strike);
        const bool better = (float)best_size < size ? strike_size > best_size : (float)strike_size >= size && strike_size < best_size;
        if (!strike_size || !better) continue;
        const PictureGlyph found = picture_in_strike(in, strike, glyph);
        if (found.png.empty()) continue;
        best = found;
        best_size = strike_size;
    }
    return best;
}
