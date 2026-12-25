// RKS with 3 decimals.
//
// The top-right player bar (PlayerBarControl: avatar, challenge rank, RKS) writes GameInformation.RankingScore
// into its `rank` Text once, in Start, with 2 decimals; the account page (StatsFrameController.rks) the same. Both
// are rewritten with 3 decimals right after their Start.
#include "mod.h"

using namespace il2cpp;
using namespace unity;

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_PBC_Start, orig_SFC_Start;
static struct {
    Il2CppClass *GI;
    const MethodInfo *get, *overflow;
    int pbcRank, sfcRks;
} K;

static bool rksNow(float* out) {
    FieldInfo* f = K.GI ? il2cpp_class_get_field_from_name(K.GI, "_main") : nullptr;
    Obj* gi = nullptr;
    if (f) il2cpp_field_static_get_value(f, &gi);
    if (!gi || !K.get) return false;
    *out = callm<float>(K.get, gi);
    return *out >= 0 && *out < 100;
}
static int thousandths(float v) { return (int)(v * 1000 + 0.5f); }
// The game writes its 2-decimal RKS again after Start (1.3.3 and older wrote ours once: the bar was back to 2
// decimals). Every text we write is kept with the string we put there; keepFrame writes it again whenever the game
// has replaced it.
struct Kept {
    Handle t, s;
};
static Kept g_kept[4];
static void keepText(Obj* t, Il2CppString* s) {
    int slot = -1;
    for (int i = 0; i < 4 && slot < 0; i++)
        if (g_kept[i].t.get() == t) slot = i;
    for (int i = 0; i < 4 && slot < 0; i++)
        if (!alive((Obj*)g_kept[i].t.get())) slot = i;
    if (slot < 0) slot = 0;
    if (g_kept[slot].t.get() != t) g_kept[slot].t.set(t);
    g_kept[slot].s.set(s);
}
static void showRks(Obj* t, float v) {
    char b[24];
    snprintf(b, sizeof b, "%d.%03d", thousandths(v) / 1000, thousandths(v) % 1000);
    Il2CppString* s = str(b);
    setTextStr(t, s);
    keepText(t, s);
}
// the game's own two decimals (g_cfg.rksFull off): the same as its PlayerBarControl / StatsFrameController text
static void showRks2(Obj* t, float v) {
    int h = (int)(v * 100 + 0.5f);
    char b[24];
    snprintf(b, sizeof b, "%d.%02d", h / 100, h % 100);
    Il2CppString* s = str(b);
    setTextStr(t, s);
    keepText(t, s);
}
static void wide(Obj* t) {
    if (K.overflow) callm<void>(K.overflow, t, 1);  // Overflow: one more digit must not be cut off
}

// every frame: a kept RKS text the game rewrote gets the chosen format again; switching g_cfg.rksFull applies at once
static void keepFrame(void*) {
    static bool lastFull = true;
    bool modeChanged = lastFull != g_cfg.rksFull;
    lastFull = g_cfg.rksFull;
    for (Kept& k : g_kept) {
        Obj* t = (Obj*)k.t.get();
        if (!t) continue;
        if (!alive(t)) {
            k.t.clear();
            k.s.clear();
            continue;
        }
        Il2CppString* mine = (Il2CppString*)k.s.get();
        bool same = mine && textStr(t) == mine;
        if (same && !modeChanged) continue;
        float now;
        if (!rksNow(&now)) continue;
        if (g_cfg.rksFull) {
            wide(t);
            showRks(t, now);
        } else {
            showRks2(t, now);
        }
        static int logged = 0;
        if (logged++ < 2) LOG("rks: the game rewrote the RKS text, back to %s", g_cfg.rksFull ? "3 decimals" : "2 decimals");
    }
}
static void keepOn() {
    static bool registered = false;
    if (!registered) {
        registered = true;
        onEveryFrame(keepFrame);
    }
}

static void hk_PBC_Start(Obj* self, const MethodInfo* m) {
    orig_PBC_Start(self, m);
    Obj* t = K.pbcRank >= 0 ? fld<Obj*>(self, K.pbcRank) : nullptr;
    float now;
    if (!alive(t) || !rksNow(&now)) return;
    keepOn();
    if (!g_cfg.rksFull) {
        showRks2(t, now);
        return;
    }
    wide(t);
    showRks(t, now);
}

static void hk_SFC_Start(Obj* self, const MethodInfo* m) {
    orig_SFC_Start(self, m);
    Obj* t = K.sfcRks >= 0 ? fld<Obj*>(self, K.sfcRks) : nullptr;
    float now;
    if (!alive(t) || !rksNow(&now)) return;
    keepOn();
    if (!g_cfg.rksFull) {
        showRks2(t, now);
        return;
    }
    wide(t);
    showRks(t, now);
}

bool rksInstall() {
    K.GI = findClass("", "GameInformation");
    Il2CppClass* PBC = findClass("", "PlayerBarControl");
    Il2CppClass* SFC = findClass("", "StatsFrameController");
    Il2CppClass* Txt = findClass("UnityEngine.UI", "Text");
    K.get = K.GI ? findMethod(K.GI, "get_RankingScore", 0) : nullptr;
    K.overflow = Txt ? findMethod(Txt, "set_horizontalOverflow", 1) : nullptr;
    K.pbcRank = PBC ? fieldOffset(PBC, "rank") : -1;
    K.sfcRks = SFC ? fieldOffset(SFC, "rks") : -1;
    const MethodInfo* pbcStart = PBC ? findMethod(PBC, "Start", 0) : nullptr;
    const MethodInfo* sfcStart = SFC ? findMethod(SFC, "Start", 0) : nullptr;
    if (K.get && pbcStart && K.pbcRank >= 0) orig_PBC_Start = (VoidFn)hookMethod(pbcStart, (void*)hk_PBC_Start);
    if (K.get && sfcStart && K.sfcRks >= 0) orig_SFC_Start = (VoidFn)hookMethod(sfcStart, (void*)hk_SFC_Start);
    LOG("rks: 3 decimals in the player bar %s, account page %s", orig_PBC_Start ? "on" : "off",
        orig_SFC_Start ? "on" : "off");
    return orig_PBC_Start != nullptr;
}
