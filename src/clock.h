// Monotonic time for timers.
#pragma once
#include <cstdint>
#include <ctime>

inline int64_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000ll + ts.tv_nsec / 1000000;
}
