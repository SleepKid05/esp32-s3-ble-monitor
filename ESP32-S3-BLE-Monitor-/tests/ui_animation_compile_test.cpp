#include "../src/ui_animation.h"
using namespace monitor_ui;
constexpr bool near(float a, float b) { return a - b < 0.001f && b - a < 0.001f; }
static_assert(near(interpolate(0, 100, 0, 400), 0), "start value");
static_assert(near(interpolate(0, 100, 100, 400), 15.625f), "smooth acceleration");
static_assert(near(interpolate(0, 100, 200, 400), 50), "midpoint");
static_assert(near(interpolate(0, 100, 300, 400), 84.375f), "smooth deceleration");
static_assert(near(interpolate(0, 100, 400, 400), 100), "exact endpoint");
static_assert(near(interpolate(0, 100, 1000, 400), 100), "no overshoot");
static_assert(near(interpolate(100, 0, 200, 400), 50), "falling values");
static_assert(near(interpolate(75, 75, 200, 400), 75), "unchanged values");
static_assert(near(interpolate(0, 100, 1, 0), 100), "zero duration");
static_assert(interpolate(0, 100, 100, 400) < interpolate(0, 100, 200, 400), "monotonic rise");
static_assert(interpolate(100, 0, 100, 400) > interpolate(100, 0, 200, 400), "monotonic fall");
static_assert(near(interpolate(interpolate(0, 100, 100, 400), 20, 0, 400), 15.625f), "retarget continuity");
static_assert(elapsed(5, UINT32_MAX - 4) == 10, "millis rollover");
