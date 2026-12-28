#include <initializer_list>
#include "../../main/cpp/lsfg_vendor/app/frame_continuity.hpp"

using lsfg_android::FrameTiming;
constexpr int64_t game = 1'000'000'000 / 30;
using lsfg_android::timelyFactor;
static_assert(timelyFactor(3, game, game / 3 - 1) == 3);
static_assert(timelyFactor(3, game, game / 3) == 2);
static_assert(timelyFactor(4, game, game / 4) == 2);
static_assert(timelyFactor(2, game, game - 1) == 2);
static_assert(timelyFactor(3, game, game) == 1);
static_assert(timelyFactor(2, game, game + 1) == 1);
static_assert(timelyFactor(3, game, 0) == 3);
static_assert(timelyFactor(3, 0, 5) == 3);
static_assert(timelyFactor(1, game, 0) == 1);

constexpr bool recoversAfterMisses() {
    lsfg_android::PresentationBudget budget{50};
    if (budget.select(3, game, 0, 52) != 3) return false;
    if (budget.select(3, game, 0, 54) != 2) return false;
    if (budget.select(3, game, game, 54) != 1) return false;
    for (int i = 0; i < 14; ++i)
        if (budget.select(3, game, 0, 54) != 2) return false;
    if (budget.select(3, game, 0, 54) != 3) return false;
    if (budget.select(3, game, 0, 56) != 3) return false;
    if (budget.select(3, game, 0, 58) != 2) return false;
    if (budget.holdNs != 1'000'000'000 - game) return false;
    for (int i = 0; i < 50; ++i) budget.select(3, game, 0, 58);
    return budget.select(3, game, 0, 0) == 3 && budget.retryNs == 500'000'000;
}
static_assert(recoversAfterMisses());
constexpr int64_t menu = 16'666'667;
constexpr FrameTiming first{100'000'000, game, 1};
static_assert(!first.follows({}));
static_assert(FrameTiming{150'000'000, game, 2}.follows(first));
static_assert(!FrameTiming{150'001'000, game, 2}.follows(first));
static_assert(!FrameTiming{100'000'000, game, 2}.follows(first));
static_assert(!FrameTiming{99'000'000, game, 2}.follows(first));
static_assert(!FrameTiming{0, game, 2}.follows(first));
static_assert(!FrameTiming{116'667'000, menu, 2}.follows(first));
constexpr FrameTiming caughtUp{141'667'000, game, 3};
static_assert(!caughtUp.follows(first));
static_assert(FrameTiming{175'000'000, game, 4}.follows(caughtUp));
static_assert(!FrameTiming{126'000'000, menu, 2}.follows({100'000'000, menu, 1}));
static_assert(FrameTiming{125'000'000, menu, 2}.follows({100'000'000, menu, 1}));

using lsfg_android::pacedInterval;
using lsfg_android::expiredSlot;
static_assert(pacedInterval(32, 33) == 32);
static_assert(pacedInterval(17, 33) == 30);
static_assert(pacedInterval(49, 33) == 36);
static_assert(!expiredSlot(30, 32, 0, 1));
static_assert(expiredSlot(32, 32, 0, 1));
static_assert(!expiredSlot(15, 32, 0, 3));
static_assert(expiredSlot(16, 32, 0, 3));
static_assert(!expiredSlot(16, 32, 1, 3));
static_assert(expiredSlot(24, 32, 1, 3));
static_assert(!expiredSlot(24, 32, 2, 3));
static_assert(expiredSlot(32, 32, 2, 3));

using lsfg_android::presentationOffset;
static_assert(presentationOffset(1, 32, 2) == 0);
static_assert(presentationOffset(23, 33, 3) == 12);
static_assert(presentationOffset(26, 32, 4) == 18);
static_assert(presentationOffset(50, 32, 4) == 24);
static_assert(presentationOffset(26, 32, 1) == 0);
static_assert(presentationOffset(26, 0, 3) == 0);
static_assert(!expiredSlot(26 - presentationOffset(26, 32, 4), 32, 0, 3));
static_assert(expiredSlot(40 - presentationOffset(40, 32, 4), 32, 0, 3));

using lsfg_android::DisplayCadence;

constexpr bool cadenceKeepsOriginals(int ceiling, int fps, int hz, int expected) {
    DisplayCadence cadence{};
    int total = 0;
    for (int i = 1; i <= fps * 10; ++i) {
        int slots = cadence.select(ceiling, 1'000'000'000 / fps, 1'000'000'000 / hz);
        if (slots < 1 || slots > ceiling) return false;
        total += slots;
        // No uneven bursts or accumulated drift. Stay within half a post.
        int error = total * fps - i * expected;
        if (error > fps / 2 || error < -fps / 2) return false;
    }
    return total == expected * 10;
}
static_assert(cadenceKeepsOriginals(2, 60, 90, 90));
static_assert(cadenceKeepsOriginals(2, 60, 165, 120));
static_assert(cadenceKeepsOriginals(3, 60, 165, 165));
static_assert(cadenceKeepsOriginals(3, 60, 180, 180));
static_assert(cadenceKeepsOriginals(3, 60, 120, 120));
static_assert(cadenceKeepsOriginals(4, 60, 48, 60));
static_assert(cadenceKeepsOriginals(4, 60, 144, 144));
static_assert(cadenceKeepsOriginals(4, 60, 240, 240));
static_assert(cadenceKeepsOriginals(4, 30, 60, 60));
static_assert(cadenceKeepsOriginals(4, 30, 90, 90));
static_assert(cadenceKeepsOriginals(4, 30, 120, 120));
constexpr bool switchesRate() {
    DisplayCadence cadence{};
    return cadence.select(2, menu, 11'111'111) == 2 && cadence.fractional()
        && cadence.select(2, menu, 11'111'111) == 1
        && cadence.select(2, menu, 8'341'675) == 2 && !cadence.fractional()
        && cadence.select(3, game, 0) == 3 && cadence.select(4, 0, 16'666'666) == 4
        && cadence.select(3, game, 16'683'350) == 2;
}
static_assert(switchesRate());
constexpr bool shortRecovery() {
    lsfg_android::PresentationBudget budget{0};
    if (budget.select(3, menu, 0, 2) != 3) return false;
    for (int i = 0; i < 4; ++i)
        if (budget.select(3, menu, 0, 4) != 2) return false;
    return budget.select(3, menu, 0, 4) == 3;
}
static_assert(shortRecovery());
static_assert(DisplayCadence::originalsOnly(menu, 16'683'350));
static_assert(!DisplayCadence::originalsOnly(menu, 11'111'111));
static_assert(!DisplayCadence::originalsOnly(menu, 0));
constexpr bool fractionalFeedback() {
    lsfg_android::PresentationBudget b{0};
    b.select(2, menu, 0, 2, true);
    b.select(2, menu, 0, 4, true);
    if (b.select(3, menu, 0, 4, true) != 2) return false;
    b.select(2, menu, 0, 4, true);
    b.select(2, menu, 0, 4, true);
    return b.select(3, menu, 0, 4, true) == 3;
}
static_assert(fractionalFeedback());

constexpr bool pairBudgetRecovers() {
    lsfg_android::PairCost cost{};
    if (cost.tooLate(game / 2, game)) return false;
    cost.observe(2 * game, game);
    if (cost.tooLate(0, game) || cost.tooLate(game / 4, game)) return false;
    if (!cost.tooLate(game / 3, game)) return false;
    for (int i = 0; i < 8; ++i) cost.observe(game / 2, game);
    return !cost.tooLate(game / 3, game);
}
static_assert(pairBudgetRecovers());

constexpr bool highFactorBacklog() {
    lsfg_android::PairCost cost{};
    if (cost.preferMidpoint(menu / 4, menu)) return false;
    cost.observe(menu, menu);
    if (!cost.preferMidpoint(menu / 5, menu)) return false;
    if (cost.preferMidpoint(0, menu) || cost.preferMidpoint(menu / 10, menu)) return false;
    cost.observe(game * 2, game);
    if (cost.preferMidpoint(game / 4, game)) return false;
    for (int i = 0; i < 8; ++i) cost.observe(menu / 2, menu);
    return !cost.preferMidpoint(menu / 5, menu);
}
static_assert(highFactorBacklog());

constexpr bool sharedClockScope() {
    DisplayCadence c{};
    int n = c.select(2, menu, 11'111'111);
    if (n != 2 || !c.useSharedClock(true, n, n) || c.useSharedClock(false, n, n)
        || c.useSharedClock(true, n, 1)) return false;
    n = c.select(2, menu, 11'111'111);
    if (n != 1 || !c.useSharedClock(true, n, n)) return false;
    for (int hz : {60, 120, 144, 165}) {
        n = c.select(3, menu, 1'000'000'000 / hz);
        if (c.useSharedClock(true, n, n)) return false;
    }
    n = c.select(3, game, 11'111'111);
    return !c.useSharedClock(true, n, n) && !DisplayCadence{}.useSharedClock(true, 1, 1);
}
static_assert(sharedClockScope());

constexpr bool sharedClockTiming() {
    lsfg_android::PresentationClock c{};
    // 60 -> 90: two posts then one. A history-only pair stays on-grid.
    for (int pair = 0, slot = 0; pair < 600; ++pair) {
        const int count = pair % 2 == 0 ? 2 : 1;
        for (int i = 0; i < count; ++i, ++slot) {
            const auto at = c.deadline(pair * 30 + i * 20, 20, 30);
            if (at != slot * 20 + 10) return false;
            c.posted(at);
        }
    }
    if (c.deadline(20000, 20, 30) != 20000) return false;
    c.posted(20017);
    if (c.deadline(20018, 20, 30) != 20027) return false;
    if (c.deadline(20019, 0, 30) != 20019 || c.tick != 0) return false;
    return c.deadline(21000, 20, 30) == 21010 && c.deadline(21001, 16, 30) == 21009;
}
static_assert(sharedClockTiming());
