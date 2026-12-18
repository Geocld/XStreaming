#include "../../main/cpp/lsfg_vendor/app/frame_continuity.hpp"

using lsfg_android::FrameTiming;
constexpr int64_t game = 1'000'000'000 / 30;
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
