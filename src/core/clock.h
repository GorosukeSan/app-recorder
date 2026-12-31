// One clock for picture and sound: QPC in 100 ns units, the unit WASAPI and Media Foundation use.
#pragma once
#include "core/win.h"

#include <cstdint>

inline constexpr int64_t kTicksPerSecond = 10'000'000;

inline int64_t NowTicks() {
    static const int64_t frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart; }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    // Split so that the multiplication cannot overflow after a long uptime.
    return now.QuadPart / frequency * kTicksPerSecond + now.QuadPart % frequency * kTicksPerSecond / frequency;
}
