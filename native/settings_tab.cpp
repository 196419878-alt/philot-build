// "测试": an extra tab on the game's own settings page. The game's tab labels
// are Text objects laid out over separate Button hit areas, so the new tab is a
// copy of the "其他" label (relabelled 测试, with its own Button so it is
// tappable), plus a copy of the moving highlight parked under it. Choosing 测试
// shows the 其他 page (the game's tab arrays are fixed at three entries); the
// game's own highlight is hidden while 测试 is selected.
#include "mod.h"
#include "motion.h"
#include <stdio.h>
#include <string.h>

using namespace il2cpp;
using namespace unity;

namespace unity {
bool embeddedSplash(int which, const unsigned char** data, int* size, int* w, int* h);  // assets.cpp
}

namespace {

typedef void (*TabFn)(Obj*, int, const MethodInfo*);

struct Hooks {
    Il2CppClass *setting = nullptr, *slider = nullptr, *tabCtrl = nullptr, *mlts = nullptr;
    Il2CppClass* layoutGroup = nullptr;
    Il2CppClass* selectable = nullptr;
    int fSliderController = -1, fSliderRT = -1, fTabTitles = -1, fTabScroll = -1;
    const MethodInfo *changeTab = nullptr, *localeText = nullptr, *setTransition = nullptr;
    TabFn origChangeTab = nullptr;
    bool installed = false;
};

struct Live {
    Obj* setting = nullptr;
    Handle label;   // the new tab's label copy (visible + clickable)
    Handle marker;  // our own white highlight (a parallelogram Image we animate; no game animator fights it)
    Obj* labelGo = nullptr;
    Obj* markerGo = nullptr;
    Obj* labelText = nullptr;  // Text component of labelGo
    Obj* labelBase = nullptr;  // the game's "其他" label GameObject
    Obj* otherLabelText = nullptr;  // the Text component of labelBase
    Obj* gameSlider = nullptr; // the game's own highlight GameObject (hidden while 测试 is selected)
    Obj* sliderCtrl = nullptr; // its SettingTabSliderController (unused now; kept for reference)
    Obj* otherGo = nullptr;    // the "其他" button
    Obj* prevGo = nullptr;     // the button before it
    Color otherSelColor;
    Color testUnselColor;
    Vec2 hiFrom{0, 0};   // where the highlight starts (the 其他 slot), world units
    uint64_t hiT0 = 0;   // when the slide started (monotonic ns, perfNow)
    bool colorsSwapped = false;
    bool built = false;
    bool pending = false;
    bool testOn = false;
    bool entering = false;
    int wait = 0;
    int assertIn = 0;
    int placeIn = 0;
};

static Hooks H;
static Live L;

// ---- the 测试 page: a native-looking 开屏样式 picker drawn over the content area ----
// The three choices map to the stored splash versions: 2.0 -> 1, 3.0 -> 3, 4.0 -> 4 (style 2 was dropped). There is no
// "follow the original" entry: the picker opens on whichever style is currently stored.
static const int kStylePref[3] = {1, 3, 4};
static const char* const kStyleName[3] = {"2.0", "3.0", "4.0"};

static Handle g_setting;      // the live Setting (kept alive so the per-frame watchdog can check it)
static Handle g_page;         // our overlay canvas root
static Handle g_contentOther;  // the 其他 page, hidden while the picker is up
static Handle g_tab[3];       // parallelogram option buttons
static Handle g_tabTx[3];     // their label Texts (recoloured when the selection changes)
static Handle g_tabBorder[3]; // the selected option's outline
static Handle g_tabLock[3];   // the badge on an option the save has not unlocked yet
static Handle g_bigFrame;     // parallelogram mask that clips the big preview
static Handle g_bigRaw;       // RawImage showing the embedded preview pixels
static Handle g_bigPh;        // placeholder text when a preview cannot be built
static Pixels g_bigPix;       // the preview texture + pixel array (reused while the size stays)
static Handle g_current;      // "当前：…" label
static int g_style = 1;       // stored splash version: 1/3/4
static int g_pageWait = -1;   // > 0: frames until the picker is built (the tab animation settles first)
static bool g_pageOpen = false;
static bool g_wantTest = false;   // a tap on 测试 was seen in willRenderCanvases: select it from Update instead
static bool g_readyBuild = false; // the picker is due: build it from Update (never during a canvas rebuild)

static void closeTestPage(bool fade);
static void onTestTab(void*);

static float absf(float v) { return v < 0 ? -v : v; }
static float lum(Color c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; }

// add a Mask to a graphic (its sprite alpha becomes the stencil) and optionally hide the graphic itself, so a child
// RawImage is clipped to that shape
static void maskGraphic(Obj* im, bool show) {
    Il2CppClass* mk = findClass("UnityEngine.UI", "Mask");
    Obj* m = (alive(im) && mk) ? addComponent(gameObject(im), mk) : nullptr;
    if (!alive(m)) {
        LOG("splash: Mask unavailable");
        return;
    }
    const MethodInfo* sm = findMethod(mk, "set_showMaskGraphic", 1);
    if (sm) callm<void>(sm, m, show);
}

static bool textOf(Obj* textComp, char* out, int cap) {
    out[0] = 0;
    Il2CppString* s = textStr(textComp);
    return s && utf8(s, out, cap) > 0;
}

static Obj* labelOf(Obj* go) {
    Obj* t = getComponent(go, textClass());
    if (alive(t)) return t;
    Il2CppArray* ts = componentsInChildren(go, textClass());
    for (uintptr_t i = 0; ts && i < ts->max_length; i++) {
        Obj* c = (Obj*)arrayData(ts)[i];
        if (alive(c)) return c;
    }
    return nullptr;
}

// the Text under `rootGo` whose string is exactly `s`
static Obj* findTextByString(Obj* rootGo, const char* s, Obj** outGo) {
    if (!s || !*s) return nullptr;
    char b[128];
    Il2CppArray* ts = componentsInChildren(rootGo, textClass());
    for (uintptr_t i = 0; ts && i < ts->max_length; i++) {
        Obj* t = (Obj*)arrayData(ts)[i];
        if (!alive(t)) continue;
        Obj* go = gameObject(t);
        if (!alive(go) || !activeInHierarchy(go)) continue;
        if (textOf(t, b, sizeof b) && !strcmp(b, s)) {
            if (outGo) *outGo = go;
            return t;
        }
    }
    return nullptr;
}

// the localized text of SettingTabController.tabTitles[i]
static bool titleAt(Obj* ctrl, int i, char* out, int cap) {
    out[0] = 0;
    if (!alive(ctrl) || H.fTabTitles < 0 || !H.localeText) return false;
    Il2CppArray* a = fld<Il2CppArray*>(ctrl, H.fTabTitles);
    if (!a || (uintptr_t)i >= a->max_length) return false;
    Obj* m = (Obj*)arrayData(a)[i];
    if (!alive(m)) return false;
    Il2CppString* s = callm<Il2CppString*>(H.localeText, m);
    return s && utf8(s, out, cap) > 0;
}

struct Cand {
    Obj* go;
    float cx;
};

// Fallback: the two rightmost buttons on the highlight's row.
static bool pickRow(Obj* rootGo, Obj* sliderRT, Obj** other, Obj** prev) {
    float sx0, sx1, sy0, sy1;
    if (!screenBounds(sliderRT, &sx0, &sx1, &sy0, &sy1)) return false;
    float scy = (sy0 + sy1) * 0.5f, sh = sy1 - sy0, tol = sh > 50 ? sh : 50;
    Il2CppArray* bs = componentsInChildren(rootGo, buttonClass());
    Cand c[24];
    int n = 0;
    for (uintptr_t i = 0; bs && i < bs->max_length && n < 24; i++) {
        Obj* b = (Obj*)arrayData(bs)[i];
        Obj* go = alive(b) ? gameObject(b) : nullptr;
        if (!alive(go) || !activeInHierarchy(go)) continue;
        float x0, x1, y0, y1;
        if (!screenBounds(rt(go), &x0, &x1, &y0, &y1)) continue;
        if (absf((y0 + y1) * 0.5f - scy) > tol) continue;
        c[n].go = go;
        c[n].cx = (x0 + x1) * 0.5f;
        n++;
    }
    if (n < 2) return false;
    for (int i = 1; i < n; i++) {  // descending by x
        Cand k = c[i];
        int j = i - 1;
        while (j >= 0 && c[j].cx < k.cx) {
            c[j + 1] = c[j];
            j--;
        }
        c[j + 1] = k;
    }
    if (absf(c[0].cx - c[1].cx) < 4.f) return false;  // not laid out yet
    *other = c[0].go;
    *prev = c[1].go;
    return true;
}

// the Button under `rootGo` that a label sits on (smallest containing one)
static Obj* buttonForLabel(Obj* rootGo, Obj* labelGo) {
    float lx0, lx1, ly0, ly1;
    if (!alive(labelGo) || !worldBounds(rt(labelGo), &lx0, &lx1, &ly0, &ly1)) return nullptr;
    float cx = (lx0 + lx1) * 0.5f, cy = (ly0 + ly1) * 0.5f;
    Il2CppArray* bs = componentsInChildren(rootGo, buttonClass());
    Obj* best = nullptr;
    float bestScore = 1e30f;
    for (uintptr_t i = 0; bs && i < bs->max_length; i++) {
        Obj* b = (Obj*)arrayData(bs)[i];
        Obj* go = alive(b) ? gameObject(b) : nullptr;
        if (!alive(go) || !activeInHierarchy(go)) continue;
        float x0, x1, y0, y1;
        if (!worldBounds(rt(go), &x0, &x1, &y0, &y1)) continue;
        float mx = (x1 - x0) * 0.25f, my = (y1 - y0) * 0.25f;
        bool inside = cx >= x0 - mx && cx <= x1 + mx && cy >= y0 - my && cy <= y1 + my;
        float score = inside ? (x1 - x0) * (y1 - y0) : 1e12f + absf(cx - (x0 + x1) * 0.5f);
        if (score < bestScore) {
            bestScore = score;
            best = go;
        }
    }
    return best;
}

// the Text sitting on `btnGo` (for when the localized titles are unavailable)
static Obj* nearestLabelToButton(Obj* rootGo, Obj* btnGo, Obj** outGo) {
    float bx0, bx1, by0, by1;
    if (!alive(btnGo) || !worldBounds(rt(btnGo), &bx0, &bx1, &by0, &by1)) return nullptr;
    float cx = (bx0 + bx1) * 0.5f, cy = (by0 + by1) * 0.5f;
    Il2CppArray* ts = componentsInChildren(rootGo, textClass());
    Obj* best = nullptr;
    float bestD = 1e30f;
    for (uintptr_t i = 0; ts && i < ts->max_length; i++) {
        Obj* t = (Obj*)arrayData(ts)[i];
        if (!alive(t)) continue;
        Obj* go = gameObject(t);
        if (!alive(go) || !activeInHierarchy(go)) continue;
        float x0, x1, y0, y1;
        if (!worldBounds(rt(go), &x0, &x1, &y0, &y1)) continue;
        float tx = (x0 + x1) * 0.5f, ty = (y0 + y1) * 0.5f;
        float mx = (bx1 - bx0) * 0.3f, my = (by1 - by0) * 0.3f;
        if (tx < bx0 - mx || tx > bx1 + mx || ty < by0 - my || ty > by1 + my) continue;
        float d = absf(tx - cx) + absf(ty - cy);
        if (d < bestD) {
            bestD = d;
            best = t;
            if (outGo) *outGo = go;
        }
    }
    return best;
}

// keep the label one tab step to the right of the "其他" label
static void placeLabel() {
    if (!alive(L.labelGo) || !alive(L.labelBase) || !alive(L.otherGo)) return;
    float lx0, lx1, ly0, ly1, ox0, ox1, oy0, oy1, cx0, cx1, cy0, cy1;
    if (!worldBounds(rt(L.labelBase), &lx0, &lx1, &ly0, &ly1)) return;
    if (!worldBounds(rt(L.otherGo), &ox0, &ox1, &oy0, &oy1)) return;
    if (!worldBounds(rt(L.labelGo), &cx0, &cx1, &cy0, &cy1)) return;
    float stepX = ox1 - ox0;  // about one tab width (used when no previous tab is known)
    float stepY = 0;
    float px0, px1, py0, py1;
    if (alive(L.prevGo) && L.prevGo != L.otherGo && worldBounds(rt(L.prevGo), &px0, &px1, &py0, &py1)) {
        stepX = (ox0 + ox1) * 0.5f - (px0 + px1) * 0.5f;
        stepY = (oy0 + oy1) * 0.5f - (py0 + py1) * 0.5f;
    }
    float targetX = (lx0 + lx1) * 0.5f + stepX;
    float targetY = (ly0 + ly1) * 0.5f + stepY;
    float dx = targetX - (cx0 + cx1) * 0.5f;
    float dy = targetY - (cy0 + cy1) * 0.5f;
    if (absf(dx) < 1.f && absf(dy) < 1.f) return;  // already in place: don't jitter it
    Vec3 wp = worldPos(rt(L.labelGo));
    wp.x += dx;
    wp.y += dy;
    setWorldPos(rt(L.labelGo), wp);
}

// ---------- the 测试 page ----------
static float canvasW() {
    Vec2 s = screenSize();
    return s.y > 0 ? s.x * canvasH() / s.y : 1920;
}

static void showContentOther(bool on) {
    Obj* c = (Obj*)g_contentOther.get();
    if (alive(c)) setActive(gameObject(c), on);  // tabScrollContents holds Transforms, not GameObjects
}

static void closeTestPage(bool fade) {
    Obj* root = (Obj*)g_page.get();
    if (alive(root)) {
        if (fade) uiFadeAway(root);
        else destroy(gameObject(root));
    }
    g_page.clear();
    g_pageOpen = false;
    g_pageWait = -1;
    showContentOther(true);
    g_contentOther.clear();
    for (int i = 0; i < 3; i++) {
        g_tab[i].clear();
        g_tabTx[i].clear();
        g_tabBorder[i].clear();
        g_tabLock[i].clear();
    }
    pixelsFree(g_bigPix);
    g_bigFrame.clear();
    g_bigRaw.clear();
    g_bigPh.clear();
    g_current.clear();
}

// display index (0..2) of the option showing `style`, or -1
static int cardForStyle(int style) {
    for (int i = 0; i < 3; i++)
        if (kStylePref[i] == style) return i;
    return -1;
}

// upload the embedded preview pixels for option ci into the RawImage; false on failure
static bool uploadPreview(int ci, Obj* raw) {
    if (ci < 0 || ci > 2) return false;
    const unsigned char* d = nullptr;
    int n = 0, w = 0, h = 0;
    if (!embeddedSplash(ci, &d, &n, &w, &h)) {
        LOG("splash: preview %d missing", ci);
        return false;
    }
    uint8_t* buf = pixelsBegin(g_bigPix, w, h);
    if (!buf) {
        LOG("splash: preview %d pixelsBegin failed (%dx%d)", ci, w, h);
        return false;
    }
    memcpy(buf, d, (size_t)w * h * 4);
    pixelsEnd(g_bigPix, raw);
    LOG("splash: preview %d ok (%dx%d, %d bytes)", ci, w, h, n);
    return true;
}

static void paintStyle() {
    int maxStyle = splashUnlockedMax();
    for (int i = 0; i < 3; i++) {
        Obj* bg = (Obj*)g_tab[i].get();
        Obj* tx = (Obj*)g_tabTx[i].get();
        Obj* border = (Obj*)g_tabBorder[i].get();
        Obj* lock = (Obj*)g_tabLock[i].get();
        bool locked = kStylePref[i] > maxStyle;
        bool sel = !locked && kStylePref[i] == g_style;
        if (alive(bg)) {
            setColor(bg, locked ? Color{1, 1, 1, 0.045f} : sel ? rgb(0xEDEAE2) : Color{1, 1, 1, 0.10f});
            setRaycast(bg, !locked);
        }
        if (alive(tx)) setColor(tx, locked ? rgb(0x737884) : sel ? rgb(0x23262E) : rgb(0xCFCBC0));
        if (alive(border)) {
            setColor(border, sel ? Color{1, 1, 1, 0.92f} : Color{1, 1, 1, 0});
            setActive(gameObject(border), true);
        }
        if (alive(lock)) setActive(gameObject(lock), locked);
    }
    Obj* raw = (Obj*)g_bigRaw.get();
    Obj* ph = (Obj*)g_bigPh.get();
    int ci = cardForStyle(g_style);
    bool shown = alive(raw) && uploadPreview(ci, raw);
    if (shown) {
        setActive(gameObject(raw), true);
        if (alive(ph)) setActive(gameObject(ph), false);
    } else {  // no pixels: keep the frame and say so
        if (alive(raw)) setActive(gameObject(raw), false);
        if (alive(ph)) {
            setText(ph, T("预览不可用", "Preview unavailable"));
            setActive(gameObject(ph), true);
        }
    }
    Obj* cur = (Obj*)g_current.get();
    if (alive(cur)) {
        char b[64];
        const char* nm = "?";
        for (int i = 0; i < 3; i++)
            if (kStylePref[i] == g_style) nm = kStyleName[i];
        snprintf(b, sizeof b, T("当前：%s", "Current: %s"), nm);
        setText(cur, b);
    }
}

static void onPickStyle(void* u) {
    int i = (int)(intptr_t)u;  // display index 0..2
    if (i < 0 || i > 2 || kStylePref[i] > splashUnlockedMax()) return;
    g_style = kStylePref[i];
    splashStyleSet(g_style);
    paintStyle();
}

static void buildTestPage() {
    LOG("splash: test page build begin");
    Obj* setting = (Obj*)g_setting.get();
    if (!alive(setting) || H.fTabScroll < 0) {
        LOG("splash: test page skipped (setting %d, scroll %d)", alive(setting) ? 1 : 0, H.fTabScroll);
        return;
    }
    Obj* root = overlayCanvas("PhilotSplashTest", 32000);
    LOG("splash: overlay canvas=%p", (void*)root);
    if (!alive(root)) return;
    g_page.set(root);

    // hide the 其他 page underneath (re-shown when the picker closes)
    Il2CppArray* arr = fld<Il2CppArray*>(setting, H.fTabScroll);
    Obj* content = (arr && arr->max_length > 2) ? (Obj*)arrayData(arr)[2] : nullptr;
    if (alive(content)) {
        g_contentOther.set(content);
        setActive(gameObject(content), false);  // Transform[]: SetActive needs its GameObject
    }
    LOG("splash: other page hidden (content=%d)", alive(content) ? 1 : 0);

    float Hc = canvasH(), Wc = canvasW();
    float sw = Wc - 96;
    if (sw > 1180) sw = 1180;
    if (sw < 560) sw = Wc - 48;
    const float padX = 40, gap = 22, padT = 30, padB = 30, headerH = 58;
    float innerW = sw - 2 * padX;
    float prevH = innerW * 10.f / 16.f;  // 16:10, like the thumbnails
    if (prevH > Hc * 0.42f) prevH = Hc * 0.42f;  // big, but kept on screen on short canvases
    float prevW = prevH * 16.f / 10.f;
    const float tabsH = 62;
    float sh = padT + headerH + gap + prevH + gap + tabsH + padB;

    // No panel: the picker is drawn directly on the game's own settings background.
    Obj* srt = root;

    // layout cursor from the top (lifted a little above centre, as requested)
    float topY = sh * 0.5f + Hc * 0.05f;
    float y = topY - padT;
    float headerCy = y - headerH * 0.5f;
    y -= headerH + gap;
    float prevCy = y - prevH * 0.5f;
    y -= prevH + gap;
    float tabCy = y - tabsH * 0.5f;

    // header: title on the left, the current choice on the right
    text(srt, T("开屏样式", "Splash style"), 30, rgb(0xF4F2EC), MiddleLeft, true, Vec2{0, 0.5f}, Vec2{0, 0.5f},
         Vec2{-sw * 0.5f + padX, headerCy}, Vec2{sw - 2 * padX, 44});
    g_current.set(text(srt, "", 22, rgb(0xBDB9AE), MiddleRight, false, Vec2{1, 0.5f}, Vec2{1, 0.5f},
                       Vec2{sw * 0.5f - padX, headerCy}, Vec2{sw - 2 * padX, 40}));

    // the big preview of the selected style, clipped to the game's parallelogram shape
    Obj* para = parallelogramSprite();
    if (!alive(para)) LOG("splash: parallelogram sprite unavailable");
    Obj* frame = image(srt, "previewFrame", SPR_SOLID, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{0, prevCy},
                       Vec2{prevW, prevH}, 0, false);
    if (alive(para)) setImageSprite(frame, para);
    maskGraphic(frame, false);  // the frame is only a stencil: the RawImage fills it
    Obj* raw = rawImage(rt(frame), "preview", Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{prevW, prevH});
    Obj* ph = text(rt(frame), "", 26, rgb(0x9AA0AE), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
                   Vec2{0, 0}, Vec2{prevW - 48, prevH - 40});
    g_bigFrame.set(frame);
    g_bigRaw.set(raw);
    g_bigPh.set(ph);
    LOG("splash: preview objs raw=%p ph=%p", (void*)raw, (void*)ph);

    // the game-style parallelogram option tabs: 2.0 / 3.0 / 4.0
    int maxStyle = splashUnlockedMax();
    float tw = (innerW - 2 * gap) / 3.f;
    for (int i = 0; i < 3; i++) {
        float x = (i - 1.f) * (tw + gap);
        bool locked = kStylePref[i] > maxStyle;
        Obj* border = image(srt, "tabBorder", SPR_SOLID, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f}, Vec2{x, tabCy},
                            Vec2{tw + 8, tabsH + 8}, 0, false);
        if (alive(para)) setImageSprite(border, para);
        Obj* bg = image(srt, "tab", SPR_SOLID, Color{1, 1, 1, 0.10f}, Vec2{0.5f, 0.5f}, Vec2{x, tabCy},
                        Vec2{tw, tabsH}, 0, !locked);
        if (alive(para)) setImageSprite(bg, para);
        Obj* tx = text(rt(bg), kStyleName[i], 26, rgb(0xCFCBC0), MiddleCenter, true, Vec2{0.5f, 0.5f},
                       Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{tw - 26, tabsH});
        Obj* lock = image(rt(bg), "lock", SPR_CIRCLE, Color{0, 0, 0, 0.58f}, Vec2{1, 1}, Vec2{-15, -12},
                          Vec2{30, 30}, 0, false);
        text(rt(lock), T("锁", "L"), 15, rgb(0xEDEAE2), MiddleCenter, true, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
             Vec2{0, 0}, Vec2{30, 30});
        setActive(gameObject(lock), locked);
        if (!locked) onClick(gameObject(bg), nullptr, onPickStyle, (void*)(intptr_t)i);
        g_tabBorder[i].set(border);
        g_tab[i].set(bg);
        g_tabTx[i].set(tx);
        g_tabLock[i].set(lock);
    }

