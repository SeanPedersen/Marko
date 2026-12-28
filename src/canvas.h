// Software rasterizer over a caller-owned XRGB8888 pixel buffer. All coordinates are physical pixels.
#pragma once
#include <cstdint>
#include <span>

using Color = uint32_t; // 0xAARRGGBB, straight alpha

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

struct Mask { // 8-bit coverage bitmap
    const uint8_t *data = nullptr;
    int w = 0, h = 0;
};

struct Canvas {
    uint32_t *pixels = nullptr;
    int width = 0, height = 0;
    int clip_x0 = 0, clip_y0 = 0, clip_x1 = 0, clip_y1 = 0;

    void set_clip(const Rect &r);
    void reset_clip();
    void fill(const Rect &r, Color color);
    void fill_round(const Rect &r, float radius, Color color);
    void line(float x0, float y0, float x1, float y1, float thickness, Color color);
    void ring(float cx, float cy, float radius, float thickness, Color color);
    void mask(const Mask &m, int x, int y, Color color);
    void image(std::span<const uint32_t> argb, int w, int h, int x, int y);
};

Color with_alpha(Color color, float alpha);
