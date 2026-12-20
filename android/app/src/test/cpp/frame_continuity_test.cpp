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

using lsfg_android::displaySlots;
using lsfg_android::predictionFor;
static_assert(displaySlots(4, game, 16'683'350) == 2);
static_assert(displaySlots(4, game, 11'111'111) == 3);
static_assert(displaySlots(4, game, 8'341'675) == 4);
static_assert(displaySlots(2, game, 6'060'606) == 2);
static_assert(displaySlots(3, menu, 16'666'666) == 1);
static_assert(displaySlots(3, menu, 8'333'333) == 2);
static_assert(displaySlots(3, game, 0) == 3);
static_assert(displaySlots(4, game, 0) == 4);
static_assert(displaySlots(4, 0, 16'666'666) == 4);
static_assert(predictionFor(1, 2, 4) == 2);
static_assert(predictionFor(1, 3, 4) == 1);
static_assert(predictionFor(2, 3, 4) == 3);
static_assert(predictionFor(1, 2, 3) == 2);
static_assert(predictionFor(2, 3, 3) == 2);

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