    g_pageOpen = true;
    LOG("splash: tabs done, paint begin");
    paintStyle();
    LOG("splash: paint done");
    LOG("splash: test page built (style %d, content %d, preview %dx%d)", g_style, alive(content) ? 1 : 0, (int)prevW,
        (int)prevH);
}

// Runs every frame (registered from a main-thread hook): builds the picker after the tab animation and drops it if
// the settings page goes away while 测试 is still selected (the overlay lives on its own canvas).
static void pageTick(void*) {
    // The game's UGUI raycast never reaches our cloned label (something above it eats the tap), so read the raw
    // touches: a tap inside the 测试 label's screen box selects the tab, whatever is drawn over it.
    if (L.built && !L.testOn && alive(L.labelGo) && alive(L.setting)) {
        float x0, x1, y0, y1;
        if (screenBounds(rt(L.labelGo), &x0, &x1, &y0, &y1)) {
            TouchInfo tt[8];
            int n = touches(tt, 8);
            static bool down = false;
            static int id = -1;
            for (int i = 0; i < n; i++) {
                Vec2 p = tt[i].pos;
                bool in = p.x >= x0 - 110 && p.x <= x1 + 110 && p.y >= y0 - 18 && p.y <= y1 + 18;
                if (tt[i].phase == 0 && in) {
                    down = true;
                    id = tt[i].id;
                } else if (down && tt[i].id == id && (tt[i].phase == 3 || tt[i].phase == 4)) {
                    bool hit = in;
                    down = false;
                    id = -1;
                    if (hit && tt[i].phase == 3) g_wantTest = true;  // handled from Setting.Update, not here
                }
            }
        }
    }
    if (L.testOn) {  // final writer: runs after the game's animation phase, so the swap always shows
        if (alive(L.otherLabelText)) setColor(L.otherLabelText, L.testUnselColor);
        if (alive(L.labelText)) setColor(L.labelText, L.otherSelColor);
    }
    if (g_pageWait > 0) {
        if (!alive((Obj*)g_setting.get())) {
            g_pageWait = -1;
            g_setting.clear();
            return;
        }
        if (--g_pageWait == 0) g_readyBuild = true;  // build it from Setting.Update, not during a canvas rebuild
        if (g_pageWait == 19 || g_pageWait == 10 || g_pageWait == 0)
            LOG("splash: pageWait=%d", g_pageWait);
        return;
    }
    if (g_pageOpen && !alive((Obj*)g_setting.get())) {
        closeTestPage(false);
        g_setting.clear();
    }
}

