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

// The FrameFlow backend can compute a midpoint on a 3x or 4x allocation.
// Once the first slot has passed, spend the remaining time on that single
// midpoint. If the whole interval is gone only advance the feature history.
// This decision lasts one pair and does not change the requested multiplier.
constexpr int timelyFactor(int factor, int64_t interval, int64_t age) {
    if (interval <= 0 || factor <= 1) return factor;
    if (age >= interval) return 1;
    return factor > 2 && age >= interval / factor ? 2 : factor;
}

// Predict only sustained 2x overload. A fresh pair is always attempted.
// Reserve a quarter period after the midpoint for displaying the real frame.
// Keep the normal expiration check in the presenter as a hard upper bound.
struct PairCost {
    int64_t work = 0;
    constexpr void observe(int64_t ns, int64_t interval) {
        if (interval <= 0 || ns <= 0) return;
        if (ns > interval * 2) ns = interval * 2;
        work = work ? (3 * work + ns) / 4 : ns;
    }
    constexpr bool tooLate(int64_t queued, int64_t interval) const {
        return interval > 0 && queued > interval / 4 && work >= interval &&
               queued + work >= interval + interval / 4;
    }
};

// Queue age alone misses a sustained slowdown that starts *after*
// submission. Use the presenter's actual missed slots as feedback.
// The worker owns this state. Recreate it when factor or cadence changes.
struct PresentationBudget {
    uint64_t lastExpired;
    int pressure = 0;
    int64_t holdNs = 0;
    int64_t retryNs = 500'000'000;
    int64_t healthyNs = 0;

    constexpr int select(int factor, int64_t interval, int64_t age, uint64_t expired) {
        const auto missed = expired >= lastExpired ? expired - lastExpired : 0;
        lastExpired = expired;
        const int timely = timelyFactor(factor, interval, age);
        if (factor <= 2 || interval <= 0) return timely;
        if (holdNs <= 0) {
            if (missed) {
                pressure += missed == 1 ? 1 : 2;
                healthyNs = 0;
            } else {
                if (pressure > 0) --pressure;
                if (healthyNs < 500'000'000) healthyNs += interval;
                if (healthyNs >= 500'000'000) retryNs = 500'000'000;
            }
            if (pressure >= 4) {
                pressure = 0;
                holdNs = retryNs;
                if (retryNs < 2'000'000'000) retryNs *= 2;
            }
        }
        if (holdNs <= 0) return timely;
        holdNs -= interval;
        return timely > 2 ? 2 : timely;
    }
};

// Keep one slot for the real frame. Use nominal input cadence to avoid
// changing the number of slots because of packet jitter or fractional Hz.
constexpr int displaySlots(int factor, int64_t nominalNs, int64_t vsyncNs) {
    if (nominalNs <= 0 || vsyncNs <= 0) return factor;
    const auto fit = (nominalNs + vsyncNs / 100) / vsyncNs;
    return fit < 1 ? 1 : fit < factor ? static_cast<int>(fit) : factor;
}

// Account for GPU latency separately from transport / queue lateness.
// With two output banks the compositor can pace one pair while the GPU
// computes the next. Never shift by an entire input period, nor hide a
// late arrival behind a new deadline. Only LSFG 4 uses this offset.
constexpr int64_t presentationOffset(int64_t work, int64_t interval, int slots) {
    if (interval <= 0 || slots < 2) return 0;
    const int64_t step = interval / slots;
    if (work <= step) return 0;
    return (work < interval ? work : interval) - step;
}

// One-based slots. Pick the closest prediction to each presentation time.
// E.g. a 4x model keeps 1/2 at 60 Hz or 1/4 and 3/4 at 90 Hz for 30 fps.
constexpr int predictionFor(int slot, int slots, int factor) {
    return (slot * factor + slots / 2) / slots;
}

// A generated slot is obsolete after the next slot begins. The real frame
// always gets posted, including when the entire pair missed its deadline.
constexpr bool expiredSlot(int64_t elapsed, int64_t interval, int64_t slot,
                           int64_t generated) {
    return elapsed >= interval - (generated - 1 - slot) * (interval / (generated + 1));
}

} // namespace lsfg_android
