// In-place palette morph for a theme switch: pair the old and new UI trees by hierarchy and tween every
// Graphic's colour from its old value to its new one. No second visible copy, so nothing flashes.
#include "mod.h"
#include "motion.h"
#include <math.h>

using namespace il2cpp;
using namespace unity;

struct ColorTween {
    Handle g;
    Color from, to;
};
static const int kMaxColorTweens = 2048;
static ColorTween g_ct[kMaxColorTweens];
static int g_ctN = 0;
static float g_ctT = -1;
static float g_ctDur = 0.9f;

static void collectTweens(Obj* oldT, Obj* newT, int depth) {
    if (!alive(oldT) || !alive(newT) || depth > 24) return;
    Il2CppClass* GC = graphicClass();
    if (GC) {
        Obj* og = getComponent(gameObject(oldT), GC);
        Obj* ng = getComponent(gameObject(newT), GC);
        if (alive(og) && alive(ng) && g_ctN < kMaxColorTweens) {
            Color c0 = getColor(og), c1 = getColor(ng);
            if (fabsf(c0.r - c1.r) + fabsf(c0.g - c1.g) + fabsf(c0.b - c1.b) + fabsf(c0.a - c1.a) > 0.001f) {
                ColorTween& t = g_ct[g_ctN++];
                t.g.set(ng);
                t.from = c0;
                t.to = c1;
            }
        }
    }
    int n = childCount(oldT), m = childCount(newT);
    if (n > m) n = m;
    for (int i = 0; i < n; i++) collectTweens(childAt(oldT, i), childAt(newT, i), depth + 1);
}

static Color lerpColor(const Color& a, const Color& b, float p) {
    return Color{a.r + (b.r - a.r) * p, a.g + (b.g - a.g) * p, a.b + (b.b - a.b) * p, a.a + (b.a - a.a) * p};
}

void themeTweenClear() {
    for (int i = 0; i < g_ctN; i++) g_ct[i].g.clear();
    g_ctN = 0;
    g_ctT = -1.f;
}

void themeTweenStart(Obj* oldRoot, Obj* newRoot, float duration) {
    themeTweenClear();
    if (!alive(oldRoot) || !alive(newRoot)) return;
    g_ctDur = duration > 0.f ? duration : 0.9f;
    collectTweens(oldRoot, newRoot, 0);
    g_ctT = g_ctN > 0 ? 0.f : -1.f;
    if (g_ctT >= 0.f) {
        // the first rendered frame must still look like the old theme, not a one-frame flash of the new one
        for (int i = 0; i < g_ctN; i++) {
            Obj* g = (Obj*)g_ct[i].g.get();
            if (alive(g)) setColor(g, g_ct[i].from);
        }
    }
}

void themeTweenTick(float dt) {
    if (g_ctT < 0.f) return;
    if (dt < 0.f) dt = 0.f;
    if (dt > 0.05f) dt = 0.05f;
    g_ctT += dt;
    float t = g_ctT / g_ctDur;
    if (t > 1.f) t = 1.f;
    float e = philot_motion::standard(t);
    for (int i = 0; i < g_ctN; i++) {
        ColorTween& ct = g_ct[i];
        Obj* g = (Obj*)ct.g.get();
        if (!alive(g)) continue;
        setColor(g, lerpColor(ct.from, ct.to, e));
    }
    if (t >= 1.f) themeTweenClear();
}

void themeTweenFinish() {
    if (g_ctT < 0.f) return;
    for (int i = 0; i < g_ctN; i++) {
        Obj* g = (Obj*)g_ct[i].g.get();
        if (alive(g)) setColor(g, g_ct[i].to);
    }
    themeTweenClear();
}