static void enterTest() {
    if (!L.built) { LOG("enterTest: not built"); return; }
    LOG("enterTest: begin");
    // Our own white highlight (a plain parallelogram Image with a centred pivot, so worldPos == its centre). The game's
    // own highlight is hidden and we animate ours, so no game animator/controller/coroutine can fight the slide.
    if (!alive(L.markerGo) && alive(L.gameSlider)) {
        Obj* gsRT = rt(L.gameSlider);
        LOG("enterTest: gsRT=%p", (void*)gsRT);
        Obj* parent = parentOf(gsRT);
        if (!alive(parent)) parent = parentOf(rt(L.labelBase));
        LOG("enterTest: parent=%p", (void*)parent);
        RectInfo ri{};
        Vec2 hiSize = ri.size;
        if (!rectInfo(gsRT, &ri) || ri.size.x < 10.f || ri.size.y < 10.f) {
            RectInfo bi{};
            if (alive(L.otherGo) && rectInfo(rt(L.otherGo), &bi)) hiSize = bi.size;  // fall back to the tab button size
        } else {
            hiSize = ri.size;
        }
        if (hiSize.x < 10.f || hiSize.y < 10.f) hiSize = Vec2{200, 64};
        float gx0, gx1, gy0, gy1;
        bool haveStart = worldBounds(gsRT, &gx0, &gx1, &gy0, &gy1);
        LOG("enterTest: geo hi=%.1fx%.1f start=%d", hiSize.x, hiSize.y, haveStart ? 1 : 0);
        Obj* m = alive(parent) ? image(parent, "philotHighlight", SPR_SOLID, rgb(0xEDEAE2), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                                         hiSize, 0, false)
                               : nullptr;
        LOG("enterTest: marker=%p", (void*)m);
        if (alive(m)) {
            Obj* mrt = rt(m);
            Obj* para = parallelogramSprite();
            LOG("enterTest: mrt=%p para=%p", (void*)mrt, (void*)para);
            if (alive(para)) setImageSprite(m, para);
            ignoreLayout(gameObject(m));  // survive a layout group (addComponent needs the GameObject)
            float cx = haveStart ? (gx0 + gx1) * 0.5f : 0.f;
            float cy = haveStart ? (gy0 + gy1) * 0.5f : 0.f;
            Vec3 wp = worldPos(mrt);
            wp.x = cx;
            wp.y = cy;
            setWorldPos(mrt, wp);  // start exactly where the game's highlight was (the 其他 slot)
            LOG("enterTest: setWorldPos ok");
            int idx = siblingIndex(gsRT);
            if (idx >= 0) setSiblingIndex(mrt, idx);  // same draw order as the original (below the labels)
            LOG("enterTest: sibling idx=%d", idx);
            setActive(gameObject(m), true);
            LOG("enterTest: marker active");
            L.markerGo = m;
            L.marker.set(m);
            L.hiFrom = Vec2{cx, cy};
            L.hiT0 = perfNow();
        }
        setActive(L.gameSlider, false);  // hide the game's own highlight while 测试 is selected
        LOG("enterTest: game slider hidden");
    }
    Obj* ot = L.otherLabelText;
    Obj* tt = L.labelText;
    if (alive(ot) && alive(tt)) {  // 其他 is no longer the selected tab: swap the colours
        setColor(ot, L.testUnselColor);  // 其他 looks unselected (light)
        setColor(tt, L.otherSelColor);   // 测试 looks selected (dark, on the white highlight)
        L.colorsSwapped = true;
    }
    LOG("enterTest: colors ot=%p tt=%p", (void*)ot, (void*)tt);
    setLastSibling(rt(L.labelGo));  // keep the text above the highlight
    LOG("enterTest: lastSibling ok");
    L.testOn = true;
    g_style = splashStyleGet();
    if (cardForStyle(g_style) < 0) g_style = kStylePref[0];  // nothing valid stored: show 2.0
    g_pageWait = 20;  // let the tab slide finish, then show the 开屏样式 picker
    LOG("enterTest: wait set style=%d", g_style);
    LOG("settings tab: enter test (其他 %.2f, 测试 %.2f)", lum(L.testUnselColor), lum(L.otherSelColor));
}

