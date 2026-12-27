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

// Track the cost of full pairs only. A fresh pair is always attempted.
// Reserve a quarter period after the midpoint for displaying the real frame.
// Keep the normal expiration check in the presenter as a hard upper bound.
struct PairCost {
    int64_t work = 0;
    constexpr void observe(int64_t ns, int64_t interval) {
        if (interval <= 0 || ns <= 0) return;
        if (ns > interval * 2) ns = interval * 2;
        work = work ? (3 * work + ns) / 4 : ns;
    }
    // When a full high-factor pass occupies nearly an entire 60 FPS tick,
    // adding it behind a queued input can make both predictions obsolete.
    // Try a midpoint while the queue drains. No fixed downgrade or hold.
    constexpr bool preferMidpoint(int64_t queued, int64_t interval) const {
        return interval >= 16'000'000 && interval <= 17'000'000 &&
               work >= interval * 9 / 10 && queued > interval / 10;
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

    constexpr int select(int factor, int64_t interval, int64_t age, uint64_t expired,
                         bool alternatingHigh = false) {
        const auto missed = expired >= lastExpired ? expired - lastExpired : 0;
        lastExpired = expired;
        const int timely = timelyFactor(factor, interval, age);
        // A planned midpoint between two triples must still report misses
        // from the preceding triple and age any temporary hold.
        if ((factor <= 2 && !alternatingHigh) || interval <= 0) return timely;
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
                // At 60 fps a transient stall used to suppress up to 120
                // successive triples. Shed just a few pairs, then retry.
                // FrameLoad handles sustained overload on a longer timescale.
                if (interval <= 17'000'000) {
                    holdNs = 4 * interval;
                } else {
                    holdNs = retryNs;
                    if (retryNs < 2'000'000'000) retryNs *= 2;
                }
            }
        }
        if (holdNs <= 0) return timely;
        holdNs -= interval;
        return timely > 2 ? 2 : timely;
    }
};

// Pick the number of slots BEFORE dispatch. Keep every original and carry
// fractional slots between pairs. At 60 -> 165 Hz, four pairs get 11 posts.
// Integer Hz here absorbs rates such as 59.94 without periodic extra work.
struct DisplayCadence {
    int input = 0;
    int target = 0;
    int phase = 0;

    static constexpr int rate(int64_t period) {
        return period > 0 ? static_cast<int>((1'000'000'000 + period / 2) / period) : 0;
    }
    static constexpr bool originalsOnly(int64_t nominalNs, int64_t vsyncNs) {
        return rate(vsyncNs) > 0 && rate(vsyncNs) <= rate(nominalNs);
    }
    constexpr int select(int factor, int64_t nominalNs, int64_t vsyncNs) {
        if (factor <= 1 || nominalNs <= 0 || vsyncNs <= 0) {
            *this = {};
            return factor;
        }
        const auto fps = rate(nominalNs);
        const auto hz = rate(vsyncNs);
        if (fps < 1 || hz < 1) return factor;
        const int limit = hz < fps ? fps : hz > factor * fps ? factor * fps : hz;
        if (input != fps || target != limit) {
            input = fps;
            target = limit;
            phase = fps / 2;
        }
        phase += target;
        const int slots = phase / input;
        phase %= input;
        return slots;
    }
    constexpr bool fractional() const { return input > 0 && target % input != 0; }
    // The 60 -> 90 schedule alternates a midpoint + original and an
    // original alone. Both must advance the same clock. A missed prediction
    // or cadence change ends the sequence; don't defer a recovery frame.
    constexpr bool useSharedClock(bool lsfg4, int planned, int rendered) const {
        return lsfg4 && input == 60 && target == 90 && planned == rendered;
    }
};

// Owned by the presenter. Use monotonic nanoseconds and retain the phase
// across pairs. A late wakeup may shorten the next gap by at most half a
// refresh; a stall must not accumulate a queue of overdue presents.
struct PresentationClock {
    int64_t tick = 0;
    int64_t next = 0;

    constexpr int64_t deadline(int64_t now, int64_t period, int64_t interval) {
        if (period <= 0 || interval <= 0) {
            *this = {};
            return now;
        }
        if (tick != period) {
            tick = period;
            next = now + tick / 2;
        }
        if (now > next + tick || next > now + interval) next = now;
        return next > now ? next : now;
    }
    constexpr void posted(int64_t now) {
        next += tick;
        if (next < now + tick / 2) next = now + tick / 2;
    }
};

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

// A generated slot is obsolete after the next slot begins. The real frame
// always gets posted, including when the entire pair missed its deadline.
constexpr bool expiredSlot(int64_t elapsed, int64_t interval, int64_t slot,
                           int64_t generated) {
    return elapsed >= interval - (generated - 1 - slot) * (interval / (generated + 1));
}

} // namespace lsfg_android
