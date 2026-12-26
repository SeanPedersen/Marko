// Fills, anti-aliased shapes via signed distances, glyph masks and image blits.
#include "canvas.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr uint32_t kOpaque = 0xFF000000u;

// Blends two channels at once; alpha is 0..256.
uint32_t blend(uint32_t dst, uint32_t src, uint32_t alpha) {
    const uint32_t inverse = 256 - alpha;
    const uint32_t rb = ((src & 0xFF00FF) * alpha + (dst & 0xFF00FF) * inverse) >> 8 & 0xFF00FF;
    const uint32_t g = ((src & 0x00FF00) * alpha + (dst & 0x00FF00) * inverse) >> 8 & 0x00FF00;
    return kOpaque | rb | g;
}

uint32_t alpha256(Color c) { const uint32_t a = c >> 24; return a + (a >> 7); }

// Shades every pixel of `bounds` with coverage derived from a signed distance (negative = inside).
template <typename Distance>
void shade(Canvas &cv, float x0, float y0, float x1, float y1, Color color, Distance distance) {
    const int left = std::max(cv.clip_x0, (int)std::floor(x0 - 1)), right = std::min(cv.clip_x1, (int)std::ceil(x1 + 1));
    const int top = std::max(cv.clip_y0, (int)std::floor(y0 - 1)), bottom = std::min(cv.clip_y1, (int)std::ceil(y1 + 1));
    const float alpha = (float)alpha256(color);
    for (int y = top; y < bottom; y++) {
        uint32_t *row = cv.pixels + (size_t)y * cv.width;
        for (int x = left; x < right; x++) {
            const float coverage = std::clamp(0.5f - distance(x + 0.5f, y + 0.5f), 0.0f, 1.0f);
            if (coverage > 0) row[x] = blend(row[x], color, (uint32_t)(alpha * coverage));
        }
    }
}

} // namespace

Color with_alpha(Color color, float alpha) {
    const auto a = (uint32_t)std::lround((color >> 24) * std::clamp(alpha, 0.0f, 1.0f));
    return (color & 0xFFFFFF) | a << 24;
}

void Canvas::reset_clip() { clip_x0 = clip_y0 = 0; clip_x1 = width; clip_y1 = height; }

void Canvas::set_clip(const Rect &r) {
    clip_x0 = std::clamp((int)std::lround(r.x), 0, width);
    clip_y0 = std::clamp((int)std::lround(r.y), 0, height);
    clip_x1 = std::clamp((int)std::lround(r.x + r.w), clip_x0, width);
    clip_y1 = std::clamp((int)std::lround(r.y + r.h), clip_y0, height);
}

void Canvas::fill(const Rect &r, Color color) {
    const int x0 = std::max(clip_x0, (int)std::lround(r.x)), x1 = std::min(clip_x1, (int)std::lround(r.x + r.w));
    const int y0 = std::max(clip_y0, (int)std::lround(r.y)), y1 = std::min(clip_y1, (int)std::lround(r.y + r.h));
    if (x0 >= x1) return;
    const uint32_t alpha = alpha256(color);
    for (int y = y0; y < y1; y++) {
        uint32_t *row = pixels + (size_t)y * width;
        if (alpha == 256) std::fill(row + x0, row + x1, color);
        else for (int x = x0; x < x1; x++) row[x] = blend(row[x], color, alpha);
    }
}

void Canvas::fill_round(const Rect &r, float radius, Color color) {
    radius = std::min({radius, r.w / 2, r.h / 2});
    if (radius < 0.5f) return fill(r, color);
    const float x0 = std::round(r.x), y0 = std::round(r.y), x1 = std::round(r.x + r.w), y1 = std::round(r.y + r.h);
    const float band = std::ceil(radius);
    if (y1 - y0 <= 2 * band || x1 - x0 <= 2 * band) {
        const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hx = (x1 - x0) / 2 - radius, hy = (y1 - y0) / 2 - radius;
        return shade(*this, x0, y0, x1, y1, color, [=](float x, float y) {
            const float dx = std::abs(x - cx) - hx, dy = std::abs(y - cy) - hy;
            return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
        });
    }
    // Only the four corners need distance math.
    fill({x0, y0 + band, x1 - x0, y1 - y0 - 2 * band}, color);
    fill({x0 + band, y0, x1 - x0 - 2 * band, band}, color);
    fill({x0 + band, y1 - band, x1 - x0 - 2 * band, band}, color);
    const Canvas saved = *this;
    for (const bool right : {false, true}) {
        for (const bool bottom : {false, true}) {
            const Rect corner{right ? x1 - band : x0, bottom ? y1 - band : y0, band, band};
            clip_x0 = std::max(saved.clip_x0, (int)corner.x); clip_x1 = std::min(saved.clip_x1, (int)(corner.x + band));
            clip_y0 = std::max(saved.clip_y0, (int)corner.y); clip_y1 = std::min(saved.clip_y1, (int)(corner.y + band));
            const float cx = right ? x1 - radius : x0 + radius, cy = bottom ? y1 - radius : y0 + radius;
            shade(*this, corner.x, corner.y, corner.x + band, corner.y + band, color,
                  [=](float x, float y) { return std::hypot(x - cx, y - cy) - radius; });
        }
    }
    *this = saved;
}

void Canvas::line(float x0, float y0, float x1, float y1, float thickness, Color color) {
    const float half = thickness / 2, dx = x1 - x0, dy = y1 - y0, length2 = std::max(dx * dx + dy * dy, 1e-6f);
    shade(*this, std::min(x0, x1) - half, std::min(y0, y1) - half, std::max(x0, x1) + half, std::max(y0, y1) + half, color, [=](float x, float y) {
        const float t = std::clamp(((x - x0) * dx + (y - y0) * dy) / length2, 0.0f, 1.0f);
        return std::hypot(x - x0 - t * dx, y - y0 - t * dy) - half;
    });
}

void Canvas::ring(float cx, float cy, float radius, float thickness, Color color) {
    const float outer = radius + thickness / 2;
    shade(*this, cx - outer, cy - outer, cx + outer, cy + outer, color,
          [=](float x, float y) { return std::abs(std::hypot(x - cx, y - cy) - radius) - thickness / 2; });
}

void Canvas::mask(const Mask &m, int x, int y, Color color) {
    const int x0 = std::max(clip_x0, x), x1 = std::min(clip_x1, x + m.w);
    const int y0 = std::max(clip_y0, y), y1 = std::min(clip_y1, y + m.h);
    const uint32_t alpha = alpha256(color);
    for (int py = y0; py < y1; py++) {
        uint32_t *row = pixels + (size_t)py * width;
        const uint8_t *coverage = m.data + (size_t)(py - y) * m.w - x;
        for (int px = x0; px < x1; px++) {
            if (const uint32_t c = coverage[px]) row[px] = blend(row[px], color, (c + (c >> 7)) * alpha >> 8);
        }
    }
}

void Canvas::image(std::span<const uint32_t> argb, int w, int h, int x, int y) {
    const int x0 = std::max(clip_x0, x), x1 = std::min(clip_x1, x + w);
    const int y0 = std::max(clip_y0, y), y1 = std::min(clip_y1, y + h);
    for (int py = y0; py < y1; py++) {
        uint32_t *row = pixels + (size_t)py * width;
        const uint32_t *src = argb.data() + (size_t)(py - y) * w;
        for (int px = x0; px < x1; px++) row[px] = blend(row[px], src[px - x], alpha256(src[px - x]));
    }
}
