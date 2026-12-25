// The animated theme button shared by the settings panel and the score details card.
#include "mod.h"
#include "motion.h"
#include <math.h>

using namespace il2cpp;
using namespace unity;

static float clamp01(float x) { return x < 0.f ? 0.f : x > 1.f ? 1.f : x; }
static void themeIconApply(ThemeIcon& t);

void themeIconClear(ThemeIcon& t) {
    t.sun.clear();
    t.moon.clear();
    for (int i = 0; i < 4; i++) t.stars[i].clear();
    for (int i = 0; i < t.sunN; i++) t.sunParts[i].clear();
    for (int i = 0; i < t.moonN; i++) t.moonParts[i].clear();
    t.sunN = t.moonN = 0;
    t.built = false;
    t.animating = false;
}

static void sunPart(ThemeIcon& t, Obj* o) {
    if (o && t.sunN < 10) t.sunParts[t.sunN++].set(o);
}
static void moonPart(ThemeIcon& t, Obj* o) {
    if (o && t.moonN < 4) t.moonParts[t.moonN++].set(o);
}

void themeIconBuild(ThemeIcon& t, Obj* btn, int cutFrom, int cutTo, int colFrom, int colTo, float nightFrom,
                    float nightTo, bool animate, float scale) {
    themeIconClear(t);
    if (!alive(btn)) return;
    const float s = scale;
    const float u = s * 1.15f;
    t.u = u;
    t.colFrom = colFrom;
    t.colTo = colTo;
    t.cutFrom = cutFrom;
    t.cutTo = cutTo;
    t.nightFrom = nightFrom;
    t.nightTo = nightTo;
    t.elapsed = animate ? 0.f : 1.f;
    t.duration = 0.8f;
    t.animating = animate;
    t.clock = 0.f;
    Obj* parent = rt(btn);

    const float rw = 1.8f * u;  // ray stroke 1.8, round caps
    const float rl = 2.f * u;   // ray 2 long
    const float cr = 0.9f * u;  // half the stroke: a pill

    // sun rig: rotates, shrinks and fades out as night comes
    Obj* sun = newUI("sunRig", parent);
    place(sun, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{60, 60});
    t.sun.set(sun);
    Obj* sp = rt(sun);
    const float ring = 8.f * u;
    const float o = 5.66f * u;
    sunPart(t, image(sp, "sun", SPR_CIRCLE, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{9 * u, 9 * u}));
    sunPart(t, image(sp, "rayT", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{0, ring}, Vec2{rw, rl}, cr, false));
    sunPart(t, image(sp, "rayB", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{0, -ring}, Vec2{rw, rl}, cr, false));
    sunPart(t, image(sp, "rayR", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{ring, 0}, Vec2{rl, rw}, cr, false));
    sunPart(t, image(sp, "rayL", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{-ring, 0}, Vec2{rl, rw}, cr, false));
    Obj* r4 = image(sp, "rayTR", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{o, o}, Vec2{rw, rl}, cr, false);
    Obj* r5 = image(sp, "rayTL", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{-o, o}, Vec2{rw, rl}, cr, false);
    Obj* r6 = image(sp, "rayBR", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{o, -o}, Vec2{rw, rl}, cr, false);
    Obj* r7 = image(sp, "rayBL", SPR_ROUND, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{-o, -o}, Vec2{rw, rl}, cr, false);
    if (r4) setEuler(rt(r4), Vec3{0, 0, 45});
    if (r5) setEuler(rt(r5), Vec3{0, 0, -45});
    if (r6) setEuler(rt(r6), Vec3{0, 0, -45});
    if (r7) setEuler(rt(r7), Vec3{0, 0, 45});
    sunPart(t, r4);
    sunPart(t, r5);
    sunPart(t, r6);
    sunPart(t, r7);

    // moon rig: rises from below right while it turns upright and fades in
    Obj* moon = newUI("moonRig", parent);
    place(moon, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{60, 60});
    t.moon.set(moon);
    Obj* mp = rt(moon);
    moonPart(t, image(mp, "moon", SPR_CIRCLE, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{17 * u, 17 * u}));
    moonPart(t, image(mp, "cut", SPR_CIRCLE, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{4.6f * u, 4.6f * u},
                      Vec2{15 * u, 15 * u}));
    Obj* mstar = image(mp, "star", SPR_SOLID, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{6 * u, 6 * u},
                       Vec2{4.2f * u, 4.2f * u});
    if (mstar) setEuler(rt(mstar), Vec3{0, 0, 45});
    moonPart(t, mstar);

    // four little stars around the moon: they come in staggered and keep twinkling
    static const float sx[4] = {-14.f, 13.f, 16.f, -11.f};
    static const float sy[4] = {10.5f, 13.f, -8.f, -13.f};
    static const float ss[4] = {4.2f, 3.2f, 3.8f, 2.8f};
    for (int i = 0; i < 4; i++) {
        Obj* st = image(parent, "twinkle", SPR_SOLID, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f},
                        Vec2{sx[i] * u, sy[i] * u}, Vec2{ss[i] * u, ss[i] * u});
        if (st) setEuler(rt(st), Vec3{0, 0, 45});
        t.stars[i].set(st);
    }

    t.built = true;
    themeIconApply(t);
}

