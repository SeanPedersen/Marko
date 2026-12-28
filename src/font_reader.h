// Checked reading of the big-endian numbers in font files, which may be damaged.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

struct FontReader {
    std::span<const uint8_t> bytes;
    bool holds(size_t at, size_t count) const { return at <= bytes.size() && count <= bytes.size() - at; }
    uint32_t u8(size_t at) const { return holds(at, 1) ? bytes[at] : 0; }
    uint32_t u16(size_t at) const { return holds(at, 2) ? (uint32_t)bytes[at] << 8 | bytes[at + 1] : 0; }
    uint32_t u32(size_t at) const { return u16(at) << 16 | u16(at + 2); }
};
