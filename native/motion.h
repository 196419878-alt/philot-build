// Motion curves shared with the Philot app (ui/Motion.java): the same cubic-bezier
// easings and the same damped spring, so the in-game panel moves like the manager app.
#pragma once
#include <math.h>

namespace philot_motion {

// Android's PathInterpolator for cubic-bezier(x1,y1,x2,y2): solve the time parameter
// u so that X(u) == x, then return Y(u). Bisection is plenty for a 0..1 timeline.
inline float cubicBezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0.f) return 0.f;
    if (x >= 1.f) return 1.f;
    auto bez = [](float a, float b, float u) {
        float v = 1.f - u;
        return 3.f * v * v * u * a + 3.f * v * u * u * b + u * u * u;
    };
    float lo = 0.f, hi = 1.f, u = x;
    for (int i = 0; i < 24; i++) {
        float cx = bez(x1, x2, u);
        if (fabsf(cx - x) < 1e-5f) break;
        if (cx < x) lo = u; else hi = u;
        u = (lo + hi) * 0.5f;
    }
    return bez(y1, y2, u);
}

// Closed-form damped spring mapped onto [0,1], identical to Motion.Spring.
inline float spring(float t, float zeta, float omega) {
    if (t >= 1.f) return 1.f;
    float damped = omega * sqrtf(1.f - zeta * zeta);
    float decay = expf(-zeta * omega * t);
    return 1.f - decay * (cosf(damped * t) + (zeta * omega / damped) * sinf(damped * t));
}

// Things that change in place.
inline float standard(float t) { return cubicBezier(0.2f, 0.f, 0.f, 1.f, t); }
// Things arriving on screen: quick start, long soft landing.
inline float enter(float t) { return cubicBezier(0.05f, 0.7f, 0.1f, 1.f, t); }
// Things leaving the screen: slow start, quick exit.
inline float exit(float t) { return cubicBezier(0.3f, 0.f, 0.8f, 0.15f, t); }
// Large, sweeping transitions (theme changes): calm start, soft landing.
inline float emphasized(float t) { return cubicBezier(0.4f, 0.f, 0.2f, 1.f, t); }
// A barely visible overshoot: switches, cards landing.
inline float springStandard(float t) { return spring(t, 0.72f, 10.f); }
// A livelier, "bouncy" spring for playful accents: the panel landing, switch thumbs.
inline float springBouncy(float t) { return spring(t, 0.5f, 12.f); }
// A gentle spring for slides that should land with a small bounce (tab underline, paging).
inline float springSoft(float t) { return spring(t, 0.62f, 11.f); }

}  // namespace philot_motion
