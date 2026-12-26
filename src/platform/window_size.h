// The size a window opens with and is remembered by, in logical pixels, so it means the same on every screen.
#pragma once

inline constexpr int kMinLogicalWidth = 420, kMinLogicalHeight = 280;
inline constexpr int kMaxLogicalSide = 16384; // more can only come from a damaged session

struct WindowSize {
    int width = 1280, height = 760; // while not maximized
    bool maximized = false;
    bool operator==(const WindowSize &) const = default;
};
