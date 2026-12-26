// The full-size decode is freed immediately; only the downscaled copy is kept.
#include "images.h"

#include <algorithm>
#include <memory>

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 16384
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb/stb_image.h"

namespace {

constexpr size_t kMaxCachedPixels = 6u << 20;

// Averages every source pixel covered by a target pixel; repeats pixels when enlarging.
Bitmap resample(const uint8_t *rgba, int sw, int sh, int w, int h) {
    Bitmap out{.argb = std::vector<uint32_t>((size_t)w * h), .w = w, .h = h};
    for (int y = 0; y < h; y++) {
        const int y0 = (int)((int64_t)y * sh / h), y1 = std::max(y0 + 1, (int)((int64_t)(y + 1) * sh / h));
        for (int x = 0; x < w; x++) {
            const int x0 = (int)((int64_t)x * sw / w), x1 = std::max(x0 + 1, (int)((int64_t)(x + 1) * sw / w));
            uint64_t r = 0, g = 0, b = 0, a = 0;
            for (int sy = y0; sy < y1; sy++) {
                const uint8_t *p = rgba + ((size_t)sy * sw + x0) * 4;
                for (int sx = x0; sx < x1; sx++, p += 4) { r += p[0] * p[3]; g += p[1] * p[3]; b += p[2] * p[3]; a += p[3]; }
            }
            if (!a) continue;
            const uint64_t count = (uint64_t)(x1 - x0) * (y1 - y0);
            out.argb[(size_t)y * w + x] = (uint32_t)(a / count << 24 | r / a << 16 | g / a << 8 | b / a);
        }
    }
    return out;
}

} // namespace

bool image_size(const std::string &path, int &w, int &h) {
    int channels = 0;
    return stbi_info(path.c_str(), &w, &h, &channels) != 0 && w > 0 && h > 0;
}

const Bitmap &ImageCache::get(const std::string &path, int w, int h) {
    const auto found = std::ranges::find_if(entries_, [&](const Entry &e) { return e.path == path && e.bitmap.w == w && e.bitmap.h == h; });
    if (found != entries_.end()) {
        std::rotate(found, found + 1, entries_.end());
        return entries_.back().bitmap;
    }
    std::erase_if(entries_, [&](const Entry &e) { return e.path == path; });
    int sw = 0, sh = 0, channels = 0;
    const std::unique_ptr<uint8_t, void (*)(void *)> rgba(stbi_load(path.c_str(), &sw, &sh, &channels, 4), stbi_image_free);
    Bitmap bitmap{.w = w, .h = h}; // failures are cached too, so a broken file is not retried every frame
    if (rgba && w > 0 && h > 0) bitmap = resample(rgba.get(), sw, sh, w, h);
    entries_.push_back({path, std::move(bitmap)});
    size_t total = 0;
    for (const Entry &e : entries_) total += e.bitmap.argb.size();
    while (total > kMaxCachedPixels && entries_.size() > 1) { total -= entries_.front().bitmap.argb.size(); entries_.erase(entries_.begin()); }
    return entries_.back().bitmap;
}
