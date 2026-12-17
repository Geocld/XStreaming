#pragma once

#include <cstdint>

namespace lsfg_android {

struct FrameTiming {
    int64_t timestampNs = 0;
    int64_t intervalNs = 0;
    int64_t sequence = 0;

    constexpr bool follows(const FrameTiming &previous) const {
        // 1.5 input periods, rounded up so 30 Hz includes exactly 50 ms.
        // A rushed catch-up after queue eviction can have a perfectly normal delta.
        return previous.sequence > 0 && sequence - 1 == previous.sequence
            && previous.timestampNs > 0 && timestampNs > previous.timestampNs
            && intervalNs > 0 && intervalNs == previous.intervalNs
            && timestampNs - previous.timestampNs <= intervalNs + (intervalNs + 1) / 2;
    }
};

} // namespace lsfg_android