static void themeIconApply(ThemeIcon& t) {
    float p = 1.f;
    if (t.animating) p = t.duration > 0.f ? t.elapsed / t.duration : 1.f;
    if (p > 1.f) p = 1.f;
    if (t.animating) p = philot_motion::standard(p);  // same curve as the palette morph, so the moon's cut matches the button
    float night = t.nightFrom + (t.nightTo - t.nightFrom) * p;
    if (night < 0.f) night = 0.f;
    if (night > 1.f) night = 1.f;
    t.night = night;
    int col = themeMix(t.colFrom, t.colTo, p);
    int cut = themeMix(t.cutFrom, t.cutTo, p);
    const float u = t.u;
    const float cl = t.clock;
    const float np = philot_motion::emphasized(night);

    Obj* sun = (Obj*)t.sun.get();
    if (alive(sun)) {
        float sa = clamp01((0.62f - night) / 0.55f);
        float sn = clamp01(night / 0.62f);
        setEuler(sun, Vec3{0, 0, 115.f * np});
        setScale(sun, 1.f - 0.62f * philot_motion::emphasized(sn));
        Color c = rgb(col, sa);
        for (int i = 0; i < t.sunN; i++) {
            Obj* o = (Obj*)t.sunParts[i].get();
            if (alive(o)) setColor(o, c);
        }
    }

    Obj* moon = (Obj*)t.moon.get();
    if (alive(moon)) {
        float mr = clamp01((night - 0.30f) / 0.70f);
        float me = philot_motion::emphasized(mr);
        setPos(moon, Vec2{(1.f - me) * 8.f * u, -(1.f - me) * 26.f * u});
        setEuler(moon, Vec3{0, 0, -38.f * (1.f - me)});
        setScale(moon, 0.68f + 0.32f * me);
        float ma = clamp01(mr * 1.6f);
        for (int i = 0; i < t.moonN; i++) {
            Obj* o = (Obj*)t.moonParts[i].get();
            if (alive(o)) setColor(o, rgb(i == 1 ? cut : col, ma));
        }
    }

    for (int i = 0; i < 4; i++) {
        Obj* s = (Obj*)t.stars[i].get();
        if (!alive(s)) continue;
        float d = 0.48f + 0.09f * i;
        float sr = clamp01((night - d) / 0.24f);
        float se = philot_motion::emphasized(sr);
        float tw = 0.62f + 0.38f * sinf(cl * 2.1f + i * 1.7f);
        setColor(s, rgb(col, se * tw));
        setScale(rt(s), (0.65f + 0.35f * se) * (0.85f + 0.15f * sinf(cl * 1.6f + i * 2.3f)));
    }
}

void themeIconTick(ThemeIcon& t, float dt) {
    if (!t.built) return;
    if (dt < 0.f) dt = 0.f;
    if (dt > 0.1f) dt = 0.1f;
    if (t.animating) {
        t.elapsed += dt;
        if (t.elapsed >= t.duration) {
            t.elapsed = t.duration;
            t.animating = false;
        }
    }
    t.clock += dt;
    themeIconApply(t);
}
