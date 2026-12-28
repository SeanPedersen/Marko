// Things the event loop sleeps on besides the window: file descriptors on Linux and macOS, HANDLEs on Windows.
#pragma once
#include <cstdint>

inline constexpr intptr_t kNoHandle = -1; // also INVALID_HANDLE_VALUE

struct Waitable {
    intptr_t handle = kNoHandle; // ignored while it is kNoHandle
    bool ready = false;
};

void wait_until_ready(Waitable &waitable); // blocks the window; only for when the program ends
