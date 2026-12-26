// See deflate.h. One block with the fixed Huffman codes of RFC 1951; matches come from short hash chains.
#include "deflate.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

constexpr size_t kWindow = 32768, kMinMatch = 3, kMaxMatch = 258, kGoodMatch = 64;
constexpr int kHashBits = 15, kMaxTries = 32;
constexpr uint16_t kLengthBase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLengthExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistanceBase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint32_t kEndOfBlock = 256, kFirstLengthSymbol = 257;

class BitWriter {
public:
    explicit BitWriter(std::string &out) : out_(out) {}

    void bits(uint32_t value, int count) { // lowest bit first
        pending_ |= (uint64_t)value << used_;
        for (used_ += count; used_ >= 8; used_ -= 8, pending_ >>= 8) out_ += (char)(pending_ & 0xFF);
    }

    void code(uint32_t value, int count) { // Huffman codes go highest bit first
        uint32_t reversed = 0;
        for (int i = 0; i < count; i++) reversed |= (value >> i & 1) << (count - 1 - i);
        bits(reversed, count);
    }

    void symbol(uint32_t s) {
        if (s < 144) code(0x30 + s, 8);
        else if (s < 256) code(0x190 + s - 144, 9);
        else if (s < 280) code(s - 256, 7);
        else code(0xC0 + s - 280, 8);
    }

    void match(size_t length, size_t distance) {
        const size_t l = (size_t)(std::ranges::upper_bound(kLengthBase, length) - kLengthBase) - 1;
        symbol((uint32_t)(kFirstLengthSymbol + l));
        bits((uint32_t)(length - kLengthBase[l]), kLengthExtra[l]);
        const size_t d = (size_t)(std::ranges::upper_bound(kDistanceBase, distance) - kDistanceBase) - 1;
        code((uint32_t)d, 5);
        bits((uint32_t)(distance - kDistanceBase[d]), d < 4 ? 0 : (int)d / 2 - 1);
    }

    void finish() { if (used_) bits(0, 8 - used_); }

private:
    std::string &out_;
    uint64_t pending_ = 0;
    int used_ = 0;
};

uint32_t adler32(std::string_view data) {
    constexpr uint32_t kModulus = 65521;
    constexpr size_t kSafeRun = 5552; // sums cannot overflow before that
    uint32_t a = 1, b = 0;
    for (size_t at = 0; at < data.size();) {
        for (const size_t stop = std::min(data.size(), at + kSafeRun); at < stop; at++) { a += (uint8_t)data[at]; b += a; }
        a %= kModulus;
        b %= kModulus;
    }
    return b << 16 | a;
}

} // namespace

std::string zlib_compress(std::string_view data) {
    std::string out = "\x78\x01";
    BitWriter writer(out);
    writer.bits(0b011, 3); // the last block, with fixed codes

    constexpr uint32_t kNone = UINT32_MAX;
    std::vector<uint32_t> newest((size_t)1 << kHashBits, kNone), older(kWindow, kNone);
    const auto hash = [&](size_t at) { return ((uint32_t)(uint8_t)data[at] << 16 | (uint32_t)(uint8_t)data[at + 1] << 8 | (uint8_t)data[at + 2]) * 0x9E3779B1u >> (32 - kHashBits); };
    const auto remember = [&](size_t at) {
        if (at + kMinMatch > data.size()) return;
        uint32_t &head = newest[hash(at)];
        older[at % kWindow] = head;
        head = (uint32_t)at;
    };
    for (size_t at = 0; at < data.size();) {
        size_t best = 0, distance = 0;
        if (at + kMinMatch <= data.size()) {
            const size_t limit = std::min(kMaxMatch, data.size() - at);
            uint32_t candidate = newest[hash(at)];
            for (int tries = 0; tries < kMaxTries && candidate != kNone && at - candidate <= kWindow && best < std::min(limit, kGoodMatch); tries++) {
                size_t length = 0;
                while (length < limit && data[candidate + length] == data[at + length]) length++;
                if (length > best) { best = length; distance = at - candidate; }
                const uint32_t next = older[candidate % kWindow];
                if (next == kNone || next >= candidate) break; // overwritten by something newer
                candidate = next;
            }
        }
        const size_t step = best >= kMinMatch ? best : 1;
        if (best >= kMinMatch) writer.match(best, distance);
        else writer.symbol((uint8_t)data[at]);
        for (size_t i = 0; i < step; i++) remember(at + i);
        at += step;
    }
    writer.symbol(kEndOfBlock);
    writer.finish();
    const uint32_t check = adler32(data);
    for (const int shift : {24, 16, 8, 0}) out += (char)(check >> shift & 0xFF);
    return out;
}