static void leaveTest() {
    if (!L.built) return;
    g_pageWait = -1;
    if (g_pageOpen) closeTestPage(true);
    if (alive(L.markerGo)) destroy(L.markerGo);  // drop our highlight copy
    L.markerGo = nullptr;
    L.marker.clear();
    if (alive(L.gameSlider)) setActive(L.gameSlider, true);  // the game's own highlight comes back
    if (alive(L.otherLabelText)) setColor(L.otherLabelText, L.otherSelColor);  // 其他 is the current tab again
    if (alive(L.labelText)) setColor(L.labelText, L.testUnselColor);           // 测试 looks unselected
    L.colorsSwapped = false;
    L.testOn = false;
}

static void onTestTab(void*) {
    if (!L.built || L.testOn) return;
    if (!alive(L.labelGo) || !alive(L.setting)) return;
    LOG("settings tab: 测试 tapped, switching");
    L.entering = true;
    if (H.origChangeTab) H.origChangeTab(L.setting, 2, H.changeTab);  // show the 其他 page
    LOG("settings tab: 测试 changeTab done");
    L.entering = false;
    enterTest();
    LOG("settings tab: 测试 selected");
}

static void hk_ChangeTab(Obj* self, int index, const MethodInfo* m) {
    if (L.built && L.testOn && !L.entering) leaveTest();  // another tab picked
    if (H.origChangeTab) H.origChangeTab(self, index, m);
}

