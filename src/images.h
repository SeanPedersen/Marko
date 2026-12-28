// PNG/JPEG/GIF/BMP/SVG decoding with a small cache of bitmaps already scaled to their display size.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

struct Bitmap { std::vector<uint32_t> argb; int w = 0, h = 0; };

Bitmap decode_picture(std::span<const uint8_t> encoded, int w, int h); // scaled to w x h; empty if decoding fails
bool image_size(const std::string &path, int &w, int &h); // reads only the start of the file
bool is_vector_image(const std::string &path); // sharp at any size

class ImageCache {
public:
    const Bitmap &get(const std::string &path, int w, int h); // empty bitmap if decoding fails
    void clear() { entries_.clear(); }

private:
    struct Entry { std::string path; Bitmap bitmap; };
    std::vector<Entry> entries_; // most recently used last
};
