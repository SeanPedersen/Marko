// The full-size decode is freed immediately; only the downscaled copy is kept. SVG is drawn at its display size right away.
#include "images.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 16384
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb/stb_image.h"
#define NANOSVG_IMPLEMENTATION
#define NANOSVG_ALL_COLOR_KEYWORDS
#include "../third_party/nanosvg/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "../third_party/nanosvg/nanosvgrast.h"

namespace {

constexpr size_t kMaxCachedPixels = 6u << 20, kMaxSizesPerFile = 3;
constexpr size_t kSvgHeaderBytes = 8192, kMaxSvgBytes = 8u << 20;
constexpr float kMaxSvgSide = 16384, kSvgDpi = 96;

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

// ---- SVG ----

std::string read_start(const std::string &path, size_t limit) {
    std::ifstream file(path, std::ios::binary);
    std::string out(limit, '\0');
    file.read(out.data(), (std::streamsize)limit);
    out.resize((size_t)std::max<std::streamsize>(0, file.gcount()));
    return out;
}

std::string_view svg_attribute(std::string_view tag, std::string_view name) {
    for (size_t at = tag.find(name); at != tag.npos; at = tag.find(name, at + 1)) {
        if (at == 0 || !std::strchr(" \t\r\n", tag[at - 1])) continue;
        const std::string_view rest = tag.substr(at + name.size());
        const size_t open = rest.find_first_not_of(" \t\r\n=");
        if (open == rest.npos || open == 0 || (rest[open] != '"' && rest[open] != '\'')) continue;
        return rest.substr(open + 1, rest.find(rest[open], open + 1) - open - 1);
    }
    return {};
}

// The number `text` starts with, and what follows it. Apple's C++ library cannot read fractions with from_chars.
std::optional<std::pair<float, std::string_view>> leading_number(std::string_view text) {
    constexpr size_t kMaxDigits = 40;
    if (text.empty() || !std::string_view("0123456789.-").contains(text[0])) return {};
    const std::string digits(text.substr(0, kMaxDigits)); // ends with a zero, unlike `text`
    char *end = nullptr;
    const float value = strtof(digits.c_str(), &end);
    if (end == digits.c_str() || !std::isfinite(value)) return {};
    return std::pair{value, text.substr((size_t)(end - digits.c_str()))};
}

// 0 for relative lengths such as "100%", which mean nothing outside of a page.
float svg_length(std::string_view text) {
    struct Unit { std::string_view name; float pixels; };
    constexpr Unit kUnits[] = {{"", 1}, {"px", 1}, {"pt", kSvgDpi / 72}, {"pc", kSvgDpi / 6}, {"in", kSvgDpi}, {"cm", kSvgDpi / 2.54f}, {"mm", kSvgDpi / 25.4f}};
    const auto number = leading_number(text);
    if (!number) return 0;
    for (const Unit &u : kUnits) if (number->second == u.name) return number->first * u.pixels;
    return 0;
}

struct SvgSize { float w = 0, h = 0; };

std::optional<SvgSize> svg_size(const std::string &path) {
    const std::string start = read_start(path, kSvgHeaderBytes);
    const size_t open = start.find("<svg");
    if (open == start.npos) return {};
    const std::string_view tag = std::string_view(start).substr(open, start.find('>', open) - open);
    SvgSize size{svg_length(svg_attribute(tag, "width")), svg_length(svg_attribute(tag, "height"))}, box;
    float x = 0, y = 0;
    if (sscanf(std::string(svg_attribute(tag, "viewBox")).c_str(), "%f%*[ ,]%f%*[ ,]%f%*[ ,]%f", &x, &y, &box.w, &box.h) != 4 || !(box.w > 0 && box.h > 0)) box = {};
    if (size.w <= 0 && size.h <= 0) size = box;
    else if (size.w <= 0 && box.h > 0) size.w = size.h * box.w / box.h;
    else if (size.h <= 0 && box.w > 0) size.h = size.w * box.h / box.w;
    const auto valid = [](float side) { return side > 0 && side <= kMaxSvgSide; };
    if (!valid(size.w) || !valid(size.h)) return {};
    return size;
}

Bitmap draw_svg(const std::string &path, int w, int h) {
    Bitmap out{.w = w, .h = h};
    std::string source = read_start(path, kMaxSvgBytes);
    if (!source.contains("<svg")) return out;
    const std::unique_ptr<NSVGimage, void (*)(NSVGimage *)> image(nsvgParse(source.data(), "px", kSvgDpi), nsvgDelete);
    const std::unique_ptr<NSVGrasterizer, void (*)(NSVGrasterizer *)> rasterizer(nsvgCreateRasterizer(), nsvgDeleteRasterizer);
    if (!image || !rasterizer || !(image->width > 0 && image->height > 0)) return out;
    const float scale = std::min((float)w / image->width, (float)h / image->height);
    std::vector<uint8_t> rgba((size_t)w * h * 4);
    nsvgRasterize(rasterizer.get(), image.get(), ((float)w - image->width * scale) / 2, ((float)h - image->height * scale) / 2, scale, rgba.data(), w, h, w * 4);
    return resample(rgba.data(), w, h, w, h);
}

} // namespace

Bitmap decode_picture(std::span<const uint8_t> encoded, int w, int h) {
    int sw = 0, sh = 0, channels = 0;
    const std::unique_ptr<uint8_t, void (*)(void *)> rgba(stbi_load_from_memory(encoded.data(), (int)encoded.size(), &sw, &sh, &channels, 4), stbi_image_free);
    return rgba && w > 0 && h > 0 ? resample(rgba.get(), sw, sh, w, h) : Bitmap{};
}

bool image_size(const std::string &path, int &w, int &h) {
    int channels = 0;
    if (stbi_info(path.c_str(), &w, &h, &channels) != 0) return w > 0 && h > 0;
    const auto svg = svg_size(path);
    if (!svg) return false;
    w = std::max(1, (int)std::lround(svg->w));
    h = std::max(1, (int)std::lround(svg->h));
    return true;
}

bool is_vector_image(const std::string &path) { return svg_size(path).has_value(); }

const Bitmap &ImageCache::get(const std::string &path, int w, int h) {
    const auto found = std::ranges::find_if(entries_, [&](const Entry &e) { return e.path == path && e.bitmap.w == w && e.bitmap.h == h; });
    if (found != entries_.end()) {
        std::rotate(found, found + 1, entries_.end());
        return entries_.back().bitmap;
    }
    const auto same_file = [&](const Entry &e) { return e.path == path; };
    if ((size_t)std::ranges::count_if(entries_, same_file) >= kMaxSizesPerFile) entries_.erase(std::ranges::find_if(entries_, same_file)); // resizing would pile them up
    int sw = 0, sh = 0, channels = 0;
    const std::unique_ptr<uint8_t, void (*)(void *)> rgba(stbi_load(path.c_str(), &sw, &sh, &channels, 4), stbi_image_free);
    Bitmap bitmap{.w = w, .h = h}; // failures are cached too, so a broken file is not retried every frame
    if (w > 0 && h > 0) bitmap = rgba ? resample(rgba.get(), sw, sh, w, h) : draw_svg(path, w, h);
    entries_.push_back({path, std::move(bitmap)});
    size_t total = 0;
    for (const Entry &e : entries_) total += e.bitmap.argb.size();
    while (total > kMaxCachedPixels && entries_.size() > 1) { total -= entries_.front().bitmap.argb.size(); entries_.erase(entries_.begin()); }
    return entries_.back().bitmap;
}
