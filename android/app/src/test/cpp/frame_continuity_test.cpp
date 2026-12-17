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
