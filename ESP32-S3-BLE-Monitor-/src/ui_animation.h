#pragma once
#include <stdint.h>

namespace monitor_ui {
constexpr uint32_t kFrameIntervalMs = 33;  // Target about 30 FPS, not a measured rate.
constexpr uint32_t kTransitionMs = 450;
constexpr uint32_t elapsed(uint32_t now, uint32_t start) { return now - start; }
constexpr float clamp01(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
constexpr float ease(float t) { return t * t * (3.0f - 2.0f * t); }
constexpr float progress(uint32_t time, uint32_t duration) {
  return duration == 0 ? 1.0f : clamp01(static_cast<float>(time) / duration);
}
constexpr float interpolate(float from, float to, uint32_t time, uint32_t duration) {
  return from + (to - from) * ease(progress(time, duration));
}

class SmoothPercent {
  float from_ = -1, target_ = -1;
  uint32_t started_ = 0;
public:
  float value(uint32_t now) const {
    return target_ < 0 ? -1 : interpolate(from_, target_, elapsed(now, started_), kTransitionMs);
  }
  void set(float next, uint32_t now) {
    if (next < 0) { from_ = target_ = -1; started_ = now; return; }
    if (target_ < 0) { from_ = target_ = next; started_ = now; return; }
    if (next == target_) return;
    from_ = value(now);  // Retarget from the currently displayed value without a jump.
    target_ = next;
    started_ = now;
  }
};
}  // namespace monitor_ui
