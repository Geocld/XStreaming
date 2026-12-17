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

// Use source cadence for scheduling but bound jitter to protect the real frame.
constexpr int64_t pacedInterval(int64_t delta, int64_t nominal) {
    if (nominal <= 0) return delta;
    const auto tolerance = nominal / 10;
    if (delta < nominal - tolerance) return nominal - tolerance;
    if (delta > nominal + tolerance) return nominal + tolerance;
    return delta;
}

// A generated slot is obsolete after the next slot begins. The real frame
// always gets posted, including when the entire pair missed its deadline.
constexpr bool expiredSlot(int64_t elapsed, int64_t interval, int64_t slot,
                           int64_t generated) {
    return elapsed >= interval - (generated - 1 - slot) * (interval / (generated + 1));
}

} // namespace lsfg_android