static bool build() {
    Obj* setting = L.setting;
    if (!alive(setting) || H.fSliderController < 0) return false;
    Obj* sliderCtrl = fld<Obj*>(setting, H.fSliderController);
    if (!alive(sliderCtrl)) return false;
    Obj* srt = H.fSliderRT >= 0 ? fld<Obj*>(sliderCtrl, H.fSliderRT) : nullptr;
    if (!alive(srt)) return false;
    Obj* sgo = gameObject(srt);
    if (!alive(sgo)) return false;

    Obj* ctrl = H.tabCtrl ? findObjectOfType(H.tabCtrl) : nullptr;
    char t2[96] = "";
    if (alive(ctrl)) titleAt(ctrl, 2, t2, sizeof t2);
    Obj* canvasT = canvasTransform(srt);
    Obj* canvasGo = alive(canvasT) ? gameObject(canvasT) : (alive(ctrl) ? gameObject(ctrl) : parentOf(srt));
    if (!alive(canvasGo)) { LOG("settings tab: no canvas"); return false; }

    Obj *labelOther = nullptr, *labelOtherGo = nullptr;
    if (t2[0]) labelOther = findTextByString(canvasGo, t2, &labelOtherGo);

    Obj *other = nullptr, *prev = nullptr;
    if (alive(labelOtherGo)) other = buttonForLabel(canvasGo, labelOtherGo);
    if (!alive(other)) pickRow(canvasGo, srt, &other, &prev);  // localized label not found
    if (!other) { LOG("settings tab: tab buttons not found"); return false; }
    if (!prev) prev = other;

    if (!alive(labelOtherGo)) labelOther = nearestLabelToButton(canvasGo, other, &labelOtherGo);
    if (!alive(labelOtherGo) || !alive(labelOther)) {        char names[160] = "";
        Il2CppArray* ts = componentsInChildren(canvasGo, textClass());
        int n = ts ? (int)ts->max_length : 0;
        LOG("settings tab: no label found (%d Text under canvas)", n);
        for (uintptr_t i = 0; ts && i < ts->max_length && i < 8; i++) {
            Obj* t = (Obj*)arrayData(ts)[i];
            char b[64] = "";
            if (alive(t) && textOf(t, b, sizeof b)) {
                if (names[0]) strncat(names, " | ", sizeof names - strlen(names) - 1);
                strncat(names, b, sizeof names - strlen(names) - 1);
            }
        }
        LOG("settings tab: texts: %s", names);
        return false;
    }

    // The 测试 copy is cloned from the 其他 label, which is the *selected* tab when the bar opens (dark text on the
    // white highlight). Recolouring it to the unselected tabs' colour is what makes it visible and tappable; the
    // selected/unselected colours are read from the two labels (the brighter one is the unselected colour).
    Obj *labelPrev = nullptr, *labelPrevGo = nullptr;
    if (alive(prev)) labelPrev = nearestLabelToButton(canvasGo, prev, &labelPrevGo);
    Color cO = getColor(labelOther);
    Color cP = alive(labelPrev) ? getColor(labelPrev) : cO;
    bool oLight = lum(cO) >= lum(cP);
    Color unselCol = oLight ? cO : cP;
    Color selCol = oLight ? cP : cO;
    if (lum(unselCol) < 0.45f) unselCol = Color{1.f, 1.f, 1.f, 1.f};  // unselected is the light one (dark UI)
    if (lum(selCol) > lum(unselCol) - 0.06f) selCol = Color{0.12f, 0.12f, 0.12f, 1.f};  // selected is the dark one

    // Clone into the label's own parent: same canvas, sorting layer and scale. Cloning under the canvas root instead
    // (as before) changed the effective scale/layer, so the copy was drawn somewhere else and never got the tap.
    Obj* parent = parentOf(rt(labelOtherGo));
    if (!alive(parent)) parent = canvasT;
    if (!alive(parent)) { LOG("settings tab: no parent"); return false; }

    // We reuse the game's own highlight (moved under 测试 while it is selected) instead of a clone: it already
    // renders in the right order (below the tab labels), so the 测试 text shows on top of the white parallelogram.

    Obj* labClone = instantiate(labelOtherGo, parent);
    if (!alive(labClone)) { LOG("settings tab: label Instantiate failed"); return false; }
    ignoreLayout(labClone);  // survive a tab-bar layout group
    Obj* labText = labelOf(labClone);
    if (alive(labText)) {
        setText(labText, T("标题", "Title"));
        setRaycast(labText, true);
        setColor(labText, unselCol);  // unselected look: the copy starts as a visible tab
    }
    onClick(labClone, labText, onTestTab, nullptr);  // the label copy is its own button
    Obj* labBtn = getComponent(labClone, buttonClass());
    if (alive(labBtn) && H.setTransition) callm<void>(H.setTransition, labBtn, 0);  // Transition.None: keep the colour
    setActive(labClone, true);
    setLastSibling(rt(labClone));

    L.label.set(labClone);
    L.labelGo = labClone;
    L.labelText = labText;
    L.labelBase = labelOtherGo;
    L.otherLabelText = labelOther;
    L.otherSelColor = selCol;      // the colour of the selected tab's label (dark)
    L.testUnselColor = unselCol;   // the colour of an unselected tab's label (light)
    L.gameSlider = sgo;
    L.sliderCtrl = sliderCtrl;
    L.otherGo = other;
    L.prevGo = prev;
    L.built = true;
    placeLabel();

    char ob[96] = "";
    if (alive(labelOther)) textOf(labelOther, ob, sizeof ob);
    char pn[64] = "", on[64] = "", par[64] = "";
    objName(other, on, sizeof on);
    if (alive(prev)) objName(prev, pn, sizeof pn);
    if (alive(parent)) objName(parent, par, sizeof par);
    float tx0, tx1, ty0, ty1, ox0, ox1, oy0, oy1;
    bool tb = screenBounds(rt(labClone), &tx0, &tx1, &ty0, &ty1);
    bool ob2 = screenBounds(rt(labelOtherGo), &ox0, &ox1, &oy0, &oy1);
    LOG("settings tab: 测试 after '%s' (button '%s', prev '%s', titles %d, parent '%s')", ob, on, pn,
        t2[0] ? 1 : 0, par);
    if (tb) LOG("settings tab: 测试 box %.0f,%.0f..%.0f,%.0f", tx0, ty0, tx1, ty1);
    if (ob2) LOG("settings tab: 其他 box %.0f,%.0f..%.0f,%.0f", ox0, oy0, ox1, oy1);
    Obj* cvL = canvasTransform(rt(labClone));
    Obj* cvO = canvasTransform(rt(other));
    char cl[64] = "", co[64] = "";
    if (alive(cvL)) objName(cvL, cl, sizeof cl);
    if (alive(cvO)) objName(cvO, co, sizeof co);
    LOG("settings tab: clone active=%d btn=%d canvas '%s' vs other '%s' same=%d", activeInHierarchy(labClone) ? 1 : 0,
        alive(getComponent(labClone, buttonClass())) ? 1 : 0, cl, co, cvL == cvO);
    LOG("settings tab: colours sel %.2f,%.2f,%.2f unsel %.2f,%.2f,%.2f (其他 %.2f prev %.2f)", selCol.r, selCol.g,
        selCol.b, unselCol.r, unselCol.g, unselCol.b, lum(cO), lum(cP));
    return true;
}

