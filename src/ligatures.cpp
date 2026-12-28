// See ligatures.h.
#include "ligatures.h"
#include "font_reader.h"

#include <optional>

namespace {

constexpr uint32_t kLigatureLookup = 4, kExtensionLookup = 7;
constexpr size_t kLookupList = 8;                                    // in the table
constexpr size_t kSubtableCount = 4, kSubtables = 6;                 // in a lookup
constexpr size_t kExtendedType = 2, kExtendedOffset = 4;             // in an extension
constexpr size_t kCoverage = 2, kLigatureSets = 6;                   // in a ligature subtable
constexpr size_t kComponentCount = 2, kComponents = 4;               // in a ligature
constexpr size_t kCoverageEntries = 4, kRangeSize = 6;

// The position of `glyph` among those a subtable is about.
std::optional<uint32_t> coverage_index(const FontReader &in, size_t coverage, uint16_t glyph) {
    const bool ranges = in.u16(coverage) == 2;
    const size_t entry_size = ranges ? kRangeSize : 2;
    uint32_t low = 0, high = in.u16(coverage + 2);
    while (low < high) {
        const uint32_t middle = (low + high) / 2;
        const size_t entry = coverage + kCoverageEntries + middle * entry_size;
        const uint32_t first = in.u16(entry), last = ranges ? in.u16(entry + 2) : first;
        if (glyph < first) high = middle;
        else if (glyph > last) low = middle + 1;
        else return ranges ? in.u16(entry + 4) + glyph - first : middle;
    }
    return {};
}

Ligature longest_in_subtable(const FontReader &in, size_t subtable, std::span<const uint16_t> glyphs) {
    const auto index = coverage_index(in, subtable + in.u16(subtable + kCoverage), glyphs[0]);
    if (!index) return {};
    const size_t set = subtable + in.u16(subtable + kLigatureSets + (size_t)*index * 2);
    Ligature best;
    for (uint32_t i = 0, count = in.u16(set); i < count; i++) {
        const size_t ligature = set + in.u16(set + 2 + (size_t)i * 2);
        const size_t length = in.u16(ligature + kComponentCount);
        if (length <= best.length || length > glyphs.size()) continue;
        bool same = true; // the first glyph is known from the coverage
        for (size_t c = 1; c < length && same; c++) same = in.u16(ligature + kComponents + (c - 1) * 2) == glyphs[c];
        if (same) best = {(uint16_t)in.u16(ligature), length};
    }
    return best;
}

} // namespace

Ligature find_ligature(std::span<const uint8_t> file, size_t table, std::span<const uint16_t> glyphs) {
    if (glyphs.empty() || !table) return {};
    const FontReader in{file};
    const size_t lookups = table + in.u16(table + kLookupList);
    Ligature best;
    for (uint32_t i = 0, count = in.u16(lookups); i < count; i++) {
        const size_t lookup = lookups + in.u16(lookups + 2 + (size_t)i * 2);
        const uint32_t type = in.u16(lookup);
        if (type != kLigatureLookup && type != kExtensionLookup) continue;
        for (uint32_t s = 0, subtables = in.u16(lookup + kSubtableCount); s < subtables; s++) {
            size_t subtable = lookup + in.u16(lookup + kSubtables + (size_t)s * 2);
            if (type == kExtensionLookup) {
                if (in.u16(subtable + kExtendedType) != kLigatureLookup) continue;
                subtable += in.u32(subtable + kExtendedOffset);
            }
            if (const Ligature found = longest_in_subtable(in, subtable, glyphs); found.length > best.length) best = found;
        }
    }
    return best;
}
