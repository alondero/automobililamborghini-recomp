#ifndef LAMBO_TOUCH_STEERING_H
#define LAMBO_TOUCH_STEERING_H

#include <atomic>
#include <cmath>

// The on-screen stick presses the keyboard's direction keys, so menus, key
// bindings and the input gate treat it like a keyboard. A key can only steer to
// full lock. While driving, the stick also reports how far the thumb moved and
// that amount replaces the full deflection.
namespace lambo::touch {

// Signed steering in [-1, 1], or 0 while the stick is idle. Written by the
// Android UI thread and read by the input sampler.
inline std::atomic<float> steering{0.0f};

inline float steer(float keyed_x, float touch_x, bool racing) noexcept {
    if (!racing || !std::isfinite(touch_x) || keyed_x == 0.0f || touch_x == 0.0f) return keyed_x;
    // A direction that disagrees comes from another input or a stale report.
    if ((keyed_x < 0.0f) != (touch_x < 0.0f)) return keyed_x;
    return std::fabs(touch_x) < std::fabs(keyed_x) ? touch_x : keyed_x;
}

} // namespace lambo::touch

#endif // LAMBO_TOUCH_STEERING_H