static void resetLive() {
    if (g_pageOpen) closeTestPage(false);  // the scene rebuilt its tabs: drop our overlay too
    if (alive(L.markerGo)) destroy(L.markerGo);  // and our highlight
    L.label.clear();
    L.marker.clear();
    L = Live{};
    g_setting.clear();
}

}  // namespace

bool settingsTabInstall() {
    if (H.installed) return true;
    H.setting = findClass("", "Setting");
    H.slider = findClass("", "SettingTabSliderController");
    H.tabCtrl = findClass("", "SettingTabController");
    H.mlts = findClass("Phigros2.Utils.MultiLanguageText", "MultiLanguageTextString");
    H.layoutGroup = findClass("UnityEngine.UI", "LayoutGroup");
    H.selectable = findClass("UnityEngine.UI", "Selectable");
    if (H.setting) {
        H.fSliderController = fieldOffset(H.setting, "sliderController");
        H.fTabScroll = fieldOffset(H.setting, "tabScrollContents");
        H.changeTab = findMethod(H.setting, "ChangeTab", 1);
    }
    if (H.slider) H.fSliderRT = fieldOffset(H.slider, "rectTransform");
    if (H.tabCtrl) H.fTabTitles = fieldOffset(H.tabCtrl, "tabTitles");
    if (H.mlts) H.localeText = findMethod(H.mlts, "get_LocaleText", 0);
    if (H.selectable) H.setTransition = findMethod(H.selectable, "set_transition", 1);
    if (H.changeTab) H.origChangeTab = (TabFn)hookMethod(H.changeTab, (void*)hk_ChangeTab);
    H.installed = H.changeTab && H.origChangeTab && H.fSliderController >= 0 && H.fSliderRT >= 0;
    LOG("settings tab: install %s (changeTab=%d slider=%d rt=%d titles=%d scroll=%d locale=%d)",
        H.installed ? "ok" : "failed", H.origChangeTab ? 1 : 0, H.fSliderController, H.fSliderRT, H.fTabTitles,
        H.fTabScroll, H.localeText ? 1 : 0);
    return H.installed;
}

