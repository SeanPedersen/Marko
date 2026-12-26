// PNG/JPEG/GIF/BMP/SVG decoding with a small cache of bitmaps already scaled to their display size.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Bitmap { std::vector<uint32_t> argb; int w = 0, h = 0; };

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