void settingsTabStart(Obj* setting) {
    resetLive();
    L.setting = setting;
    g_setting.set(setting);
    onEveryFrame(pageTick);  // deduplicated by function pointer; safe to call every time
    L.pending = H.installed && alive(setting);
    L.wait = 120;  // a couple of seconds of frames, in case the tab bar is not ready yet
    if (!L.pending) LOG("settings tab: not installed, skipped");
}

void settingsTabTick(Obj* setting) {
    if (!alive(setting) || setting != L.setting) return;
    if (L.pending) {
        if (build()) {
            L.pending = false;
        } else if (--L.wait < 0) {
            L.pending = false;
            LOG("settings tab: could not build (no tab label)");
        }
        return;
    }
    if (!L.built) return;
    if (!alive(L.labelGo)) {  // the scene rebuilt its tabs / went away
        resetLive();
        return;
    }
    if (g_wantTest) {  // the raw-touch tap was seen in willRenderCanvases; switch tabs from Update (safe context)
        g_wantTest = false;
        onTestTab(nullptr);
        return;
    }
    if (g_readyBuild) {
        g_readyBuild = false;
        LOG("splash: build from tick");
        buildTestPage();
    }
    if (++L.assertIn >= 15) {  // keep "测试" if the game re-applies its own labels
        L.assertIn = 0;
        char b[96] = "";
        if (!alive(L.labelText) || !textOf(L.labelText, b, sizeof b) || strcmp(b, T("标题", "Title"))) {
            Obj* t = alive(L.labelText) ? L.labelText : labelOf(L.labelGo);
            if (alive(t)) {
                setText(t, T("标题", "Title"));
                L.labelText = t;
            }
        }
    }
    if (L.testOn) {
        // The game may re-apply the tab labels' own colours (they snap back to the "selected" look), so the swap is
        // re-asserted every frame here and again in willRenderCanvases (pageTick), after any animation.
        if (alive(L.otherLabelText)) setColor(L.otherLabelText, L.testUnselColor);
        if (alive(L.labelText)) setColor(L.labelText, L.otherSelColor);
                // Slide our own highlight from the 其他 slot to 测试 on the app's STANDARD curve.
                if (alive(L.markerGo) && alive(L.labelGo)) {
                    float tx0, tx1, ty0, ty1;
                    if (worldBounds(rt(L.labelGo), &tx0, &tx1, &ty0, &ty1)) {
                        const float kDur = 0.22f;  // seconds, matching the game's tab slide
                        uint64_t now = perfNow();
                        float t = 1.f;
                        if (now && L.hiT0 && now > L.hiT0) t = (float)((double)(now - L.hiT0) / 1e9) / kDur;
                        if (t > 1.f) t = 1.f;
                        float e = philot_motion::springSoft(t);  // lands with a small bounce, like the panel
                float toX = (tx0 + tx1) * 0.5f, toY = (ty0 + ty1) * 0.5f;
                Obj* mrt = rt(L.markerGo);
                Vec3 wp = worldPos(mrt);
                wp.x = L.hiFrom.x + (toX - L.hiFrom.x) * e;
                wp.y = L.hiFrom.y + (toY - L.hiFrom.y) * e;
                setWorldPos(mrt, wp);
            }
        }
    }
    if (++L.placeIn >= 10) {  // survive a layout refresh
        L.placeIn = 0;
        placeLabel();
    }
}
