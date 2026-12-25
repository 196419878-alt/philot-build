// The mod's own settings panel: a left sidebar and four pages (辅助 / 杂项 / 皮肤 / 关于). The design
// follows the Philot app mock: dark by default, a light theme, blue-grey accents, mint values and
// quiet hairline rows. Tapping outside the card saves and closes.
#include "mod.h"
#include "motion.h"
#include <string.h>

#if defined(__ANDROID__)
#include "jni_lite.h"
#endif

using namespace il2cpp;
using namespace unity;

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_Setting_Start, orig_Setting_Update;

// the game's settings list entry
static struct {
    int settingItemsManager;
    Il2CppClass *MLTS, *UnityAction;
    const MethodInfo *addButton, *refreshItems, *mltsCtor, *mltsSet;
    bool listenersIsArray;
} P;

// palette, picked by g_cfg.panelLight when the panel opens (rgb() uses these at build time)
static int C_ACCENT, C_CARD, C_LINE, C_TEXT, C_MUTED, C_BODY, C_ON_ACCENT, C_TRACK_OFF, C_SEG_BG, C_SIDE, C_NAV,
    C_NAV_BG, C_NAV_LINE, C_NAV_FG, C_HILITE, C_WARN;

static void setPalette() {
    if (g_cfg.panelLight) {
        C_ACCENT = 0x6C7CC4;
        C_CARD = 0xF7F8FB;
        C_LINE = 0xDDE0E8;
        C_TEXT = 0x33363F;
        C_MUTED = 0x7A7D86;
        C_BODY = 0x4A4D57;
        C_ON_ACCENT = 0xFFFFFF;
        C_TRACK_OFF = 0xCCCED6;
        C_SEG_BG = 0xE6E8EF;
        C_SIDE = 0xEDEFF4;
        C_NAV = 0x9CA8D6;
        C_NAV_BG = 0xE3E7F4;
        C_NAV_LINE = 0xA6B1DA;
        C_NAV_FG = 0x33363F;
        C_HILITE = 0x2BA56B;
        C_WARN = 0xD99A1A;
    } else {
        C_ACCENT = 0x9CA8D6;
        C_CARD = 0x1E2026;
        C_LINE = 0x2E3038;
        C_TEXT = 0xE0E0E0;
        C_MUTED = 0x888888;
        C_BODY = 0xB8BAC2;
        C_ON_ACCENT = 0x15161A;
        C_TRACK_OFF = 0x3A3B42;
        C_SEG_BG = 0x15171C;
        C_SIDE = 0x181A20;
        C_NAV = 0x5D6A8A;
        C_NAV_BG = 0x2D3241;
        C_NAV_LINE = 0x4C5670;
        C_NAV_FG = 0xFFFFFF;
        C_HILITE = 0x8BEBB8;
        C_WARN = 0xF0C060;
    }
    int ac = themeAccent(g_cfg.panelLight);
    if (ac) {  // the colour extracted from the app's background image
        C_ACCENT = ac;
        if (g_cfg.panelLight) {
            C_NAV = themeMix(ac, 0xFFFFFF, 0.35f);
            C_NAV_BG = themeMix(0xE3E7F4, ac, 0.18f);
            C_NAV_LINE = themeMix(0xA6B1DA, ac, 0.45f);
        } else {
            C_NAV = themeMix(ac, C_SIDE, 0.45f);
            C_NAV_BG = themeMix(C_SIDE, ac, 0.22f);
            C_NAV_LINE = themeMix(C_NAV, ac, 0.35f);
        }
    }
}

// the same palette for the mod's other screens (practice editor, hide-bar preview); reads accent.txt once per call
UiColors philotUiColors() {
    setPalette();
    UiColors c;
    c.accent = C_ACCENT;
    c.card = C_CARD;
    c.line = C_LINE;
    c.text = C_TEXT;
    c.muted = C_MUTED;
    c.body = C_BODY;
    c.onAccent = C_ON_ACCENT;
    c.trackOff = C_TRACK_OFF;
    c.segBg = C_SEG_BG;
    c.side = C_SIDE;
    return c;
}

// layout (canvas units, 1080 tall on tablets)
static const float kCardW = 910, kPad = 44;
static const float kRowW = kCardW - 2 * kPad;      // the rows' width
static const float kFrameW = kRowW + 32;           // the page's rounded frame (16 in from the rows)
static const float kRowStep = 86, kSegStep = 70, kStepStep = 64;
static const float kPhoneCardH = 732, kTabletCardH = 900;
static bool g_phone = false;
struct Flow {
    Obj* page;
    float y;  // the top edge of what comes next (coordinates go down)
};
static float g_sideW = 150;  // the fixed sidebar is the card's full height
static float g_cardW = g_sideW + kCardW, g_cardH = kTabletCardH, g_top = kTabletCardH / 2;

struct ToggleRow {
    bool* value;
    Handle track, knob;
    float knobX;
    float knobFrom = 0;  // spring start (the app springs the thumb with a slight overshoot)
    float knobT = 1;     // 0..1 spring progress, 1 = settled
    float knobTo = 0;    // the target the current spring is heading to
};
struct SliderRow {
    int* value;
    int minV, maxV, step;
    Handle hit, track, fill, knob, text;
    float w;
    int color;
};
static const int kMaxRows = 32;
static ToggleRow g_rows[kMaxRows];
static const int kMaxSliders = 4;
static SliderRow g_sliders[kMaxSliders];
static int g_sliderN = 0;
static int g_sliderDrag = -1, g_sliderTouch = -1;
static bool g_inputBlocked = false;  // a dialog owns the finger: the panel must not react
static int g_rowCount = 0;
static int g_accSizeChoice = 0;
static Handle g_root, g_card, g_dim, g_page;
static Handle g_cardGroup;  // fades the whole card in on open (like the app's ModalLayer)
static float g_openT = -1;  // opening animation progress, -1 = idle
static float g_openElapsed = 0;  // seconds since the open began (scale and scrim run on their own curves)
static bool g_themeSwap = false;  // next open is a theme swap: the old panel is kept on top while it fades out
static bool g_openZoom = true;    // whether the current opening drives the scale
static ThemeIcon g_themeIcon;     // the animated sun / moon in the sidebar
static struct {
    bool pending = false;
    bool oldLight = false;
    int oldText = 0, oldCut = 0;
} g_themeNext;
static Handle g_swapRoot;         // old panel canvas kept for one frame to sample its colours for the in-place morph
static const float kSwapDur = 0.8f;  // theme palette morph duration
static Handle g_pageGroup;  // the page's fade-in after a tab change
static float g_pageT = -1;
static int g_pageStartFrame = -1;  // frame the page was built on: the slide starts on the next frame, not with the build spike
static Handle g_oldPage, g_oldGroup;  // the page being replaced: it stays opaque behind the new one
static float g_oldT = -1;  // seconds left to keep the replaced page before destroying it
static float g_pageAlpha = 1;  // the current page's alpha, so a replaced page fades from where it was
static Handle g_pageRT;  // the page rect: it slides down a little as it fades in
static float g_pageSlide = 0;  // how far above its place the new page starts
static float g_pageBaseY = 0;  // the page's anchored y once it has settled
static Handle g_scrollComp;  // the page viewport's ScrollRect, disabled while a slider is dragged
static Handle g_comboPreviewWord;

// ---- staggered wave reveal: a tab's blocks fade and rise into place top-to-bottom ----
struct WaveBlock {
    Handle rt;  // the block's rect transform
    Handle cg;  // its canvas group (drives the fade)
    float baseX, baseY;  // its settled anchored position
    float delay;         // when this block starts (seconds)
};
static WaveBlock g_wave[64];
static int g_waveN = 0;
static float g_waveT = -1;  // elapsed seconds; -1 = idle
static int g_waveFrame = -1;  // the build frame: skip it, its dt is the long build spike
static float g_waveMax = 0;  // the last block's end time, so we know when the wave is done
static const float kWaveLead = 0.03f;   // delay before the first block
static const float kWaveStep = 0.03f;   // gap between consecutive blocks (the wave's spacing)
static const float kWaveDur = 0.32f;    // each block's own fade/slide
static const float kWaveShift = 18.f;   // how far below its place a block starts (rises up into it)
static const int kWaveSlots = 11;       // cap the cascade so a long page never crawls

// multi-select page scopes under "完整显示" rows: the row's right-hand trigger opens a floating frosted-glass
// popover listing the pages, each with its own little switch
struct ScopeRow {
    bool* values[4];
    const char* keys[4];
    const char* labels[4];
    int n;
    const char* title;
    Handle hit, count, chevL, chevR;
};
static ScopeRow g_scopeRows[4];
static int g_scopeRowN = 0;
static void clearScopeRows();
static void popClose();
static bool popIsOpen();
static int g_tab = 0;  // 0 辅助, 1 杂项, 2 皮肤, 3 关于 (kept while the game runs)
static Handle g_timeText, g_batText, g_batFill;  // header status bar
static long g_clockAt = -1;
static long g_statusAt = -1;
static int g_batPct = -2;
static long g_batAt = -1;  // last battery read (seconds); reset on rebuild so the value shows at once
static bool g_batLooked = false;
static const MethodInfo* g_batLevelMethod;
static void buildPage(bool animate = true, bool preserveScroll = false);
static void comboCfgOpen();
static void comboKbTick();
static void pageBody(Flow& f);
static void openPanel(void*);
static void finishOpenInstant();
static void paintNav();
static void onNav(void*);
static void clearWave();
static void startWave(Obj* page);
static void waveTick(float dt);

static float target(const ToggleRow& r) { return *r.value ? 19.f : -19.f; }

static void paintRow(ToggleRow& r, bool snap) {
    Obj* track = (Obj*)r.track.get();
    Obj* knob = (Obj*)r.knob.get();
    if (!alive(track) || !alive(knob)) return;
    setColor(track, rgb(*r.value ? C_ACCENT : C_TRACK_OFF));
    if (snap) {
        r.knobX = target(r);
        r.knobFrom = r.knobX;
        r.knobTo = r.knobX;
        r.knobT = 1;
    }
    setPos(rt(knob), Vec2{r.knobX, 0});
}

static void applyNoBgSong() {
    g_cfg.noBgSong = true;
    configSave();
    bgFxApply();
    for (int i = 0; i < g_rowCount; i++)
        if (g_rows[i].value == &g_cfg.noBgSong) paintRow(g_rows[i], false);
}

static void askNoBgSong() {
    SaveDialog d = {};
    d.title = T("确认开启", "Confirm");
    d.body = T("此功能会导致“重演”失效，你确定要开启此功能吗？",
               "This setting will break Replay. Enable it anyway?");
    d.cancel = T("取消", "Cancel");
    d.ok = T("确认", "Confirm");
    d.onOk = applyNoBgSong;
    d.compact = true;
    d.modal = true;
    d.width = 660;
    d.height = 260;
    saveDialog(d);
}

static void onRowClick(void* user) {
    ToggleRow* r = (ToggleRow*)user;
    if (r->value == &g_cfg.noBgSong && !g_cfg.noBgSong) {
        askNoBgSong();  // the game's Replay needs the grid: ask before turning the glow off
        return;
    }
    *r->value = !*r->value;
    if (r->value == &g_cfg.showPractice && !g_cfg.showPractice) g_cfg.practice = false;
    configSave();
    if (r->value == &g_cfg.noBgSong || r->value == &g_cfg.noBgChapter || r->value == &g_cfg.noBgTitle)
        bgFxApply();  // the menu grids hide / come back at once
    if (r->value == &g_cfg.songTopAcc && !g_cfg.songTopAcc)
        saveMessage(T("提示", "Notice"),
                    T("已取消置顶显示，原版百分比保持在原本位置。点击分数也可以查看成绩详细信息。",
                      "Unpinned; the original percentage stays in place. You can also tap the score to see the details."));
    LOG("config: practice=%d resumePreview=%d acc=%d/%d swap=%d judge=%d critical=%d fastLoad=%d "
        "rksFull=%d bgSong=%d bgChapter=%d bgTitle=%d",
        g_cfg.practice, g_cfg.resumePreview, g_cfg.accShow, g_cfg.accMode,
        g_cfg.accSwap, g_cfg.judgeShow, g_cfg.critical, g_cfg.fastLoad, g_cfg.rksFull, g_cfg.noBgSong,
        g_cfg.noBgChapter, g_cfg.noBgTitle);
    if (r->value == &g_cfg.accShow) {
        buildPage(false);  // the sub-options under these switches only show while they are on
        return;
    }
    if (r->value == &g_cfg.showCourse || r->value == &g_cfg.showPractice || r->value == &g_cfg.showOnline)
        songButtonsRepaint();  // apply the new dock layout under the panel at once
    paintRow(*r, false);
}

// ---- segmented control (sidebar tabs, accuracy mode, language) ----
struct Seg {
    int* value;
    int n;
    void (*changed)();
    bool nav;  // sidebar tabs: no track, the chosen item gets a solid nav pill
    Handle pill[6], label[6];
    Handle thumb;  // the capsule under the chosen option: it glides to a new choice
    Vec2 at[6];
};
struct SegOpt {
    Seg* seg;
    int i;
};
static Seg g_segs[10];  // 0 = nav, 1 = accuracy method, 2 = full % song, 3 = language, 4 = accuracy size, 5 = full % result, 6 = full level song, 7 = full level chart, 8 = HUD position, 9 = frame limit
  static SegOpt g_segOpts[10][6];

static void paintSeg(Seg& s) {
    for (int i = 0; i < s.n; i++) {
        Obj* l = (Obj*)s.label[i].get();
        bool on = *s.value == i;
        if (alive(l)) setColor(l, rgb(on ? 0xFFFFFF : C_MUTED));
    }
    Obj* th = (Obj*)s.thumb.get();
    int v = *s.value;
    if (alive(th) && v >= 0 && v < s.n) uiGlide(rt(th), s.at[v]);
}

static void onSeg(void* user) {
    SegOpt* o = (SegOpt*)user;
    if (*o->seg->value == o->i) return;
    *o->seg->value = o->i;
    paintSeg(*o->seg);
    if (o->seg->changed) o->seg->changed();
}

// ---- sidebar navigation: icon over a label, the current page on a filled, outlined pill ----
struct NavItem {
    Handle outer, inner, label;
    Handle icon[12];
    int iconN = 0;
    Handle cut[8];  // shapes painted in the sidebar colour (ring holes, palette thumb cut-out)
    int cutN = 0;
    float act = -1;                              // highlight 0..1, eased; -1 until first paint
    float actFrom = 0, actTo = 0, actT = 1;      // eased colour fade (the app blends, never cuts)
    float actDur = 0.28f;
};
static NavItem g_nav[4];

static void onNav(void* user) {
    int idx = (int)(intptr_t)user;
    if (idx < 0 || idx > 3 || idx == g_tab) return;
    g_tab = idx;
    buildPage();  // the highlight fades over on the next frames (navTick), never a hard colour cut
}

// the sidebar item at highlight p (0 idle .. 1 active): colours blend, the pill fades in
static void navApply(int i, float p) {
    NavItem& n = g_nav[i];
    if (p < 0) p = 0; else if (p > 1) p = 1;
    Obj* outer = (Obj*)n.outer.get();
    Obj* inner = (Obj*)n.inner.get();
    if (alive(outer)) setColor(outer, rgb(C_NAV_LINE, p));
    if (alive(inner)) setColor(inner, rgb(C_NAV_BG, p));
    Obj* l = (Obj*)n.label.get();
    if (alive(l)) setColor(l, rgb(themeMix(C_MUTED, C_NAV_FG, p)));
    for (int k = 0; k < n.iconN; k++) {
        Obj* ic = (Obj*)n.icon[k].get();
        if (alive(ic)) setColor(ic, rgb(themeMix(C_MUTED, C_NAV_FG, p)));
    }
    for (int k = 0; k < n.cutN; k++) {
        Obj* c = (Obj*)n.cut[k].get();
        if (alive(c)) setColor(c, rgb(themeMix(C_SIDE, C_NAV_BG, p)));
    }
}

static void paintNav() {  // place the highlight at once (panel build / theme swap)
    for (int i = 0; i < 4; i++) {
        NavItem& n = g_nav[i];
        float want = g_tab == i ? 1.f : 0.f;
        n.act = n.actFrom = n.actTo = want;
        n.actT = 1;
        navApply(i, want);
    }
}

static void navTick(float dt) {
    for (int i = 0; i < 4; i++) {
        NavItem& n = g_nav[i];
        if (!n.outer.h || !alive((Obj*)n.outer.get())) continue;
        float want = g_tab == i ? 1.f : 0.f;
        if (n.act < 0) {  // first time seen: snap
            n.act = n.actFrom = n.actTo = want;
            n.actT = 1;
            navApply(i, want);
            continue;
        }
        if (want != n.actTo) {  // a tab changed: start a fresh ease from where the colour is
            n.actFrom = n.act;
            n.actTo = want;
            n.actT = 0;
            n.actDur = want > 0.5f ? 0.28f : 0.22f;  // in on LONG, out on MEDIUM (like the app)
        }
        if (n.actT < 1) {
            n.actT += dt / n.actDur;
            if (n.actT > 1) n.actT = 1;
            n.act = n.actFrom + (n.actTo - n.actFrom) * philot_motion::standard(n.actT);
            navApply(i, n.act);
        }
    }
}

static void iconPart(NavItem& n, Obj* parent, Vec2 pos, Vec2 size, float radius = 0) {
    if (n.iconN >= 12) return;
    Obj* o = image(parent, "navIcon", radius > 0 ? SPR_ROUND : SPR_SOLID, rgb(C_MUTED), Vec2{0.5f, 0.5f}, pos,
                   size, radius);
    n.icon[n.iconN++].set(o);
}

static void iconDot(NavItem& n, Obj* parent, Vec2 pos, float d) {
    if (n.iconN >= 12) return;
    Obj* o = image(parent, "navIcon", SPR_CIRCLE, rgb(C_MUTED), Vec2{0.5f, 0.5f}, pos, Vec2{d, d});
    n.icon[n.iconN++].set(o);
}

static void iconCut(NavItem& n, Obj* parent, Vec2 pos, float d) {
    if (n.cutN >= 8) return;
    Obj* o = image(parent, "navCut", SPR_CIRCLE, rgb(C_SIDE), Vec2{0.5f, 0.5f}, pos, Vec2{d, d});
    n.cut[n.cutN++].set(o);
}

static void navItem(Obj* card, int idx, float x, float y, float w, float h, const char* label) {
    NavItem& n = g_nav[idx];
    n.iconN = 0;
    n.cutN = 0;
    Obj* outer = image(card, "nav", SPR_ROUND, Color{1, 1, 1, 0}, Vec2{0, 0.5f}, Vec2{x, y}, Vec2{w, h}, 16, true);
    n.outer.set(outer);
    Obj* parent = rt(outer);
    n.inner.set(image(parent, "navBg", SPR_ROUND, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f}, Vec2{0, 0},
                     Vec2{w - 2, h - 2}, 15));
    float iy = h * 0.20f;
    if (idx == 0) {  // a big sparkle with two small ones
        iconPart(n, parent, Vec2{-4, iy}, Vec2{4, 22}, 2);
        iconPart(n, parent, Vec2{-4, iy}, Vec2{22, 4}, 2);
        iconPart(n, parent, Vec2{-4, iy}, Vec2{10, 10}, 5);
        iconPart(n, parent, Vec2{6, iy + 9}, Vec2{2, 8}, 1);
        iconPart(n, parent, Vec2{6, iy + 9}, Vec2{8, 2}, 1);
        iconPart(n, parent, Vec2{6, iy + 9}, Vec2{4, 4}, 2);
        iconPart(n, parent, Vec2{5, iy - 9}, Vec2{2, 7}, 1);
        iconPart(n, parent, Vec2{5, iy - 9}, Vec2{7, 2}, 1);
        iconPart(n, parent, Vec2{5, iy - 9}, Vec2{3.5f, 3.5f}, 1.75f);
    } else if (idx == 1) {  // three horizontal sliders with their thumbs
        iconPart(n, parent, Vec2{0, iy + 8}, Vec2{22, 3}, 1.5f);
        iconPart(n, parent, Vec2{0, iy}, Vec2{22, 3}, 1.5f);
        iconPart(n, parent, Vec2{0, iy - 8}, Vec2{22, 3}, 1.5f);
        iconPart(n, parent, Vec2{7, iy + 8}, Vec2{4, 11}, 2);
        iconPart(n, parent, Vec2{-7, iy}, Vec2{4, 11}, 2);
        iconPart(n, parent, Vec2{3, iy - 8}, Vec2{4, 11}, 2);
    } else if (idx == 2) {  // palette: an outline ring, a thumb cut-out and three paint dots
        iconDot(n, parent, Vec2{0, iy}, 26);
        iconCut(n, parent, Vec2{0, iy}, 20);
        iconCut(n, parent, Vec2{9, iy - 7}, 15);
        iconDot(n, parent, Vec2{-5, iy + 4}, 5);
        iconDot(n, parent, Vec2{1, iy + 5}, 5);
        iconDot(n, parent, Vec2{-7, iy - 3}, 5);
    } else {  // an info ring
        iconDot(n, parent, Vec2{0, iy}, 26);
        iconCut(n, parent, Vec2{0, iy}, 20);
        iconDot(n, parent, Vec2{0, iy + 6}, 3.5f);
        iconPart(n, parent, Vec2{0, iy - 1}, Vec2{3.5f, 9}, 1.75f);
    }
    Obj* l = text(parent, label, 17, rgb(C_MUTED), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
                  Vec2{0, -h * 0.21f}, Vec2{w, 22});
    n.label.set(l);
    onClick(gameObject(outer), outer, onNav, (void*)(intptr_t)idx);
}

static void clearSeg(Seg& s) {
    for (int i = 0; i < 6; i++) {
        s.pill[i].clear();
        s.label[i].clear();
    }
    s.thumb.clear();
}

// n options of w x h, the control centred at pos (relative to anchor on the parent); vertical = stacked top to bottom
static void segmented(int slot, Obj* parent, Vec2 anchor, Vec2 pos, float w, float h, const char* const* labels, int n,
                      int* value, void (*changed)(), bool vertical = false) {
    Seg& s = g_segs[slot];
    clearSeg(s);
    s.value = value;
    s.n = n;
    s.changed = changed;
    s.nav = slot == 0;
    float total = n * (vertical ? h : w) + 8;
    Color bgc = s.nav ? Color{1, 1, 1, 0} : rgb(C_SEG_BG);
    Obj* bg = image(parent, "seg", SPR_ROUND, bgc, anchor, pos,
                    vertical ? Vec2{w + 8, total} : Vec2{total, h + 8}, 16);
    for (int i = 0; i < n; i++)
        s.at[i] = vertical ? Vec2{0, total / 2 - 4 - h * (i + 0.5f)} : Vec2{-total / 2 + 4 + w * (i + 0.5f), 0};
    // the capsule first: under every option's label
    int v0 = *value >= 0 && *value < n ? *value : 0;
    s.thumb.set(image(rt(bg), "thumb", SPR_ROUND, rgb(C_NAV), Vec2{0.5f, 0.5f},
                      s.at[v0], Vec2{w, h}, 12));
    for (int i = 0; i < n; i++) {
        Vec2 p = s.at[i];
        Obj* pill = image(rt(bg), "opt", SPR_ROUND, rgb(0xFFFFFF, 0), Vec2{0.5f, 0.5f}, p, Vec2{w, h}, 12, true);
        Obj* l = text(rt(pill), labels[i], 22, rgb(C_MUTED), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
                      Vec2{0, 1}, Vec2{w, h});
        s.pill[i].set(pill);
        s.label[i].set(l);
        g_segOpts[slot][i] = SegOpt{&s, i};
        onClick(gameObject(pill), pill, onSeg, &g_segOpts[slot][i]);
    }
    paintSeg(s);
}

static void onLang() {
    configSave();  // also switches the font (English: serif)
    LOG("config: language %s", g_cfg.lang ? "English" : "中文");
    songButtonsRelabel();  // song select underneath, if it is up
    detailsRelabel();
    openPanel(nullptr);  // rebuilt in the new language, same tab
    finishOpenInstant();
}
static void onAccMode() {
    configSave();
    LOG("config: accuracy mode %d", g_cfg.accMode);
}
static void onAccSize() {
    g_cfg.accSwap = g_accSizeChoice == 1;
    configSave();
    LOG("config: accuracy %s", g_cfg.accSwap ? "large" : "small");
}
// ---- values / steppers ----
static Handle g_durText;
static Handle g_volText[3];  // the hit sound volume values (skin page)
static Handle g_maskText;     // the hide bar height value
static Handle g_offSizeText;  // the timing bar size value

static void paintDuration() {
    Obj* t = (Obj*)g_durText.get();
    if (!alive(t)) return;
    char b[32];
    int v = g_cfg.resumePreviewTenths;
    snprintf(b, sizeof(b), T("%d.%d 秒", "%d.%d s"), v / 10, v % 10);
    setText(t, b);
}

static void onDuration(void* user) {
    int v = g_cfg.resumePreviewTenths + (int)(intptr_t)user;
    if (v < 0) v = 0;
    if (v > 30) v = 30;
    g_cfg.resumePreviewTenths = v;
    configSave();
    paintDuration();
    LOG("config: resumePreview %.1fs", v / 10.f);
}

static void stepButton(Obj* card, float x, float y, const char* glyph, int delta) {
    Obj* b = image(card, "step", SPR_ROUND, rgb(C_LINE), Vec2{1, 0.5f}, Vec2{x, y}, Vec2{60, 46}, 14, true);
    Obj* f = image(rt(b), "fill", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{56, 42}, 12);
    text(rt(f), glyph, 28, rgb(C_TEXT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 1},
         Vec2{56, 42});
    onClick(gameObject(b), b, onDuration, (void*)(intptr_t)delta);
}

static void durationRow(Obj* card, float y) {
    text(card, T("准备时间", "Lead-in"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{300, 36});
    text(card, T("0 秒 = 立即开始", "0 s = start at once"), 17, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f},
         Vec2{kPad + 100, y - 1}, Vec2{200, 30});
    float plusX = -kPad - 30, valueX = plusX - 30 - 62, minusX = valueX - 62 - 30;
    stepButton(card, plusX, y, "+", 1);
    Obj* v = text(card, "", 23, rgb(C_HILITE), MiddleCenter, true, Vec2{1, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{valueX, y},
                  Vec2{120, 40});
    g_durText.set(v);
    paintDuration();
    stepButton(card, minusX, y, "−", -1);
}

static void clearPage() {
    popClose();
    g_durText.clear();
    for (Handle& h : g_volText) h.clear();
    g_maskText.clear();
    g_offSizeText.clear();
    clearScopeRows();
    clearSeg(g_segs[1]);
    clearSeg(g_segs[2]);
    clearSeg(g_segs[3]);
    clearSeg(g_segs[4]);
    clearSeg(g_segs[5]);
    clearSeg(g_segs[6]);
    clearSeg(g_segs[7]);
    clearSeg(g_segs[8]);
    clearSeg(g_segs[9]);
    for (int i = 0; i < g_rowCount; i++) {
        g_rows[i].track.clear();
        g_rows[i].knob.clear();
    }
    g_rowCount = 0;
    for (int i = 0; i < g_sliderN; i++) {
        g_sliders[i].hit.clear();
        g_sliders[i].track.clear();
        g_sliders[i].fill.clear();
        g_sliders[i].knob.clear();
        g_sliders[i].text.clear();
    }
    g_sliderN = 0;
    g_sliderDrag = -1;
    g_sliderTouch = -1;
    g_scrollComp.clear();
    g_comboPreviewWord.clear();
}

// the CanvasGroup every overlay canvas root already carries (made by overlayCanvas); reuse it, never add a second
static Obj* rootGroup(Obj* rootRT) {
    if (!alive(rootRT)) return nullptr;
    Obj* go = gameObject(rootRT);
    Il2CppClass* CG = findClass("UnityEngine", "CanvasGroup");
    Obj* cg = CG ? getComponent(go, CG) : nullptr;
    if (!cg) cg = addCanvasGroup(go);
    return cg;
}

static void closePanel(void*) {
    configSave();  // tapping outside saves
    popClose();
    themeTweenClear();
    g_themeIcon.built = false;
    if (!g_themeSwap) g_themeNext.pending = false;
    Obj* prevRoot = (Obj*)g_swapRoot.get();
    if (alive(prevRoot)) destroy(gameObject(prevRoot));
    g_swapRoot.clear();
    Obj* root = (Obj*)g_root.get();
    if (alive(root)) {
        if (g_themeSwap) {
            // keep the old panel alive until openPanel has built the new one and sampled its colours
            g_swapRoot.set(root);
        } else {
            uiFadeAway(root, (Obj*)g_card.get());  // fades out (the card shrinking a little), then destroyed
        }
    }
    g_root.clear();
    g_card.clear();
    g_dim.clear();
    g_page.clear();
    g_cardGroup.clear();
    g_pageGroup.clear();
    g_pageRT.clear();
    Obj* op = (Obj*)g_oldPage.get();
    if (alive(op)) destroy(gameObject(op));
    g_oldPage.clear();
    g_oldGroup.clear();
    g_oldT = -1;
    g_pageT = -1;
    g_pageStartFrame = -1;
    g_pageSlide = 0;
    g_pageAlpha = 1;
    clearWave();
    clearSeg(g_segs[0]);
    for (NavItem& n : g_nav) {
        n.outer.clear();
        n.inner.clear();
        n.label.clear();
        for (Handle& h : n.icon) h.clear();
        for (Handle& h : n.cut) h.clear();
        n.iconN = 0;
        n.cutN = 0;
    }
    clearPage();
    g_openT = -1;
    g_themeIcon.built = false;
    themeIconClear(g_themeIcon);
    songButtonsRepaint();  // the panel can change 练习 while song select is underneath
}

bool panelIsOpen() { return g_root.h && alive((Obj*)g_root.get()); }
void panelCloseNow() {
    if (panelIsOpen()) closePanel(nullptr);
}
void panelRefresh() {
    if (panelIsOpen()) buildPage(false);
}

// ---- building blocks ----

// A page: one big title, then a rounded frame holding the groups of rows.
static void pageTitle(Flow& f, const char* s) {
    f.y -= 8;
    text(f.page, s, 40, rgb(C_TEXT), MiddleLeft, true, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, f.y - 30},
         Vec2{kRowW, 54});
    f.y -= 78;
}
static Obj* frameStart(Flow& f) {
    return image(f.page, "pageFrame", SPR_ROUND, rgb(C_SIDE), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{0, 0}, 24);
}
static void frameEnd(Flow& f, Obj* box, float top) {
    f.y -= 8;
    float h = top - f.y;
    if (h < 40) h = 40;
    setSize(rt(box), Vec2{kFrameW, h});
    setPos(rt(box), Vec2{0, (top + f.y) / 2});
}
static void groupHead(Flow& f, const char* s) {
    f.y -= 20;
    float cy = f.y - 13;
    image(f.page, "groupDot", SPR_ROUND, rgb(C_ACCENT), Vec2{0, 0.5f}, Vec2{kPad + 2, cy}, Vec2{5, 18}, 2.5f);
    text(f.page, s, 22, rgb(C_ACCENT), MiddleLeft, true, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad + 16, cy},
         Vec2{kRowW - 16, 30});
    f.y -= 36;
}

// One settings row: label + description on the left, switch on the right. The whole row is the button.
static void toggleRow(Obj* card, float y, const char* label, const char* desc, bool* value,
                      const char* badge = nullptr) {
    if (g_rowCount >= kMaxRows) return;
    ToggleRow& r = g_rows[g_rowCount++];
    r.value = value;
    Obj* hit = image(card, "row", SPR_SOLID, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f}, Vec2{0, y}, Vec2{kRowW, 78}, 0,
                     true);
    Obj* hrt = rt(hit);
    text(hrt, label, 27, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, 17}, Vec2{560, 40});
    if (badge) {
        float lw = textWidth(label, 27, false), tw = 62;
        // image() places by the rect's centre: offset by half the tag to leave a 12 px gap after the label
        Obj* tag = image(hrt, "beta", SPR_ROUND, rgb(C_ACCENT), Vec2{0, 0.5f}, Vec2{lw + 12 + tw / 2, 17},
                         Vec2{tw, 26}, 9);
        text(rt(tag), badge, 15, rgb(C_ON_ACCENT), MiddleCenter, true, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
             Vec2{0, 0}, Vec2{58, 26});
    }
    text(hrt, desc, 20, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, -19}, Vec2{600, 30});
    Obj* track = image(hrt, "track", SPR_ROUND, rgb(C_TRACK_OFF), Vec2{1, 0.5f}, Vec2{-44, 0}, Vec2{88, 50}, 25);
    Obj* knob = image(rt(track), "knob", SPR_CIRCLE, rgb(0xFFFFFF), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{40, 40});
    shadow(knob, Color{0, 0, 0, 0.12f}, Vec2{0, -1.5f});
    r.track.set(track);
    r.knob.set(knob);
    paintRow(r, true);
    onClick(gameObject(hit), nullptr, onRowClick, &r);
}

// One action row: label + description on the left, one or two small buttons on the right
static void onSaveButton(void* user) { saveAction((int)(intptr_t)user); }
static void smallButton(Obj* row, float right, const char* label, bool primary, int action) {
    const float w = 96, h = 48;
    Obj* b = image(row, "btn", SPR_ROUND, rgb(primary ? C_ACCENT : C_LINE), Vec2{1, 0.5f}, Vec2{-right - w / 2, 0},
                   Vec2{w, h}, 14, true);
    if (!primary)
        image(rt(b), "fill", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{w - 4, h - 4}, 12);
    text(rt(b), label, 22, rgb(primary ? C_ON_ACCENT : C_TEXT), MiddleCenter, primary, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
         Vec2{0, 1}, Vec2{w, h});
    onClick(gameObject(b), b, onSaveButton, (void*)(intptr_t)action);
}
static void actionRow(Obj* card, float y, const char* label, const char* desc, const char* second, int secondAction,
                      const char* primary, int primaryAction) {
    Obj* row = newUI("row", card);
    place(row, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, y}, Vec2{kRowW, 78});
    text(row, label, 27, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, 17}, Vec2{460, 40});
    text(row, desc, 20, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, -19}, Vec2{500, 30});
    smallButton(row, 0, primary, true, primaryAction);
    if (second) smallButton(row, 96 + 12, second, false, secondAction);
}

static void note(Obj* parent, float y, const char* s) {
    text(parent, s, 20, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{kCardW - 2 * kPad, 30});
}

static void volRow(Flow& f, int k);

// ---- 皮肤: preview cards (default, import, then every pack) ----
static void onSkinUse(void* u) { skinUse((int)(intptr_t)u); }
static void onSkinDelete(void* u) { skinAskDelete((int)(intptr_t)u); }
static void onSkinImport(void*) { skinImport(); }

static void skinCard(Obj* page, float cx, float cy, float w, float h, int id, const char* name) {
    bool cur = skinCurrent() == id;
    bool broken = id && skinBroken(id);
    Obj* outer = image(page, "skinCard", SPR_ROUND, rgb(cur ? C_ACCENT : C_LINE), Vec2{0.5f, 0.5f}, Vec2{cx, cy},
                       Vec2{w, h}, 18, true);
    Obj* inner = image(rt(outer), "skinCardBg", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                       Vec2{w - 3, h - 3}, 16);
    Obj* box = image(rt(inner), "skinPreviewBg", SPR_ROUND, rgb(C_SEG_BG), Vec2{0.5f, 0.5f}, Vec2{0, 20},
                     Vec2{w - 22, 128}, 12);
    bool seen = false;
    if (!broken) {
        Obj* pic = image(rt(box), "skinPreview", SPR_SOLID, Color{1, 1, 1, 1}, Vec2{0.5f, 0.5f}, Vec2{0, 0},
                         Vec2{w - 30, 118}, 0, false);
        seen = skinLibPreview(id, pic);
        if (!seen) setActive(gameObject(pic), false);
    }
    if (!seen)
        text(rt(box), broken ? T("读不出来了", "Unreadable") : T("无预览", "No preview"), 18,
             rgb(broken ? C_WARN : C_MUTED), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 1},
             Vec2{w - 24, 30});
    text(rt(inner), name, 20, rgb(cur ? C_ACCENT : C_TEXT), MiddleCenter, cur, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
         Vec2{0, -72}, Vec2{w - 20, 30});
    if (id) {
        Obj* del = image(rt(inner), "skinDelete", SPR_CIRCLE, rgb(C_LINE), Vec2{1, 1}, Vec2{-17, -17}, Vec2{32, 32},
                         0, true);
        text(rt(del), "×", 20, rgb(C_TEXT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 1},
             Vec2{32, 32});
        onClick(gameObject(del), del, onSkinDelete, (void*)(intptr_t)id);
    }
    onClick(gameObject(outer), outer, onSkinUse, (void*)(intptr_t)id);
}
static void skinPlusCard(Obj* page, float cx, float cy, float w, float h) {
    Obj* outer = image(page, "skinCardAdd", SPR_ROUND, rgb(C_LINE), Vec2{0.5f, 0.5f}, Vec2{cx, cy}, Vec2{w, h}, 18,
                       true);
    Obj* inner = image(rt(outer), "skinCardAddBg", SPR_ROUND, rgb(C_SEG_BG), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                       Vec2{w - 3, h - 3}, 16);
    text(rt(inner), "+", 56, rgb(C_ACCENT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 22},
         Vec2{80, 80});
    text(rt(inner), T("导入皮肤", "Import skin"), 20, rgb(C_MUTED), MiddleCenter, false, Vec2{0.5f, 0.5f},
         Vec2{0.5f, 0.5f}, Vec2{0, -72}, Vec2{w - 20, 30});
    onClick(gameObject(outer), outer, onSkinImport, nullptr);
}
// ---- 个性: 自定义 COMBO (system keyboard; the preview re-renders after editing) ----
static Handle g_comboKb;
static Il2CppClass* g_kbCls = nullptr;
static const MethodInfo *g_kbOpen = nullptr, *g_kbText = nullptr, *g_kbStatus = nullptr, *g_kbActive = nullptr,
                      *g_kbSetActive = nullptr;
static int g_kbArgc = 0;
static char g_comboEdit[48];

static bool kbEnsure() {
    if (g_kbCls) return g_kbOpen != nullptr;
    g_kbCls = findClass("UnityEngine", "TouchScreenKeyboard");
    if (!g_kbCls) return false;
    g_kbText = findMethod(g_kbCls, "get_text", 0);
    g_kbStatus = findMethod(g_kbCls, "get_status", 0);
    g_kbActive = findMethod(g_kbCls, "get_active", 0);
    g_kbSetActive = findMethod(g_kbCls, "set_active", 1, IL2CPP_TYPE_BOOLEAN);
    for (int argc = 8; argc >= 5; argc--) {
        const MethodInfo* m = findMethod(g_kbCls, "Open", argc, IL2CPP_TYPE_STRING);
        if (m) {
            g_kbOpen = m;
            g_kbArgc = argc;
            break;
        }
    }
    return g_kbOpen != nullptr;
}

static void comboCfgOpen() {
    if (g_comboKb.get()) return;
    if (!kbEnsure()) {
        saveMessage(T("自定义 COMBO", "Custom COMBO"),
                    T("此设备无法打开系统输入法", "The system keyboard is unavailable"));
        return;
    }
    const char* init = g_cfg.comboText[0] ? g_cfg.comboText : "COMBO";
    snprintf(g_comboEdit, sizeof g_comboEdit, "%s", init);
    int type = 0, limit = 10;
    bool no = false, yes = true;
    const char* hint = T("自定义 COMBO 文字（最多 10 字）", "Custom COMBO word (up to 10)");
    void* a[8] = {str(g_comboEdit), &type, &no, &no, &no, &yes, str(hint), &limit};
    bool ok = false;
    Obj* kb = invokeObj(g_kbOpen, nullptr, a, &ok);
    if (!ok || !kb) {
        saveMessage(T("自定义 COMBO", "Custom COMBO"), T("无法打开系统输入法", "Could not open the keyboard"));
        return;
    }
    g_comboKb.set(kb);
    LOG("panel: custom combo keyboard open (%d args)", g_kbArgc);
}

static void comboKbTick() {
    Obj* kb = (Obj*)g_comboKb.get();
    if (!kb) return;
    bool ok = false;
    if (g_kbText) {
        Il2CppString* s = (Il2CppString*)invokeObj(g_kbText, kb, nullptr, &ok);
        if (ok && s) {
            char b[64];
            if (utf8(s, b, sizeof b) > 0) snprintf(g_comboEdit, sizeof g_comboEdit, "%s", b);
        }
    }
    bool closed = false;
    if (g_kbStatus) {
        Obj* st = invokeObj(g_kbStatus, kb, nullptr, &ok);
        if (ok && st) closed = *(int*)il2cpp_object_unbox(st) != 0;
    } else if (g_kbActive) {
        Obj* ac = invokeObj(g_kbActive, kb, nullptr, &ok);
        if (ok && ac) closed = !*(bool*)il2cpp_object_unbox(ac);
    }
    if (!closed) return;
    g_comboKb.clear();
    char v[48];
    int vi = 0;
    const char* p = g_comboEdit;
    while (*p == ' ' || *p == '\t') p++;
    for (; *p && vi < (int)sizeof v - 1; p++) v[vi++] = *p;
    while (vi > 0 && (v[vi - 1] == ' ' || v[vi - 1] == '\t')) vi--;
    v[vi] = 0;
    if (!vi) snprintf(v, sizeof v, "COMBO");
    snprintf(g_cfg.comboText, sizeof g_cfg.comboText, "%s", v);
    configSave();
    buildPage(false, true);
    LOG("panel: custom combo '%s'", g_cfg.comboText);
}

static void onComboEdit(void*) { comboCfgOpen(); }
static void onComboDefault(void*) {
    snprintf(g_cfg.comboText, sizeof g_cfg.comboText, "COMBO");
    g_cfg.comboSize = 100;
    configSave();
    buildPage(false, true);
    LOG("panel: custom combo reset to default");
}

static void comboPreviewApply() {
    Obj* t = (Obj*)g_comboPreviewWord.get();
    if (!alive(t)) return;
    int sz = 26 * g_cfg.comboSize / 100;
    if (sz < 8) sz = 8;
    setTextSize(t, sz);
}
static void comboPreview(Obj* page, float cy) {
    Obj* card = image(page, "comboPreview", SPR_ROUND, rgb(C_SEG_BG), Vec2{0.5f, 0.5f}, Vec2{0, cy},
                      Vec2{kRowW, 184}, 16);
    text(rt(card), "1234", 64, rgb(C_ACCENT), MiddleCenter, true, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 44},
         Vec2{kRowW - 40, 84});
    Obj* w = text(rt(card), g_cfg.comboText[0] ? g_cfg.comboText : "COMBO", 26, rgb(C_TEXT), MiddleCenter, false,
                  Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, -50}, Vec2{kRowW - 40, 56});
    g_comboPreviewWord.set(w);
    comboPreviewApply();
    text(rt(card), T("预览", "Preview"), 16, rgb(C_MUTED), MiddleRight, false, Vec2{1, 1}, Vec2{1, 1}, Vec2{-14, 12},
         Vec2{90, 24});
}

static void comboRow(Obj* page, float y) {
    Obj* row = newUI("row", page);
    place(row, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, y}, Vec2{kRowW, 78});
    text(row, T("自定义 COMBO", "Custom COMBO"), 27, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f},
         Vec2{0, 17}, Vec2{360, 40});
    text(row, T("点击编辑谱面里的 COMBO 文字", "Edit the COMBO word shown in a chart"), 20, rgb(C_MUTED),
         MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, -19}, Vec2{400, 30});
    float w = 90, h = 48;
    Obj* d = image(row, "btn", SPR_ROUND, rgb(C_LINE), Vec2{1, 0.5f}, Vec2{-112 - w / 2, 0}, Vec2{w, h}, 14, true);
    image(rt(d), "fill", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{w - 4, h - 4}, 12);
    text(rt(d), T("默认", "Default"), 22, rgb(C_TEXT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
         Vec2{0, 1}, Vec2{w, h});
    onClick(gameObject(d), d, onComboDefault, nullptr);
    Obj* b = image(row, "btn", SPR_ROUND, rgb(C_ACCENT), Vec2{1, 0.5f}, Vec2{-w / 2, 0}, Vec2{w, h}, 14, true);
    text(rt(b), T("编辑", "Edit"), 22, rgb(C_ON_ACCENT), MiddleCenter, true, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
         Vec2{0, 1}, Vec2{w, h});
    onClick(gameObject(b), b, onComboEdit, nullptr);
}

static void comboSizeRow(Flow& f);

static void onTitleStyle(void* user) {
    int style = (int)(intptr_t)user;
    if (splashStyleGet() == style) return;
    splashStyleSet(style);
    LOG("config: title style %d", style);
    buildPage(false, true);
}

static void titleStyleRow(Obj* page, float cy) {
    static const int styles[3] = {1, 3, 4};
    const char* labels[3] = {T("2th（2.0）", "2th (2.0)"), T("3th（3.0）", "3th (3.0)"),
                             T("4th（4.0）", "4th (4.0)")};
    int cur = splashStyleGet();
    int maxStyle = splashUnlockedMax();
    int show[3], n = 0;
    for (int i = 0; i < 3; i++)
        if (styles[i] <= maxStyle) show[n++] = i;
    if (!n) show[n++] = 0;
    const float gap = 12, w = (kRowW - 2 * gap) / 3;
    float total = n * w + (n - 1) * gap;
    Obj* row = newUI("titleRow", page);
    place(row, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, cy}, Vec2{kRowW, 58});
    for (int k = 0; k < n; k++) {
        int i = show[k];
        bool on = cur == styles[i] || (cur == 0 && k == 0);
        float x = -total / 2 + w / 2 + k * (w + gap);
        Obj* b = image(row, "titleOpt", SPR_ROUND, rgb(on ? C_ACCENT : C_SEG_BG), Vec2{0.5f, 0.5f}, Vec2{x, 0},
                       Vec2{w, 54}, 14, true);
        text(rt(b), labels[i], 22, rgb(on ? C_ON_ACCENT : C_TEXT), MiddleCenter, on, Vec2{0.5f, 0.5f},
             Vec2{0.5f, 0.5f}, Vec2{0, 1}, Vec2{w, 54});
        onClick(gameObject(b), b, onTitleStyle, (void*)(intptr_t)styles[i]);
    }
}

static void skinPage(Flow& f) {
    pageTitle(f, T("个性", "Personalise"));

    groupHead(f, T("皮肤", "Skins"));
    float top = f.y;
    Obj* box = frameStart(f);
    f.y -= 18;
    int n = skinLibCount();
    int items = n + 2;
    const float gap = 16, cardW = (kRowW - 2 * gap) / 3, cardH = 206;
    float x0 = -kRowW / 2 + cardW / 2;
    int rows = (items + 2) / 3;
    int idx = 0;
    for (int r = 0; r < rows; r++) {
        float cy = f.y - cardH / 2;
        for (int c = 0; c < 3 && idx < items; c++, idx++) {
            float cx = x0 + c * (cardW + gap);
            if (idx == 0) {
                skinCard(f.page, cx, cy, cardW, cardH, 0, T("默认", "Default"));
            } else if (idx == items - 1) {
                skinPlusCard(f.page, cx, cy, cardW, cardH);
            } else {
                int id;
                const char *name, *author;
                if (skinLibEntry(idx - 1, &id, &name, &author)) skinCard(f.page, cx, cy, cardW, cardH, id, name);
            }
        }
        f.y -= cardH;
        if (r + 1 < rows) f.y -= gap;
    }
    frameEnd(f, box, top);
    f.y -= 16;

    // COMBO
    groupHead(f, T("COMBO", "COMBO"));
    top = f.y;
    box = frameStart(f);
    f.y -= 18;
    comboPreview(f.page, f.y - 92);
    f.y -= 184 + 10;
    comboRow(f.page, f.y - 39);
    f.y -= 78;
    comboSizeRow(f);
    frameEnd(f, box, top);
    f.y -= 16;

    // Title / splash style (2.0 / 3.0 / 4.0); hides the styles the save has not unlocked
    groupHead(f, T("标题", "Title"));
    top = f.y;
    box = frameStart(f);
    f.y -= 18;
    titleStyleRow(f.page, f.y - 27);
    f.y -= 58;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("打击音效音量", "Hit sound volume"));
    top = f.y;
    box = frameStart(f);
    f.y -= 14;
    text(f.page, T("叠加在游戏的音效音量上，皮肤和原版音效都生效", "On top of the game's SE volume, skin or not"),
         17, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, f.y - 8}, Vec2{kRowW - 2 * kPad, 24});
    f.y -= 26;
    for (int k = 0; k < 3; k++) volRow(f, k);
    frameEnd(f, box, top);
    f.y -= 26;
    note(f.page, f.y, T("皮肤会替换音符、打击特效和打击音，下一首歌生效。", "Skins replace notes, hit effects and hit sounds from the next song."));
    f.y -= 28;
}

// ---- hit sound volume per note colour (blue = tap / hold, yellow = drag, red = flick): 0 - 200 % in 10 % steps ----
static int* volOf(int k) { return k == 0 ? &g_cfg.volTap : k == 1 ? &g_cfg.volDrag : &g_cfg.volFlick; }

static void paintSlider(SliderRow& s) {
    if (!alive((Obj*)s.track.get())) return;
    int v = *s.value;
    if (v < s.minV) v = s.minV;
    if (v > s.maxV) v = s.maxV;
    float f = (float)(v - s.minV) / (float)(s.maxV - s.minV);
    float w = s.w * f;
    if (w < 6) w = 6;
    Obj* fill = (Obj*)s.fill.get();
    Obj* knob = (Obj*)s.knob.get();
    if (alive(fill)) {
        setSize(rt(fill), Vec2{w, 10});
        setPos(rt(fill), Vec2{-s.w / 2 + w / 2, 0});
    }
    if (alive(knob)) setPos(rt(knob), Vec2{(f - 0.5f) * s.w, 0});
    Obj* t = (Obj*)s.text.get();
    if (alive(t)) {
        char b[16];
        snprintf(b, sizeof b, "%d%%", v);
        setText(t, b);
    }
}
static void comboSizeRow(Flow& f) {
    float cy = f.y - 20;
    text(f.page, T("COMBO 大小", "COMBO size"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f},
         Vec2{kPad, cy}, Vec2{380, 36});
    Obj* v = text(f.page, "", 22, rgb(C_HILITE), MiddleRight, true, Vec2{1, 0.5f}, Vec2{1, 0.5f}, Vec2{-kPad, cy},
                  Vec2{90, 36});
    float sy = f.y - 56;
    const float tw = 760;
    Obj* hit = image(f.page, "comboSizeHit", SPR_SOLID, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f}, Vec2{0, sy},
                     Vec2{tw + 36, 36}, 0, true);
    Obj* track = image(rt(hit), "comboSizeTrack", SPR_ROUND, rgb(C_TRACK_OFF), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                       Vec2{tw, 10}, 5);
    Obj* fill = image(rt(track), "comboSizeFill", SPR_ROUND, rgb(C_ACCENT), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                      Vec2{6, 10}, 5);
    Obj* knob = image(rt(track), "comboSizeKnob", SPR_CIRCLE, rgb(0xFFFFFF), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                      Vec2{28, 28});
    shadow(knob, Color{0, 0, 0, 0.18f}, Vec2{0, -1.5f});
    if (g_sliderN < kMaxSliders) {
        SliderRow& s = g_sliders[g_sliderN++];
        s.value = &g_cfg.comboSize;
        s.minV = 50;
        s.maxV = 200;
        s.step = 5;
        s.w = tw;
        s.color = C_ACCENT;
        s.hit.set(hit);
        s.track.set(track);
        s.fill.set(fill);
        s.knob.set(knob);
        s.text.set(v);
        paintSlider(s);
    }
    f.y -= 78;
}
static void paintVol(int k) {
    bool painted = false;
    for (int i = 0; i < g_sliderN; i++)
        if (g_sliders[i].value == volOf(k)) {
            paintSlider(g_sliders[i]);
            painted = true;
        }
    if (painted) return;
    Obj* t = (Obj*)g_volText[k].get();
    if (!alive(t)) return;
    char b[16];
    snprintf(b, sizeof b, "%d%%", *volOf(k));
    setText(t, b);
}
static void setSlider(SliderRow& s, int v, bool save) {
    int lo = s.minV, st = s.step;
    v = ((v - lo + st / 2) / st) * st + lo;
    if (v < lo) v = lo;
    if (v > s.maxV) v = s.maxV;
    bool changed = *s.value != v;
    *s.value = v;
    if (changed) {
        paintSlider(s);
        if (s.value == &g_cfg.comboSize) comboPreviewApply();
    }
    if (save) {
        configSave();
        if (s.value == &g_cfg.comboSize)
            LOG("config: COMBO size %d%%", g_cfg.comboSize);
        else
            LOG("config: hit sound volume tap %d drag %d flick %d", g_cfg.volTap, g_cfg.volDrag, g_cfg.volFlick);
    }
}
static void applySlider(SliderRow& s, Vec2 px) {
    float x0, x1, y0, y1;
    Obj* track = (Obj*)s.track.get();
    if (!alive(track) || !screenBounds(rt(track), &x0, &x1, &y0, &y1)) return;
    float f = x1 > x0 ? (px.x - x0) / (x1 - x0) : 0;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    setSlider(s, s.minV + (int)(f * (s.maxV - s.minV) + 0.5f), false);
}
// a slider drag owns the finger: the page must not scroll under it
static void scrollLock(bool lock) {
    Obj* sr = (Obj*)g_scrollComp.get();
    if (alive(sr)) setEnabled(sr, !lock && !g_inputBlocked);
}
void panelBlockInput(bool on) {
    g_inputBlocked = on;
    if (on && g_sliderDrag >= 0) {  // a dialog opened mid-drag: drop the panel's slider
        if (g_sliderDrag < g_sliderN) setSlider(g_sliders[g_sliderDrag], *g_sliders[g_sliderDrag].value, true);
        g_sliderDrag = -1;
        g_sliderTouch = -1;
        scrollLock(false);
    }
    Obj* card = (Obj*)g_card.get();
    if (!alive(card)) return;
    Il2CppClass* CG = findClass("UnityEngine", "CanvasGroup");
    Obj* cg = CG ? getComponent(gameObject(card), CG) : nullptr;
    if (!cg) cg = addCanvasGroup(gameObject(card));
    if (cg) setBlocksRaycasts(cg, !on);
    scrollLock(on);
}
static void sliderTick() {
    if (g_inputBlocked || popIsOpen()) return;  // a dialog / the popover owns the finger: it must not reach the sliders
    if (g_sliderN <= 0) {
        if (g_sliderDrag >= 0) scrollLock(false);
        g_sliderDrag = -1;
        return;
    }
    if (g_sliderDrag >= g_sliderN) {
        scrollLock(false);
        g_sliderDrag = -1;
    }
    TouchInfo ts[10];
    int n = touches(ts, 10);
    for (int i = 0; i < n; i++) {
        TouchInfo& t = ts[i];
        if (g_sliderDrag >= 0) {
            if (t.id != g_sliderTouch) continue;
            if (t.phase == 3 || t.phase == 4) {
                setSlider(g_sliders[g_sliderDrag], *g_sliders[g_sliderDrag].value, true);
                g_sliderDrag = -1;
                g_sliderTouch = -1;
                scrollLock(false);
            } else {
                applySlider(g_sliders[g_sliderDrag], t.pos);
            }
            continue;
        }
        if (t.phase != 0) continue;
        for (int k = 0; k < g_sliderN; k++) {
            SliderRow& s = g_sliders[k];
            Obj* hit = (Obj*)s.hit.get();
            float x0, x1, y0, y1;
            if (!alive(hit) || !screenBounds(rt(hit), &x0, &x1, &y0, &y1)) continue;
            if (t.pos.x < x0 || t.pos.x > x1 || t.pos.y < y0 || t.pos.y > y1) continue;
            g_sliderDrag = k;
            g_sliderTouch = t.id;
            scrollLock(true);
            applySlider(s, t.pos);
            break;
        }
    }
}
static void onVol(void* user) {
    int u = (int)(intptr_t)user, k = u >> 1;
    int v = *volOf(k) + ((u & 1) ? 10 : -10);
    *volOf(k) = v < 0 ? 0 : v > 200 ? 200 : v;
    configSave();
    paintVol(k);
    LOG("config: hit sound volume tap %d drag %d flick %d", g_cfg.volTap, g_cfg.volDrag, g_cfg.volFlick);
}
static void volButton(Obj* page, float rightX, float y, const char* glyph, int user) {
    Obj* b = image(page, "step", SPR_ROUND, rgb(C_LINE), Vec2{1, 0.5f}, Vec2{rightX, y}, Vec2{46, 36}, 11, true);
    Obj* f = image(rt(b), "fill", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{42, 32}, 9);
    text(rt(f), glyph, 24, rgb(C_TEXT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 1},
         Vec2{42, 32});
    onClick(gameObject(b), b, onVol, (void*)(intptr_t)user);
}
static void volRow(Flow& f, int k) {
    const char* const names[3] = {T("蓝键（Tap / Hold）", "Blue (Tap / Hold)"), T("黄键（Drag）", "Yellow (Drag)"),
                                  T("红键（Flick）", "Red (Flick)")};
    float cy = f.y - 20;
    text(f.page, names[k], 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, cy},
         Vec2{380, 36});
    float plusX = -kPad - 23, valueX = plusX - 23 - 35, minusX = valueX - 32 - 23;
    volButton(f.page, plusX, cy, "+", k * 2 + 1);
    Obj* v = text(f.page, "", 22, rgb(C_HILITE), MiddleCenter, true, Vec2{1, 0.5f}, Vec2{0.5f, 0.5f},
                  Vec2{valueX, cy}, Vec2{70, 36});
    g_volText[k].set(v);
    volButton(f.page, minusX, cy, "−", k * 2);
    float sy = f.y - 56;
    const float tw = 800;
    Obj* hit = image(f.page, "volHit", SPR_SOLID, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f}, Vec2{0, sy}, Vec2{tw + 36, 36},
                     0, true);
    Obj* track = image(rt(hit), "volTrack", SPR_ROUND, rgb(C_TRACK_OFF), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{tw, 10}, 5);
    Obj* fill = image(rt(track), "volFill", SPR_ROUND, rgb(C_ACCENT), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{6, 10}, 5);
    Obj* knob = image(rt(track), "volKnob", SPR_CIRCLE, rgb(0xFFFFFF), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{28, 28});
    shadow(knob, Color{0, 0, 0, 0.18f}, Vec2{0, -1.5f});
    if (g_sliderN < kMaxSliders) {
        SliderRow& s = g_sliders[g_sliderN++];
        s.value = volOf(k);
        s.minV = 0;
        s.maxV = 200;
        s.step = 10;
        s.w = tw;
        s.color = C_ACCENT;
        s.hit.set(hit);
        s.track.set(track);
        s.fill.set(fill);
        s.knob.set(knob);
        s.text.set(v);
        paintSlider(s);
    }
    f.y -= 78;
}

// ---- 上隐条 height: 0 - 50 % of the screen in 1 % steps ----
static void paintMask() {
    Obj* t = (Obj*)g_maskText.get();
    if (!alive(t)) return;
    char b[16];
    snprintf(b, sizeof b, "%d%%", g_cfg.maskPct);
    setText(t, b);
}
static void onMask(void* user) {
    int v = g_cfg.maskPct + (int)(intptr_t)user;
    g_cfg.maskPct = v < 0 ? 0 : v > 50 ? 50 : v;
    configSave();
    paintMask();
    LOG("config: hide bar %d%%", g_cfg.maskPct);
}
static void maskRow(Obj* page, float y) {
    text(page, T("高度调整", "Band height"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{300, 36});
    text(page, T("从屏幕顶部算起", "from the top of the screen"), 17, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f},
         Vec2{0, 0.5f}, Vec2{kPad + 110, y - 1}, Vec2{240, 30});
    float plusX = -kPad - 30, valueX = plusX - 30 - 62, minusX = valueX - 62 - 30;
    const char* glyph[2] = {"−", "+"};
    for (int s = 0; s < 2; s++) {
        Obj* b = image(page, "step", SPR_ROUND, rgb(C_LINE), Vec2{1, 0.5f}, Vec2{s ? plusX : minusX, y}, Vec2{60, 46}, 14, true);
        Obj* f = image(rt(b), "fill", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{56, 42}, 12);
        text(rt(f), glyph[s], 28, rgb(C_TEXT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 1}, Vec2{56, 42});
        onClick(gameObject(b), b, onMask, (void*)(intptr_t)(s ? 1 : -1));
    }
    Obj* v = text(page, "", 23, rgb(C_HILITE), MiddleCenter, true, Vec2{1, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{valueX, y}, Vec2{120, 40});
    g_maskText.set(v);
    paintMask();
}

// the timing bar's size, 50 - 200 % in 10 % steps
static void paintOffSize() {
    Obj* t = (Obj*)g_offSizeText.get();
    if (!alive(t)) return;
    char b[16];
    snprintf(b, sizeof b, "%d%%", g_cfg.offsetSize);
    setText(t, b);
}
static void onOffSize(void* user) {
    int v = g_cfg.offsetSize + (int)(intptr_t)user;
    g_cfg.offsetSize = v < 50 ? 50 : v > 200 ? 200 : v;
    configSave();
    paintOffSize();
    LOG("config: timing bar size %d%%", g_cfg.offsetSize);
}
static void offSizeRow(Obj* page, float y) {
    text(page, T("偏移条大小", "Bar size"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{300, 36});
    text(page, T("连同指针和 EARLY / LATE", "with the pointer and EARLY / LATE"), 17, rgb(C_MUTED), MiddleLeft, false,
         Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad + 150, y - 1}, Vec2{300, 30});
    float plusX = -kPad - 30, valueX = plusX - 30 - 62, minusX = valueX - 62 - 30;
    const char* glyph[2] = {"−", "+"};
    for (int s = 0; s < 2; s++) {
        Obj* b = image(page, "step", SPR_ROUND, rgb(C_LINE), Vec2{1, 0.5f}, Vec2{s ? plusX : minusX, y}, Vec2{60, 46}, 14, true);
        Obj* f = image(rt(b), "fill", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{56, 42}, 12);
        text(rt(f), glyph[s], 28, rgb(C_TEXT), MiddleCenter, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 1}, Vec2{56, 42});
        onClick(gameObject(b), b, onOffSize, (void*)(intptr_t)(s ? 10 : -10));
    }
    Obj* v = text(page, "", 23, rgb(C_HILITE), MiddleCenter, true, Vec2{1, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{valueX, y}, Vec2{120, 40});
    g_offSizeText.set(v);
    paintOffSize();
}

static void posRow(int slot, Obj* parent, float y, const char* label, const char* desc, int* value,
                   void (*changed)()) {
    text(parent, label, 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{300, 36});
    text(parent, desc, 17, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad + 150, y - 1},
         Vec2{300, 30});
    const char* const opts[] = {T("上方", "Top"), T("下方", "Bottom")};
    const float w = 100;
    segmented(slot, parent, Vec2{1, 0.5f}, Vec2{-kPad - (2 * w + 8) / 2, y}, w, 40, opts, 2, value, changed);
}

static void onHudPos() {
    configSave();
    LOG("config: HUD position %s", g_cfg.hudPos ? "bottom" : "top");
}
static void hudPosRow(Obj* parent, float y) {
    posRow(8, parent, y, T("显示位置", "HUD position"), T("三项一起显示在上方或下方", "All three at the top or bottom"),
           &g_cfg.hudPos, onHudPos);
}

static int g_fpsVals[6] = {0, 30, 60, 90, 120, 144};
static int g_fpsN = 6;
static int g_fpsChoice = 0;

static void fpsOptions() {
    LOG("fps: options begin");
    float maxR = displayMaxRefresh();
    LOG("fps: maxRefresh=%.1f", maxR);
    const int all[6] = {0, 30, 60, 90, 120, 144};
    g_fpsN = 0;
    for (int i = 0; i < 6; i++) {
        int v = all[i];
        if (v == 0 || maxR <= 0 || (float)v <= maxR + 0.5f) g_fpsVals[g_fpsN++] = v;
    }
    if (g_fpsN < 1) {
        g_fpsVals[0] = 0;
        g_fpsN = 1;
    }
    int found = -1, nearest = 0;
    for (int i = 0; i < g_fpsN; i++) {
        if (g_fpsVals[i] == g_cfg.fpsLimit) found = i;
        if (g_fpsVals[i] <= g_cfg.fpsLimit) nearest = i;
    }
    g_fpsChoice = found >= 0 ? found : nearest;
    if (found < 0) g_cfg.fpsLimit = g_fpsVals[g_fpsChoice];
}

static void onFpsLimit() {
    g_cfg.fpsLimit = g_fpsVals[g_fpsChoice];
    configSave();
    LOG("config: frame limit %d", g_cfg.fpsLimit);
}

static void fpsLimitRow(Obj* parent, float y) {
    fpsOptions();
    text(parent, T("帧率上限", "Frame limit"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f},
         Vec2{kPad, y}, Vec2{300, 36});
    text(parent, T("0 = 跟随游戏", "0 = leave it to the game"), 17, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f},
         Vec2{0, 0.5f}, Vec2{kPad + 116, y - 1}, Vec2{260, 30});
    char labels[6][10];
    const char* ptr[6];
    for (int i = 0; i < g_fpsN; i++) {
        if (g_fpsVals[i] == 0) snprintf(labels[i], sizeof labels[i], "%s", T("默认", "Default"));
        else snprintf(labels[i], sizeof labels[i], "%d", g_fpsVals[i]);
        ptr[i] = labels[i];
    }
    float w = g_fpsN > 4 ? 86.f : 96.f;
    float total = g_fpsN * w + 8;
    segmented(9, parent, Vec2{1, 0.5f}, Vec2{-kPad - total / 2, y}, w, 40, ptr, g_fpsN, &g_fpsChoice, onFpsLimit);
}

static void accModeRow(Obj* parent, float y) {
    text(parent, T("计算方式", "Method"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{300, 36});
    const char* const modes[] = {T("实时", "Live"), T("最高", "Best")};
    const float w = 100;
    segmented(1, parent, Vec2{1, 0.5f}, Vec2{-kPad - (2 * w + 8) / 2, y}, w, 40, modes, 2, &g_cfg.accMode, onAccMode);
}

static void accSizeRow(Obj* parent, float y) {
    text(parent, T("显示大小", "Size"), 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{300, 36});
    const char* const sizes[] = {T("小", "Small"), T("大", "Large")};
    const float w = 100;
    g_accSizeChoice = g_cfg.accSwap ? 1 : 0;
    segmented(4, parent, Vec2{1, 0.5f}, Vec2{-kPad - (2 * w + 8) / 2, y}, w, 40, sizes, 2, &g_accSizeChoice, onAccSize);
}

// both languages in the label, so it can be found whichever one is on
static void langRow(Obj* parent, float y) {
    text(parent, "语音 / Language", 23, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad, y},
         Vec2{360, 36});
    const char* const langs[] = {"中文", "English"};
    const float w = 120;
    segmented(3, parent, Vec2{1, 0.5f}, Vec2{-kPad - (2 * w + 8) / 2, y}, w, 40, langs, 2, &g_cfg.lang, onLang);
}

// a wrapped paragraph (top at y); returns its height
static float para(Obj* page, float y, const char* s, int size, int color, bool bold = false, float indent = 0) {
    float w = kRowW - indent;
    float h = textHeight(s, size, bold, w);
    Obj* t = text(page, s, size, rgb(color), UpperLeft, bold, Vec2{0, 0.5f}, Vec2{0, 1}, Vec2{kPad + indent, y},
                  Vec2{w, h + 6});
    setTextWrap(t, true);
    return h;
}
static void sectionHead(Flow& f, const char* s, int color) {
    f.y -= 16;
    float cy = f.y - 16;
    image(f.page, "sectionBar", SPR_ROUND, rgb(C_ACCENT), Vec2{0, 0.5f}, Vec2{kPad, cy}, Vec2{5, 26}, 2.5f);
    text(f.page, s, 25, rgb(color), MiddleLeft, true, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{kPad + 16, cy},
         Vec2{kRowW - 16, 34});
    f.y -= 44;
}

// "完整显示类": each item chooses the pages it applies to through a dropdown on the right
// ---- the full-precision scope rows and their floating dropdown ----
struct Popover {
    bool open = false;
    int row = -1;
    Handle layer, scrim, wrap, group, panel;
    Handle optHit[5], optLabel[5], swTrack[5], swKnob[5];
    float openT = -1;
    float swT[5] = {1, 1, 1, 1, 1};
    float swFrom[5] = {0, 0, 0, 0, 0};
    float swTo[5] = {1, 1, 1, 1, 1};
    float swProg[5] = {1, 1, 1, 1, 1};
    int optN = 0;
    float popW = 310, popH = 128;
    Vec2 popBase{0, 0}, popFrom{0, 0};  // final centre and the clicked trigger, for the pop-out animation
    int onCol = 0, offCol = 0;
};
static Popover g_pop;
static bool popIsOpen() { return g_pop.open; }

static void clearScopeRows() {
    for (int i = 0; i < g_scopeRowN; i++) {
        ScopeRow& r = g_scopeRows[i];
        r.hit.clear();
        r.count.clear();
        r.chevL.clear();
        r.chevR.clear();
        r.n = 0;
    }
    g_scopeRowN = 0;
}

static void paintScopeRow(ScopeRow& r) {
    char b[160];
    b[0] = 0;
    int on = 0;
    for (int i = 0; i < r.n; i++) {
        if (!r.values[i] || !*r.values[i]) continue;
        if (on++) strncat(b, T("、", ", "), sizeof b - strlen(b) - 1);
        strncat(b, r.labels[i], sizeof b - strlen(b) - 1);
    }
    if (!on) snprintf(b, sizeof b, "%s", T("未选择", "None"));
    Obj* t = (Obj*)r.count.get();
    if (alive(t)) setText(t, b);
}

static void paintPopSwitch(int i) {
    Obj* tr = (Obj*)g_pop.swTrack[i].get();
    Obj* kn = (Obj*)g_pop.swKnob[i].get();
    float t = g_pop.swT[i];
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    if (alive(tr)) setColor(tr, rgb(themeMix(g_pop.offCol, g_pop.onCol, t)));
    if (alive(kn)) {
        setColor(kn, rgb(0xFFFFFF));
        setPos(rt(kn), Vec2{-11.f + 22.f * t, 0});
    }
}

static void popClose() {
    if (g_pop.layer.h) {
        Obj* l = (Obj*)g_pop.layer.get();
        if (alive(l)) destroy(gameObject(l));
    }
    g_pop.layer.clear();
    g_pop.scrim.clear();
    g_pop.wrap.clear();
    g_pop.group.clear();
    g_pop.panel.clear();
    for (int i = 0; i < 5; i++) {
        g_pop.optHit[i].clear();
        g_pop.optLabel[i].clear();
        g_pop.swTrack[i].clear();
        g_pop.swKnob[i].clear();
    }
    g_pop.optN = 0;
    g_pop.open = false;
    g_pop.row = -1;
    g_pop.openT = -1;
    scrollLock(false);
}

static void onPopScrim(void*) { popClose(); }

static void startPopSwitch(int i, bool on) {
    g_pop.swFrom[i] = g_pop.swT[i];
    g_pop.swTo[i] = on ? 1.f : 0.f;
    g_pop.swProg[i] = 0.f;
}

static void onPopOpt(void* user) {
    int i = (int)(intptr_t)user;
    if (!g_pop.open || g_pop.row < 0 || g_pop.row >= g_scopeRowN) return;
    ScopeRow& r = g_scopeRows[g_pop.row];
    if (i < 0 || i >= r.n || !r.values[i]) return;
    bool nv = !*r.values[i];
    *r.values[i] = nv;
    configSave();
    startPopSwitch(i, nv);
    paintScopeRow(r);
    LOG("config: %s %d", r.keys[i], nv ? 1 : 0);
}

static void openScopePop(int row) {
    if (row < 0 || row >= g_scopeRowN) return;
    if (g_pop.open) popClose();
    ScopeRow& r = g_scopeRows[row];
    Obj* trigger = (Obj*)r.hit.get();
    Obj* root = (Obj*)g_root.get();
    if (!alive(trigger) || !alive(root)) return;
    float sx0, sx1, sy0, sy1;
    if (!screenBounds(rt(trigger), &sx0, &sx1, &sy0, &sy1)) return;
    Vec2 c = screenToCanvas(Vec2{(sx0 + sx1) * 0.5f, (sy0 + sy1) * 0.5f});
    Vec2 c0 = screenToCanvas(Vec2{sx0, sy0});
    Vec2 c1 = screenToCanvas(Vec2{sx1, sy1});
    float tw = fabsf(c1.x - c0.x), th = fabsf(c1.y - c0.y);
    if (tw < 1.f) tw = 104.f;
    if (th < 1.f) th = 40.f;

    const int n = r.n < 4 ? r.n : 4;
    const int m = n;
    const float popW = 310, optH = 54, padY = 8;
    const float popH = optH * m + padY * 2;
    // right-aligned with the trigger, just below it; flip above when there is no room, and keep on screen
    Vec2 ss = screenSize();
    float aspect = ss.y > 1.f ? ss.x / ss.y : 1.78f;
    float cw = canvasH() * aspect, ch = canvasH();
    float popX = c.x + tw * 0.5f - popW * 0.5f;
    float popY = c.y - th * 0.5f - 12.f - popH * 0.5f;
    if (popY - popH * 0.5f < -ch * 0.5f + 20.f) popY = c.y + th * 0.5f + 12.f + popH * 0.5f;
    if (popY + popH * 0.5f > ch * 0.5f - 20.f) popY = ch * 0.5f - 20.f - popH * 0.5f;
    if (popX + popW * 0.5f > cw * 0.5f - 16.f) popX = cw * 0.5f - 16.f - popW * 0.5f;
    if (popX - popW * 0.5f < -cw * 0.5f + 16.f) popX = -cw * 0.5f + 16.f + popW * 0.5f;

    g_pop.open = true;
    g_pop.row = row;
    g_pop.optN = m;
    g_pop.popW = popW;
    g_pop.popH = popH;
    g_pop.onCol = C_ACCENT;
    g_pop.offCol = C_TRACK_OFF;
    g_pop.openT = 0.f;
    g_pop.popBase = Vec2{popX, popY};
    g_pop.popFrom = c;  // the dropdown always pops out of the trigger that was tapped

    Obj* layer = newUI("popLayer", root);
    stretch(layer, 0);
    g_pop.layer.set(layer);

    // dim the whole screen a little; tapping it closes the dropdown
    Obj* scrim = image(layer, "popScrim", SPR_SOLID, Color{0.01f, 0.01f, 0.02f, 0.f}, Vec2{0.5f, 0.5f}, Vec2{0, 0},
                       Vec2{100, 100}, 0, true);
    stretch(rt(scrim), -20);
    onClick(gameObject(scrim), nullptr, onPopScrim, nullptr);
    g_pop.scrim.set(scrim);

    Obj* wrap = newUI("pop", layer);
    place(wrap, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, g_pop.popFrom, Vec2{popW, popH});
    g_pop.wrap.set(wrap);
    Obj* grp = addCanvasGroup(gameObject(wrap));
    if (grp) setGroupAlpha(grp, 0.f);
    g_pop.group.set(grp);
    setScale(wrap, 0.86f);

    // soft shadow, opaque card body and hairline border: the same card style as the settings panel
    image(wrap, "sh3", SPR_ROUND, Color{0, 0, 0, 0.07f}, Vec2{0.5f, 0.5f}, Vec2{0, -10}, Vec2{popW + 34, popH + 34}, 29);
    image(wrap, "sh2", SPR_ROUND, Color{0, 0, 0, 0.10f}, Vec2{0.5f, 0.5f}, Vec2{0, -6}, Vec2{popW + 22, popH + 22}, 27);
    image(wrap, "sh1", SPR_ROUND, Color{0, 0, 0, 0.14f}, Vec2{0.5f, 0.5f}, Vec2{0, -3}, Vec2{popW + 10, popH + 10}, 25);
    image(wrap, "popBorder", SPR_ROUND, rgb(C_LINE), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{popW + 4, popH + 4}, 26);
    Obj* panel = image(wrap, "popPanel", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{popW, popH}, 24,
                       true);
    g_pop.panel.set(panel);

    float top = popH * 0.5f;
    for (int i = 0; i < m; i++) {
        float cy = top - padY - optH * (i + 0.5f);
        Obj* hit = image(wrap, "optHit", SPR_ROUND, Color{1, 1, 1, 0}, Vec2{0.5f, 0.5f}, Vec2{0, cy},
                         Vec2{popW - 20, optH - 6}, 14, true);
        onClick(gameObject(hit), hit, onPopOpt, (void*)(intptr_t)i);
        g_pop.optHit[i].set(hit);
        Obj* lbl = text(rt(hit), r.labels[i], 24, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f},
                        Vec2{0, 0.5f}, Vec2{16, 0}, Vec2{popW - 140, 32});
        g_pop.optLabel[i].set(lbl);
        float trackX = (popW - 20) * 0.5f - 14 - 26;
        Obj* track = image(rt(hit), "swTrack", SPR_ROUND, rgb(C_TRACK_OFF), Vec2{0.5f, 0.5f}, Vec2{trackX, 0},
                           Vec2{52, 30}, 15);
        g_pop.swTrack[i].set(track);
        Obj* knob = image(rt(track), "swKnob", SPR_CIRCLE, rgb(0xFFFFFF), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{24, 24});
        shadow(knob, Color{0, 0, 0, 0.18f}, Vec2{0, -1.5f});
        g_pop.swKnob[i].set(knob);
        bool on = r.values[i] && *r.values[i];
        g_pop.swT[i] = on ? 1.f : 0.f;
        g_pop.swFrom[i] = g_pop.swT[i];
        g_pop.swTo[i] = g_pop.swT[i];
        g_pop.swProg[i] = 1.f;
        paintPopSwitch(i);
    }
    scrollLock(true);
}

static void onScopeTrigger(void* user) {
    int idx = (int)(intptr_t)user;
    if (g_pop.open && g_pop.row == idx)
        popClose();
    else
        openScopePop(idx);
}

static void popTick(float dt) {
    if (!g_pop.open) return;
    if (g_pop.openT >= 0.f) {  // soft pop-out from the clicked trigger
        g_pop.openT += dt;
        float t = g_pop.openT / 0.26f;
        if (t > 1.f) t = 1.f;
        float e = philot_motion::enter(t);
        float move = philot_motion::springBouncy(t);
        Obj* wrap = (Obj*)g_pop.wrap.get();
        if (alive(wrap)) {
            Vec2 p{g_pop.popFrom.x + (g_pop.popBase.x - g_pop.popFrom.x) * move,
                   g_pop.popFrom.y + (g_pop.popBase.y - g_pop.popFrom.y) * move};
            setPos(rt(wrap), p);
            setScale(wrap, 0.86f + 0.14f * move);
        }
        Obj* grp = (Obj*)g_pop.group.get();
        if (alive(grp)) setGroupAlpha(grp, e);
        Obj* scrim = (Obj*)g_pop.scrim.get();
        if (alive(scrim)) setColor(scrim, Color{0.01f, 0.01f, 0.02f, 0.34f * philot_motion::standard(t)});
        if (g_pop.openT >= 0.26f) {
            g_pop.openT = -1.f;
            if (alive(wrap)) {
                setPos(rt(wrap), g_pop.popBase);
                setScale(wrap, 1.f);
            }
            if (alive(grp)) setGroupAlpha(grp, 1.f);
            if (alive(scrim)) setColor(scrim, Color{0.01f, 0.01f, 0.02f, 0.34f});
        }
    }
    for (int i = 0; i < g_pop.optN; i++) {
        if (g_pop.swProg[i] >= 1.f) continue;
        g_pop.swProg[i] += dt / 0.36f;
        if (g_pop.swProg[i] > 1.f) g_pop.swProg[i] = 1.f;
        float e = philot_motion::springBouncy(g_pop.swProg[i]);
        g_pop.swT[i] = g_pop.swFrom[i] + (g_pop.swTo[i] - g_pop.swFrom[i]) * e;
        paintPopSwitch(i);
    }
}

static void scopeRow(Obj* parent, float y, const char* labelText, const char* descText, const char* const* opts,
                     bool** values, const char* const* keys, int n) {
    const float rowH = 100;
    Obj* row = newUI("row", parent);
    place(row, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, y}, Vec2{kRowW, rowH});
    text(row, labelText, 27, rgb(C_TEXT), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, 38},
         Vec2{kRowW - 232, 40});
    text(row, descText, 20, rgb(C_MUTED), MiddleLeft, false, Vec2{0, 0.5f}, Vec2{0, 0.5f}, Vec2{0, 2},
         Vec2{kRowW - 232, 30});
    int idx = g_scopeRowN;
    if (idx >= 4) return;
    ScopeRow& r = g_scopeRows[g_scopeRowN++];
    r.n = n > 4 ? 4 : n;
    r.title = labelText;
    for (int i = 0; i < r.n; i++) {
        r.values[i] = values[i];
        r.keys[i] = keys[i];
        r.labels[i] = opts[i];
    }
    // a rounded dropdown trigger on the right: the chosen items (or 关闭) plus a chevron
    image(row, "scopeBtnRing", SPR_ROUND, rgb(C_LINE, 0.65f), Vec2{1, 0.5f}, Vec2{-116, 20}, Vec2{224, 44}, 22);
    Obj* btn = image(row, "scopeBtn", SPR_ROUND, rgb(C_SEG_BG), Vec2{1, 0.5f}, Vec2{-116, 20}, Vec2{220, 40}, 20, true);
    Obj* cnt = text(rt(btn), "", 18, rgb(C_TEXT), MiddleLeft, false, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f},
                    Vec2{-11, 0}, Vec2{178, 34});
    Obj* cl = image(rt(btn), "chevL", SPR_ROUND, rgb(C_MUTED), Vec2{0.5f, 0.5f}, Vec2{84, 0}, Vec2{8.2f, 2.6f}, 1.3f,
                    false);
    Obj* cr = image(rt(btn), "chevR", SPR_ROUND, rgb(C_MUTED), Vec2{0.5f, 0.5f}, Vec2{90, 0}, Vec2{8.2f, 2.6f}, 1.3f,
                    false);
    if (cl) setEuler(rt(cl), Vec3{0, 0, -40});
    if (cr) setEuler(rt(cr), Vec3{0, 0, 40});
    r.hit.set(btn);
    r.count.set(cnt);
    r.chevL.set(cl);
    r.chevR.set(cr);
    paintScopeRow(r);
    onClick(gameObject(btn), btn, onScopeTrigger, (void*)(intptr_t)idx);
}

// "辅助": RKS / accuracy / judgement displays.
static void auxPage(Flow& f) {
    pageTitle(f, T("辅助", "Assist"));

    groupHead(f, T("完整显示类", "Full precision"));
    float top = f.y;
    Obj* box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("RKS完整显示", "Full RKS"),
              T("玩家栏的 RKS 显示三位小数", "Shows RKS with 3 decimals in the player bar"),
              &g_cfg.rksFull);
    f.y -= kRowStep;
    {
        const char* const opts[] = {T("选曲页面", "Song select"), T("结算页面", "Result")};
        bool* vals[] = {&g_cfg.percentFullSong, &g_cfg.percentFullResult};
        const char* const keys[] = {"full accuracy song select", "full accuracy result"};
        scopeRow(f.page, f.y - 58, T("百分比完整显示", "Full accuracy"),
                 T("勾选的页面显示四位小数", "Checked pages show 4 decimals"), opts, vals, keys, 2);
    }
    f.y -= 84;
    {
        const char* const opts[] = {T("选曲页面", "Song select"), T("谱面页面", "In chart")};
        bool* vals[] = {&g_cfg.levelFullSong, &g_cfg.levelFullChart};
        const char* const keys[] = {"full difficulty song select", "full difficulty in chart"};
        scopeRow(f.page, f.y - 58, T("谱面难度完整显示", "Full difficulty"),
                 T("勾选的页面显示完整定数", "Checked pages show the exact constant"),
                 opts, vals, keys, 2);
    }
    f.y -= 84;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("暂停类", "Pause"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("暂停回放", "Replay before resuming"),
              T("按继续后倒数准备时间并回放谱面，不影响判定", "Replays the chart during a lead-in after Resume"), &g_cfg.resumePreview);
    f.y -= kRowStep;
    durationRow(f.page, f.y - 26);
    f.y -= kStepStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("分数与准确度显示类", "Score & accuracy"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("百分比显示", "Accuracy line"),
              T("打歌时在分数下方用小字显示 Accuracy 百分比", "Shows the accuracy under the score while playing"), &g_cfg.accShow);
    f.y -= kRowStep;
    if (g_cfg.accShow) {
        accModeRow(f.page, f.y - 30);
        f.y -= kSegStep;
        accSizeRow(f.page, f.y - 30);
        f.y -= kSegStep;
    }
    toggleRow(f.page, f.y - 38, T("满分开局", "Full score start"),
              T("分数和 ACC 从满分开始，出现非 Perfect 判定时实时扣除；只影响打歌显示",
                "Score and ACC start full, then drop with non-Perfect hits; display only"),
              &g_cfg.fullStart);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("选曲页面置顶百分比显示", "Pin song-select accuracy"),
              T("在曲绘上方额外显示准度和详情按钮；关闭后只保留原版位置（仍可点击分数查看详细信息）",
                "Also shows the accuracy and Details button above the cover; off = the original spot only (tap the score for details)"),
              &g_cfg.songTopAcc);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("点击速度显示", "Taps per second (CPS)"),
              T("打歌时在准度下方显示每秒点击速度", "Shows taps per second under the accuracy while playing"),
              &g_cfg.cpsShow);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("谱面剩余时间显示", "Remaining time"),
              T("打歌时显示谱面剩余时间倒计时", "Shows a countdown of the remaining chart time"),
              &g_cfg.timeShow);
    f.y -= kRowStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("判定显示类", "Judgements"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("详细显示", "Judgement counts"),
              T("判定数量，位置跟随「显示位置」", "Counts; follows HUD position"), &g_cfg.judgeShow);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("偏移条", "Timing bar"),
              T("实时偏早/偏晚，位置跟随「显示位置」", "Early/late pointer; follows HUD position"), &g_cfg.offsetBar);
    f.y -= kRowStep;
    if (g_cfg.offsetBar) {
        offSizeRow(f.page, f.y - 26);
        f.y -= kStepStep;
    }
    toggleRow(f.page, f.y - 38, T("延迟显示", "Show delay in ms"),
              T("具体毫秒数，位置跟随「显示位置」", "Exact ms; follows HUD position"), &g_cfg.offsetMs);
    f.y -= kRowStep;
    hudPosRow(f.page, f.y - 30);
    f.y -= kSegStep;
    frameEnd(f, box, top);
    f.y -= 26;
    note(f.page, f.y, T("实时：按已判定的音符计算；最高：之后全部 Perfect 能达到的准度。", "Live: notes judged so far. Best: reachable with all Perfects left."));
    f.y -= 30;
    note(f.page, f.y, T("判定详情颜色：黄色 Perfect，蓝色 Good，灰色 Bad + Miss。", "Colours: yellow Perfect, blue Good, grey Bad + Miss."));
    f.y -= 30;
    note(f.page, f.y, T("偏移条左边是偏早、右边是偏晚，颜色跟随判定区间（开皮肤时用皮肤的颜色）。", "Timing bar: early on the left, late on the right, in the judgement colours (the skin's when one is on)."));
    f.y -= 30;
    note(f.page, f.y, T("打开「延迟显示」后，会显示这一下的具体毫秒数。", "With Show delay in ms on, the exact milliseconds of each hit appear."));
    f.y -= 30;
}

// "杂项": the top hide bar, then the game tweaks.
static void miscPage(Flow& f) {
    pageTitle(f, T("杂项", "Misc"));
    LOG("misc: build begin");

    groupHead(f, T("登录", "Login"));
    float top = f.y;
    Obj* box = frameStart(f);
    f.y -= 10;
    actionRow(f.page, f.y - 38, T("TapTap跳转登录", "TapTap login"),
              T("用登录器本身选项，当游戏不能登录时请使用", "A backup option: try it when the game's login fails"),
              nullptr, 0, accountLoggedIn() ? T("已登录", "Logged in") : T("登录", "Log in"), SAVE_LOGIN);
    f.y -= kRowStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("娱乐类", "Extras"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("显示课题模式", "Show course mode"),
              T("选歌界面的「普通 | 课题」切换", "The Normal | Course switch in song select"), &g_cfg.showCourse);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("显示练习模式", "Show practice mode"),
              T("选歌界面的练习开关（镜像开关旁边）", "The Practice switch next to Mirror in song select"),
              &g_cfg.showPractice);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("联机模式", "Online mode"),
              T("选歌界面的联机入口", "The Online entry in song select"),
              &g_cfg.showOnline, "BETA");
    f.y -= kRowStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("隐藏类", "Hiding"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("隐藏谱面等级", "Hide chart level"),
              T("打歌时不显示谱面等级", "No chart level while playing"), &g_cfg.hideLevel);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("隐藏分数", "Hide score"),
              T("打歌时不显示分数", "No score while playing"), &g_cfg.hideScore);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("隐藏COMBO", "Hide combo"),
              T("打歌时不显示连击数和 COMBO 字样", "No combo count or COMBO label while playing"), &g_cfg.hideCombo);
    f.y -= kRowStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("上隐条类", "Top hide bar"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("上隐条显示", "Top hide bar"),
              T("屏幕上方的黑色遮罩，只遮谱面；有音符的判定线进入时自动变透明", "A black band over the top of the chart; clears for judge lines with notes"),
              &g_cfg.maskOn);
    f.y -= kRowStep;
    maskRow(f.page, f.y - 26);
    f.y -= kStepStep;
    actionRow(f.page, f.y - 38, T("调整上隐条", "Adjust the hide bar"),
              T("在当前页面拖动遮罩下边；右下角确认", "Drag the band's lower edge on this page; confirm at the bottom right"), nullptr, 0,
              T("开始", "Start"), SAVE_MASK_PREVIEW);
    f.y -= kRowStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("其他类", "Other"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("快速加载", "Fast loading"),
              T("减少Loading的加载时间，但会增加性能消耗", "Shortens Loading time, but costs more performance"), &g_cfg.fastLoad);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("跳过开头/结尾", "Skip intro / ending"),
              T("打歌时右下角出现「跳过」按钮：开头较长时跳到第一个音符，结尾较长时直接结束", "A Skip pill at the bottom right: jumps to the first note after a long intro, or ends after the last note"), &g_cfg.skip);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("正解音", "On-time hit sounds"),
              T("打击音不跟手指时机走，每个音符都在正确的时间响", "Every note's hit sound plays at its exact time, not at your touch"), &g_cfg.correctSound);
    f.y -= kRowStep;
    langRow(f.page, f.y - 30);
    f.y -= kSegStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("性能优化实验", "Performance experiments"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("关闭选曲界面光效", "Song-select glow off"),
              T("关闭选曲界面背后的发光网格，减少性能消耗", "Turns off the glowing grid behind the song list to save performance"),
              &g_cfg.noBgSong);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("关闭选章节界面光效", "Chapter-select glow off"),
              T("关闭选章节界面背后的发光网格", "Turns off the glowing grid behind the chapter select"),
              &g_cfg.noBgChapter);
    f.y -= kRowStep;
    toggleRow(f.page, f.y - 38, T("关闭开始界面光效", "Title glow off"),
              T("关闭开始界面（标题页）背后的发光网格", "Turns off the glowing grid behind the title screen"),
              &g_cfg.noBgTitle);
    f.y -= kRowStep;
    frameEnd(f, box, top);
    f.y -= 16;

    groupHead(f, T("帧数类", "Frame rate"));
    top = f.y;
    box = frameStart(f);
    f.y -= 10;
    toggleRow(f.page, f.y - 38, T("FPS显示", "FPS counter"),
              T("打歌时在左上角显示实时帧数", "Shows the live frame rate at the top left while playing"), &g_cfg.fpsShow);
    f.y -= kRowStep;
    LOG("misc: fps group");
    fpsLimitRow(f.page, f.y - 30);
    LOG("misc: fps row done");
    f.y -= kSegStep;
    frameEnd(f, box, top);
    f.y -= 26;
    note(f.page, f.y, T("快速加载不影响进入歌曲时的加载（那边要等谱面和音乐）。", "Fast loading does not change song loading (chart and music)."));
    f.y -= 30;
    LOG("misc: build done");
}

// "关于": the free notice, the disclaimer, the promise.
static void aboutPage(Flow& f) {
    pageTitle(f, T("关于", "About"));

    sectionHead(f, T("注意", "Notice"), C_WARN);
    float top = f.y;
    Obj* box = frameStart(f);
    f.y -= 8;
    f.y -= para(f.page, f.y, T("Philot是完全免费喵。如果你是花钱买到的，那你被骗了喵！", "Philot is completely free, meow. If you paid for it, you were scammed, meow!"), 21, C_WARN, true) + 10;
    frameEnd(f, box, top);

    sectionHead(f, T("免责声明", "Disclaimer"), C_TEXT);
    top = f.y;
    box = frameStart(f);
    f.y -= 8;
    f.y -= para(f.page, f.y, T("Philot是玩家自制的非官方LSP模块，与鸽游（Pigeon Games）没有关联。", "Philot is a fan-made, unofficial LSP module. It is not affiliated with Pigeon Games."), 20, C_BODY) + 10;
    f.y -= para(f.page, f.y, T("Phigros以及其中的曲目、曲绘和谱面，版权归鸽游和各位原作者所有。", "Phigros and its songs, illustrations and charts belong to Pigeon Games and their original authors."), 20, C_BODY) + 10;
    f.y -= para(f.page, f.y, T("请不要在官方相关账号、官方群聊、官方频道提起本模块！", "Please do not mention this module in official accounts, official group chats or official channels!"), 20, g_cfg.panelLight ? 0xD32F2F : 0xFF6B6B, true) + 10;
    frameEnd(f, box, top);

    sectionHead(f, T("只为推分，杜绝作弊！", "For pushing scores, never cheat!"), C_TEXT);
    top = f.y;
    box = frameStart(f);
    f.y -= 8;
    f.y -= para(f.page, f.y, T("Philot 不修改官方的判定、分数和 RKS；练习和课题模式的成绩，都不会写进游戏的成绩记录。", "Philot does not change the official judgements, scores or RKS; practice and course results are never written to the game's records."), 20, C_BODY) + 10;
    frameEnd(f, box, top);

    sectionHead(f, T("更新内容", "What's new"), C_TEXT);
    top = f.y;
    box = frameStart(f);
    f.y -= 8;
    f.y -= para(f.page, f.y,
                T("v0.1.16 更新内容\n1. 更改部分UI内容以及重绘\n2. 修复“皮肤”双押键偏小问题，以及打击特效偏大问题，对部分皮肤修复意外闪退的可能\n3. 新增更多HUD显示内容\n4. 合并部分功能，并移除部分存在感很低的功能\n5. 新增“自定义COMBO”和“标题”\n6. 对辅助登录逻辑更改，修复部分安卓设备不能跳转tap的问题",
                  "v0.1.16\n1. Some UI changes and redrawn visuals\n2. Fixed small tap keys for dual notes in Skins and oversized hit effects; fixed possible crashes with some skins\n3. Added more HUD display options\n4. Merged some features and removed low-value ones\n5. Added custom COMBO and title\n6. Updated assist login logic to fix TapTap redirect on some Android devices"),
                20, C_BODY) + 10;
    f.y -= para(f.page, f.y,
                T("（自定义COMBO的预览会出现缺少字体的问题请忽略这个问题）",
                  "(The custom COMBO preview may miss its font; please ignore this.)"),
                20, g_cfg.panelLight ? 0xD32F2F : 0xFF6B6B, true) + 10;
    frameEnd(f, box, top);
}

static void pageBody(Flow& f) {
    if (g_tab == 2) {
        skinPage(f);
        return;
    }
    if (g_tab == 3) {
        aboutPage(f);
        return;
    }
    if (g_tab == 1) {
        miscPage(f);
        return;
    }
    auxPage(f);
}

static float scrollNormRaw() {
    Obj* sr = (Obj*)g_scrollComp.get();
    if (!alive(sr)) return -1;
    static const MethodInfo* get = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        Il2CppClass* c = findClass("UnityEngine.UI", "ScrollRect");
        if (c) get = findMethod(c, "get_verticalNormalizedPosition", 0);
    }
    return get ? callm<float>(get, sr) : -1;
}
static void setScrollNormRaw(float v) {
    Obj* sr = (Obj*)g_scrollComp.get();
    if (!alive(sr)) return;
    static const MethodInfo* set = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        Il2CppClass* c = findClass("UnityEngine.UI", "ScrollRect");
        if (c) set = findMethod(c, "set_verticalNormalizedPosition", 1);
    }
    if (set) callm<void>(set, sr, v);
}

static void buildPage(bool animate, bool preserveScroll) {
    Obj* card = (Obj*)g_card.get();
    if (!alive(card)) return;
    float keepScroll = preserveScroll ? scrollNormRaw() : -1;
    // The old page goes at once (no alpha cross-fade to dip through the card colour). A tab change then
    // reveals the new page block by block on a wave over the card's own background, which stays stable.
    if (g_oldPage.h && alive((Obj*)g_oldPage.get())) {
        destroy(gameObject((Obj*)g_oldPage.get()));
        g_oldPage.clear();
        g_oldGroup.clear();
    }
    Obj* old = (Obj*)g_page.get();
    if (alive(old)) destroy(gameObject(old));
    clearWave();
    clearPage();
    // The page fills the right side. Rows keep their card coordinates: the page is the card's size, placed in
    // the content so that, unscrolled, it sits exactly where the card is.
    float pageW = kCardW;
    float pageX = g_cardW / 2 - kCardW / 2;
    float vpTop = g_top - 12;
    float vpBot = -g_top + 12;
    Obj* content = scrollArea(card, "pageView", Vec2{pageX, (vpTop + vpBot) / 2}, Vec2{pageW, vpTop - vpBot}, 0);
    Obj* viewport = parentOf(content);
    Il2CppClass* srClass = findClass("UnityEngine.UI", "ScrollRect");
    g_scrollComp.set(srClass && alive(viewport) ? getComponent(gameObject(viewport), srClass) : nullptr);
    g_page.set(viewport);
    Obj* page = newUI("page", content);
    float pageY = g_top - vpTop;
    place(page, Vec2{0.5f, 1}, Vec2{0.5f, 1}, Vec2{0, pageY}, Vec2{pageW, g_cardH});
    Obj* pg = addCanvasGroup(gameObject(page));
    g_pageGroup.set(pg);
    g_pageRT.set(page);
    g_pageBaseY = pageY;
    // the page container is always settled; a tab change animates its blocks, not the whole page
    setGroupAlpha(pg, 1);
    g_pageSlide = 0;
    setPos(rt(page), Vec2{0, pageY});
    g_pageT = -1;
    g_pageAlpha = 1;
    g_oldT = -1;
    g_pageStartFrame = -1;

    Flow f;
    f.page = page;
    f.y = g_top - 36;
    pageBody(f);
    // content height: from the viewport's top to the lowest row, plus a little room
    scrollAreaSetHeight(content, vpTop - (f.y - 36));
    if (keepScroll >= 0) setScrollNormRaw(keepScroll);
    if (animate) startWave(page);  // tab change: the blocks cascade in, top to bottom
}

// A rebuild that must not read as an opening (theme / language): show the new panel at once, no cross-fade.
static void finishOpenInstant() {
    g_openT = -1;
    g_pageT = -1;
    g_pageStartFrame = -1;
    g_pageAlpha = 1;
    Obj* card = (Obj*)g_card.get();
    if (alive(card)) setScale(card, 1);
    Obj* dim = (Obj*)g_dim.get();
    if (alive(dim)) setColor(dim, Color{0.02f, 0.02f, 0.03f, 0.447f});
    Obj* pg = (Obj*)g_pageGroup.get();
    if (alive(pg)) setGroupAlpha(pg, 1);
    Obj* pr = (Obj*)g_pageRT.get();
    if (alive(pr)) setPos(rt(pr), Vec2{0, g_pageBaseY});
    if (g_root.h) uiFadeInstant((Obj*)g_root.get());
}

// make sure the open panel is settled before it is snapshotted for a theme transition
static void settlePanelOpen() {
    Obj* root = (Obj*)g_root.get();
    if (!alive(root)) return;
    if (g_waveT >= 0) {
        for (int i = 0; i < g_waveN; i++) {
            Obj* cg = (Obj*)g_wave[i].cg.get();
            if (alive(cg)) setGroupAlpha(cg, 1.f);
            Obj* r = (Obj*)g_wave[i].rt.get();
            if (alive(r)) setPos(r, Vec2{g_wave[i].baseX, g_wave[i].baseY});
        }
        g_waveT = -1;
    }
    g_openT = -1;
    Obj* card = (Obj*)g_card.get();
    if (alive(card)) setScale(card, 1.f);
    Obj* cg = (Obj*)g_cardGroup.get();
    if (alive(cg)) setGroupAlpha(cg, 1.f);
    Obj* dim = (Obj*)g_dim.get();
    if (alive(dim)) setColor(dim, Color{0.02f, 0.02f, 0.03f, 0.447f});
    Obj* cgRoot = rootGroup(root);
    if (cgRoot) setGroupAlpha(cgRoot, 1.f);
    uiFadeInstant(root);
}

// the theme button: a round sun / moon icon that morphs smoothly when the theme changes
static void onThemeTap(void*) {
    themeTweenFinish();  // a second tap mid-morph: settle the first morph at once
    popClose();
    settlePanelOpen();
    bool oldLight = g_cfg.panelLight;
    g_themeNext.pending = true;
    g_themeNext.oldLight = oldLight;
    g_themeNext.oldText = C_TEXT;
    g_themeNext.oldCut = C_SEG_BG;
    g_cfg.panelLight = !g_cfg.panelLight;
    configSave();
    g_themeSwap = true;  // the old panel stays on top and fades out over the new one (1000 ms)
    openPanel(nullptr);
    LOG("config: panel theme %s", g_cfg.panelLight ? "light" : "dark");
}

static void themeSwitch(Obj* card, float x, float y) {
    const float d = 44;
    image(card, "themeRing", SPR_CIRCLE, rgb(C_LINE), Vec2{0, 0.5f}, Vec2{x, y}, Vec2{d + 2, d + 2});
    Obj* btn = image(card, "themeBtn", SPR_CIRCLE, rgb(C_SEG_BG), Vec2{0, 0.5f}, Vec2{x, y}, Vec2{d, d}, 0, true);
    float targetNight = g_cfg.panelLight ? 0.f : 1.f;
    if (g_themeNext.pending) {
        float oldNight = g_themeNext.oldLight ? 0.f : 1.f;
        themeIconBuild(g_themeIcon, btn, g_themeNext.oldCut, C_SEG_BG, g_themeNext.oldText, C_TEXT, oldNight,
                       targetNight, true, 1.05f);
        g_themeNext.pending = false;
    } else {
        themeIconBuild(g_themeIcon, btn, C_SEG_BG, C_SEG_BG, C_TEXT, C_TEXT, targetNight, targetNight, false, 1.05f);
    }
    onClick(gameObject(btn), btn, onThemeTap, nullptr);
}

// paint the battery text/icon from the cached value (no IPC): used the moment the panel is rebuilt
static void paintBattery() {
    char b[16];
    if (g_batPct >= 0) snprintf(b, sizeof b, "%d%%", g_batPct);
    else snprintf(b, sizeof b, "--%%");
    Obj* t = (Obj*)g_batText.get();
    if (alive(t)) setText(t, b);
    Obj* f = (Obj*)g_batFill.get();
    if (alive(f)) {
        setActive(gameObject(f), g_batPct >= 0);
        if (g_batPct >= 0) {
            float frac = g_batPct / 100.f;
            if (frac > 1.f) frac = 1.f;
            float w = 18.f * frac;
            if (w < 1.f) w = 1.f;
            setSize(rt(f), Vec2{w, 6});
            setPos(rt(f), Vec2{-9.f + w / 2.f, 0});
        }
    }
}

// sidebar status: local time, a hairline, then battery percentage and icon
void sidebarStatusBuild(Obj* card, float cx, float ty, float lineY, float by, int textColor, int mutedColor,
                        int sideColor, int accentColor) {
    g_timeText.set(text(card, "--:--", 30, rgb(textColor), MiddleCenter, true, Vec2{0, 0.5f}, Vec2{0.5f, 0.5f},
                        Vec2{cx, ty}, Vec2{104, 42}));
    image(card, "statusLine", SPR_ROUND, rgb(mutedColor, 0.45f), Vec2{0, 0.5f}, Vec2{cx, lineY}, Vec2{30, 3}, 1.5f);
    const float bx = cx + 18;
    Obj* bat = image(card, "bat", SPR_ROUND, rgb(mutedColor), Vec2{0, 0.5f}, Vec2{bx, by}, Vec2{24, 12}, 3);
    image(rt(bat), "nub", SPR_SOLID, rgb(mutedColor), Vec2{1, 0.5f}, Vec2{2, 0}, Vec2{3, 5});
    image(rt(bat), "batIn", SPR_ROUND, rgb(sideColor), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{20, 8}, 2);
    g_batFill.set(image(rt(bat), "batFill", SPR_ROUND, rgb(accentColor), Vec2{0.5f, 0.5f}, Vec2{0, 0},
                        Vec2{18, 6}, 1.5f));
    g_batText.set(text(card, "--%", 16, rgb(mutedColor), MiddleRight, false, Vec2{0, 0.5f}, Vec2{1, 0.5f},
                       Vec2{cx - 2, by}, Vec2{46, 24}));
    g_clockAt = -1;
    g_statusAt = -1;
    g_batAt = -1;   // re-read on the next tick
    paintBattery(); // show the cached value immediately (a rebuild used to wait a few seconds for --%)
}

static void sidebarStatus(Obj* card, float cx) {
    float ty = g_top - g_cardH * 0.055f;
    sidebarStatusBuild(card, cx, ty, ty - g_cardH * 0.031f, ty - g_cardH * 0.056f, C_TEXT, C_MUTED, C_SIDE,
                       C_ACCENT);
}

#if defined(__ANDROID__)
// The application context, available even when UnityPlayer.currentActivity is not set yet.
static JObj currentApp(J& j) {
    JObj at = j.findClass("android/app/ActivityThread");
    if (j.exc() || !at) return nullptr;
    JObj cur = j.staticMethod(at, "currentApplication", "()Landroid/app/Application;");
    if (j.exc() || !cur) return nullptr;
    JObj app = j.callStaticObj(at, cur, nullptr);
    return j.exc() ? nullptr : app;
}

// The sticky BATTERY_CHANGED broadcast. This is what the system uses for its own battery display, so
// it works on every Android version, rooted or not, without an Activity and without sysfs.
static int batteryViaBroadcast(J& j, JObj ctx) {
    if (!ctx) return -1;
    JObj fc = j.findClass("android/content/IntentFilter");
    JObj ctor = fc ? j.method(fc, "<init>", "(Ljava/lang/String;)V") : nullptr;
    if (j.exc() || !ctor) return -1;
    JValue fv[1];
    fv[0].l = j.newString("android.intent.action.BATTERY_CHANGED");
    JObj filter = fv[0].l ? j.newObject(fc, ctor, fv) : nullptr;
    if (j.exc() || !filter) return -1;
    JObj cc = j.findClass("android/content/Context");
    JObj reg = cc ? j.method(cc, "registerReceiver",
                             "(Landroid/content/BroadcastReceiver;Landroid/content/IntentFilter;)"
                             "Landroid/content/Intent;") : nullptr;
    if (j.exc() || !reg) return -1;
    JValue rv[2];
    rv[0].l = nullptr;  // null receiver: only asks for the sticky Intent
    rv[1].l = filter;
    JObj it = j.callObj(ctx, reg, rv);
    if (j.exc() || !it) return -1;
    JObj ic = j.findClass("android/content/Intent");
    JObj getInt = ic ? j.method(ic, "getIntExtra", "(Ljava/lang/String;I)I") : nullptr;
    if (j.exc() || !getInt) return -1;
    JValue lv[2];
    lv[0].l = j.newString("level");
    lv[1].i = -1;
    int level = j.callInt(it, getInt, lv);
    JValue sv[2];
    sv[0].l = j.newString("scale");
    sv[1].i = 100;
    int scale = j.callInt(it, getInt, sv);
    if (j.exc()) return -1;
    if (scale <= 0) scale = 100;
    int pct = (int)((level * 100LL + scale / 2) / scale);
    return level >= 0 && pct >= 0 && pct <= 100 ? pct : -1;
}

// BatteryManager through any Context (activity or application): unlike Unity's stripped SystemInfo
// getter and the power_supply sysfs nodes, this keeps working on every Android version.
static int batteryViaManager(J& j, JObj ctx) {
    if (!ctx) return -1;
    JObj cc = j.findClass("android/content/Context");
    JObj getSvc = cc ? j.method(cc, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;") : nullptr;
    JValue a[1];
    a[0].l = getSvc ? j.newString("batterymanager") : nullptr;  // Context.BATTERY_SERVICE
    JObj svc = (getSvc && a[0].l) ? j.callObj(ctx, getSvc, a) : nullptr;
    if (j.exc() || !svc) return -1;
    JObj bm = j.findClass("android/os/BatteryManager");
    JObj getProp = bm ? j.method(bm, "getIntProperty", "(I)I") : nullptr;
    if (j.exc() || !getProp) return -1;
    JValue p[1];
    p[0].i = 4;  // BatteryManager.BATTERY_PROPERTY_CAPACITY
    int pct = j.callInt(svc, getProp, p);
    if (j.exc()) return -1;
    return pct >= 0 && pct <= 100 ? pct : -1;
}

static int batteryViaJni() {
    J j;
    if (!jniEnv(j) || j.pushFrame(24) != 0) return -1;
    JObj app = currentApp(j);  // JNI only: safe on the battery worker, never touches il2cpp
    int pct = app ? batteryViaBroadcast(j, app) : -1;
    if (pct < 0 && app) pct = batteryViaManager(j, app);
    j.popFrame();
    if (j.exc()) return -1;
    return pct >= 0 && pct <= 100 ? pct : -1;
}

// The sticky-receiver read is a synchronous IPC that can stall a frame, so it runs on a worker thread and the
// panel just reads this cache. -1 = not read yet.
static volatile int g_batAsync = -1;
static bool g_batStarted = false;
static void* batWorker(void*) {
    for (;;) {
        int pct = batteryViaJni();
        if (pct >= 0) g_batAsync = pct;
        usleep(30 * 1000 * 1000);  // the battery moves slowly; keep the IPC rare
    }
    return nullptr;
}
static void batEnsureThread() {
    if (g_batStarted) return;
    g_batStarted = true;
    void* th = nullptr;
    if (pthread_create(&th, nullptr, batWorker, nullptr) == 0) pthread_detach(th);
    else g_batStarted = false;
}
#endif

// fallback for devices where UnityEngine.SystemInfo has no batteryLevel getter
static int readBatteryPct() {
    const char* const paths[] = {
            "/sys/class/power_supply/battery/capacity",
            "/sys/class/power_supply/BAT0/capacity",
            "/sys/class/power_supply/BAT1/capacity",
            "/sys/class/power_supply/bms/capacity",
            "/sys/class/power_supply/maxfg/capacity",
    };
    for (const char* path : paths) {
        int fd = open(path, 0);
        if (fd < 0) continue;
        char b[24];
        ssize_t n = read(fd, b, sizeof(b) - 1);
        close(fd);
        if (n <= 0) continue;
        b[n] = 0;
        int v = 0;
        bool any = false;
        for (ssize_t i = 0; i < n; i++) {
            if (b[i] >= '0' && b[i] <= '9') {
                v = v * 10 + (b[i] - '0');
                any = true;
            } else if (any) {
                break;
            }
        }
        if (any && v >= 0 && v <= 100) return v;
    }
    return -1;
}

// once a second while the panel is open
static void updateStatus() {
    long now = time(nullptr);
    if (now != g_clockAt) {
        g_clockAt = now;
        struct tm tmv;
        char b[16];
        if (localtime_r(&now, &tmv)) snprintf(b, sizeof b, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
        else snprintf(b, sizeof b, "--:--");
        Obj* t = (Obj*)g_timeText.get();
        if (alive(t)) setText(t, b);
    }
    if (!g_batLooked) {
        g_batLooked = true;
        Il2CppClass* si = findClass("UnityEngine", "SystemInfo");
        g_batLevelMethod = si ? findMethod(si, "get_batteryLevel", 0) : nullptr;
        if (!g_batLevelMethod) LOG("panel: battery level not available");
    }
    if (g_batAt >= 0 && now - g_batAt < 1) return;  // pick up the cached value about once a second
    g_batAt = now;
    float lv = -1.f;
    if (g_batLevelMethod) {
        float v = -1.f;
        if (invokeFloat(g_batLevelMethod, nullptr, &v) && v >= 0.f) lv = v > 1.f ? 1.f : v;
    }
    int pct = lv >= 0.f ? (int)(lv * 100.f + 0.5f) : -1;
#if defined(__ANDROID__)
    if (pct < 0) {
        batEnsureThread();  // registerReceiver is a blocking IPC: read it on the worker, not here
        pct = g_batAsync;
    }
#endif
    if (pct < 0) {
        pct = readBatteryPct();
        if (pct >= 0) {
            static bool logged = false;
            if (!logged) {
                logged = true;
                LOG("panel: battery via sysfs %d%%", pct);
            }
        }
    }
    if (pct != g_batPct) {
        g_batPct = pct;
        paintBattery();
    }
}

void sidebarStatusTick() { updateStatus(); }

static void openPanel(void*) {
    configLoad();
    setPalette();
    closePanel(nullptr);
    if (g_tab < 0 || g_tab > 3) g_tab = 0;
    Obj* root = overlayCanvas("PhilotModPanel", 32000);
    g_root.set(root);

    // backdrop, tap outside the card to close
    Obj* dim = image(root, "dim", SPR_SOLID, Color{0.02f, 0.02f, 0.03f, 0.f}, Vec2{0.5f, 0.5f}, Vec2{0, 0},
                     Vec2{100, 100}, 0, true);
    stretch(rt(dim), -20);
    onClick(gameObject(dim), nullptr, closePanel, nullptr);
    g_dim.set(dim);

    g_phone = isPhone();
    g_sideW = g_phone ? 132.f : 150.f;
    g_cardW = g_sideW + kCardW;
    g_cardH = g_phone ? kPhoneCardH : kTabletCardH;
    g_top = g_cardH / 2;
    Obj* card = newUI("card", root);
    place(card, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{g_cardW, g_cardH});
    g_card.set(card);
    g_cardGroup.set(addCanvasGroup(gameObject(card)));
    Obj* cg0 = (Obj*)g_cardGroup.get();
    if (alive(cg0)) setGroupAlpha(cg0, 0.f);
    image(card, "border", SPR_ROUND, rgb(C_LINE), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{g_cardW + 4, g_cardH + 4}, 26);
    image(card, "bg", SPR_ROUND, rgb(C_CARD), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{g_cardW, g_cardH}, 24, true);

    // the sidebar is fixed to the left edge for the card's whole height: a full-height rounded block
    // whose left corners follow the card, trimmed back to a straight edge on the right
    image(card, "sideBg", SPR_ROUND, rgb(C_SIDE), Vec2{0, 0.5f}, Vec2{(g_sideW + 24) / 2, 0},
          Vec2{g_sideW + 24, g_cardH}, 24);
    image(card, "sideTrim", SPR_SOLID, rgb(C_CARD), Vec2{0, 0.5f}, Vec2{g_sideW + 12, 0},
          Vec2{24, g_cardH});
    // status at the top, four icon tabs below it, the theme switch and version at the bottom
    const float tw = g_sideW - 24, sx = g_sideW / 2;
    sidebarStatus(card, sx);
    const char* const tabs[] = {T("辅助", "Assist"), T("杂项", "Misc"), T("个性", "Look"), T("关于", "About")};
    const float navH = g_phone ? 76.f : 92.f;
    for (int i = 0; i < 4; i++)
        navItem(card, i, sx, g_top - g_cardH * 0.208f - i * g_cardH * 0.119f, tw, navH, tabs[i]);
    image(card, "sideLine", SPR_SOLID, rgb(C_LINE), Vec2{0, 0.5f}, Vec2{g_sideW - 1, 0},
          Vec2{2, g_cardH});
    themeSwitch(card, sx, -g_top + g_cardH * 0.0915f);
    text(card, "v" PM_VERSION, 17, rgb(C_MUTED), MiddleCenter, false, Vec2{0, 0.5f}, Vec2{0.5f, 0.5f},
         Vec2{sx, -g_top + g_cardH * 0.025f}, Vec2{104, 24});
    paintNav();

    buildPage(false);
    // the opening fades the whole card in; the page itself starts settled (the slide is for tab changes)
    g_pageT = -1;
    g_pageAlpha = 1;
    Obj* pg = (Obj*)g_pageGroup.get();
    if (alive(pg)) setGroupAlpha(pg, 1);
    Obj* pr = (Obj*)g_pageRT.get();
    if (alive(pr)) setPos(rt(pr), Vec2{0, g_pageBaseY});
    g_oldT = -1;
    bool swap = g_themeSwap;
    g_themeSwap = false;
    g_openZoom = !swap;
    setScale(card, swap ? 1.f : 0.9f);
    g_openElapsed = 0;
    if (swap) {
        // the new panel sits fully opaque on top; the old theme's panel stays above it and fades out
        g_openT = -1;
        g_pageT = -1;
        g_pageAlpha = 1;
        Obj* cg = (Obj*)g_cardGroup.get();
        if (alive(cg)) setGroupAlpha(cg, 1.f);
        Obj* dim = (Obj*)g_dim.get();
        if (alive(dim)) setColor(dim, Color{0.02f, 0.02f, 0.03f, 0.447f});
        Obj* cgRoot = rootGroup(root);
        if (cgRoot) setGroupAlpha(cgRoot, 1.f);
        if (alive(root)) uiFadeInstant(root);
        Obj* oldRoot = (Obj*)g_swapRoot.get();
        if (alive(oldRoot)) {
            themeTweenStart(oldRoot, root, kSwapDur);  // the new tree's colours morph from the old palette in place
            destroy(gameObject(oldRoot));
        }
        g_swapRoot.clear();
    } else {
        g_openT = 0;
    }
}

// ---- staggered wave reveal (tab changes): each top-level block rises into place, top to bottom ----
static void clearWave() {
    for (int i = 0; i < g_waveN; i++) {
        g_wave[i].rt.clear();
        g_wave[i].cg.clear();
    }
    g_waveN = 0;
    g_waveT = -1;
    g_waveFrame = -1;
    g_waveMax = 0;
}

static void startWave(Obj* page) {
    clearWave();
    Obj* ptr = rt(page);
    if (!alive(ptr)) return;
    int n = childCount(ptr);
    if (n > 64) n = 64;
    if (n <= 0) return;
    struct Item { float top; Obj* t; };
    Item items[64];
    int m = 0;
    for (int i = 0; i < n; i++) {
        Obj* ch = childAt(ptr, i);
        if (!alive(ch)) continue;
        float mnx, mxx, mny, mxy;
        if (!worldBounds(ch, &mnx, &mxx, &mny, &mxy)) continue;
        items[m].top = mxy;  // screen top edge, so blocks order top-to-bottom whatever their anchors
        items[m].t = ch;
        m++;
    }
    // insertion sort, highest on screen first (no STL in this freestanding build)
    for (int i = 1; i < m; i++) {
        Item key = items[i];
        int j = i - 1;
        while (j >= 0 && items[j].top < key.top) {
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = key;
    }
    int slot = -1;
    float prevTop = 1e9f;
    for (int i = 0; i < m; i++) {
        // pieces of one heading share a y: group them so they move together, not one after another
        if (fabsf(items[i].top - prevTop) > 26.f) {
            slot++;
            prevTop = items[i].top;
        }
        int s = slot < 0 ? 0 : slot;
        if (s > kWaveSlots - 1) s = kWaveSlots - 1;  // very long pages: the tail arrives together
        RectInfo info;
        if (!rectInfo(items[i].t, &info)) continue;
        if (g_waveN >= 64) break;
        WaveBlock& b = g_wave[g_waveN++];
        b.rt.set(items[i].t);
        b.cg.set(addCanvasGroup(gameObject(items[i].t)));
        b.baseX = info.pos.x;
        b.baseY = info.pos.y;
        b.delay = kWaveLead + s * kWaveStep;
        if (alive((Obj*)b.cg.get())) setGroupAlpha((Obj*)b.cg.get(), 0.f);
        setPos(items[i].t, Vec2{b.baseX, b.baseY - kWaveShift});
        float end = b.delay + kWaveDur;
        if (end > g_waveMax) g_waveMax = end;
    }
    if (g_waveN <= 0) return;
    g_waveT = 0;
    g_waveFrame = frameCount();
}

static void waveTick(float dt) {
    if (g_waveT < 0) return;
    if (g_waveFrame >= 0 && frameCount() == g_waveFrame) return;  // skip the build frame
    g_waveFrame = -1;
    g_waveT += dt;
    for (int i = 0; i < g_waveN; i++) {
        WaveBlock& b = g_wave[i];
        Obj* r = (Obj*)b.rt.get();
        if (!alive(r)) continue;
        float local = (g_waveT - b.delay) / kWaveDur;
        if (local < 0) local = 0;
        if (local > 1) local = 1;
        float e = philot_motion::enter(local);
        Obj* cg = (Obj*)b.cg.get();
        if (alive(cg)) setGroupAlpha(cg, e);
        setPos(r, Vec2{b.baseX, b.baseY - kWaveShift * (1.f - e)});
    }
    if (g_waveT > g_waveMax) {
        for (int i = 0; i < g_waveN; i++) {
            Obj* cg = (Obj*)g_wave[i].cg.get();
            if (alive(cg)) setGroupAlpha(cg, 1.f);
        }
        g_waveT = -1;
    }
}

// driven by Setting.Update in the settings screen and by the per-frame callback elsewhere: once a frame
static int g_tickFrame = -1;
static void panelTick() {
    if (!g_root.h) return;
    int frame = frameCount();
    if (frame == g_tickFrame) return;
    g_tickFrame = frame;
    comboKbTick();
    Obj* root = (Obj*)g_root.get();
    if (!alive(root)) {  // scene changed under us
        closePanel(nullptr);
        return;
    }
    long now = time(nullptr);
    if (now != g_statusAt) {
        g_statusAt = now;
        updateStatus();
    }
    float dt = unscaledDt();
    if (dt > 0.05f) dt = 0.05f;  // a stalled frame must not make the page jump
    if (g_openT >= 0) {  // the card lands on the app's bouncy spring while it fades in (like ModalLayer)
        g_openElapsed += dt;
        float ps = g_openElapsed / 0.52f;
        if (ps > 1) ps = 1;
        Obj* card = (Obj*)g_card.get();
        if (alive(card) && g_openZoom)
            setScale(card, 0.9f + 0.1f * philot_motion::springBouncy(ps));
        Obj* cg = (Obj*)g_cardGroup.get();
        if (alive(cg)) {
            float pa = g_openElapsed / 0.18f;
            if (pa > 1) pa = 1;
            setGroupAlpha(cg, philot_motion::enter(pa));
        }
        float pd = g_openElapsed / 0.22f;
        if (pd > 1) pd = 1;
        Obj* dim = (Obj*)g_dim.get();
        if (alive(dim))
            setColor(dim, Color{0.02f, 0.02f, 0.03f, 0.447f * philot_motion::standard(pd)});
        if (g_openElapsed >= 0.52f) g_openT = -1;
    }
    themeTweenTick(dt);             // theme change: the new panel's palette morphs in place
    themeIconTick(g_themeIcon, dt);  // sun / moon morph and twinkling stars
    popTick(dt);                     // the dropdown's soft entrance and its switches
    waveTick(dt);  // a tab's blocks cascade in (skips the build frame, whose dt is the long build spike)
    navTick(dt);
    for (int i = 0; i < g_rowCount; i++) {
        ToggleRow& r = g_rows[i];
        float tx = target(r);
        if (tx != r.knobTo) {  // a switch flipped: start a fresh spring from where the thumb is now
            r.knobFrom = r.knobX;
            r.knobTo = tx;
            r.knobT = 0;
        }
        if (r.knobT < 1) {
            float dist = fabsf(tx - r.knobFrom) / 38.f;  // travel is -19..19
            float f = dist + 0.35f;
            if (f > 1.f) f = 1.f;
            float dur = 0.46f * f;
            if (dur < 0.20f) dur = 0.20f;
            r.knobT += dt / dur;
            if (r.knobT > 1) r.knobT = 1;
            float e = philot_motion::springBouncy(r.knobT);
            r.knobX = r.knobFrom + (tx - r.knobFrom) * e;
            paintRow(r, false);
        }
    }
    sliderTick();
    {
        Obj* page = (Obj*)g_pageRT.get();
        Obj* sr = (Obj*)g_scrollComp.get();
        if (alive(page) && alive(sr)) {
            static const MethodInfo* get = nullptr;
            static bool looked = false;
            if (!looked) {
                looked = true;
                Il2CppClass* c = findClass("UnityEngine.UI", "ScrollRect");
                if (c) get = findMethod(c, "get_verticalNormalizedPosition", 0);
            }
            float v = get ? callm<float>(get, sr) : 0.5f;
            float over = v > 1 ? v - 1 : v < 0 ? -v : 0;
            if (over > 0.12f) over = 0.12f;
            float sy = v > 1 ? 1 + over * 0.6f : v < 0 ? 1 - over * 0.6f : 1.f;
            setScale(page, sy);
        }
    }
}

static void panelFrame(void*) { panelTick(); }

void panelOpen() {
    onEveryFrame(panelFrame);
    openPanel(nullptr);
    LOG("panel opened");
}

// The "Philot 小助手" entry inside the game's own settings list.
static void addEntry(Obj* setting) {
    Obj* mgr = fld<Obj*>(setting, P.settingItemsManager);
    if (!mgr) return;
    Obj* title = il2cpp_object_new(P.MLTS);
    callm<void>(P.mltsCtor, title);
    callm<void>(P.mltsSet, title, str(T("Philot设置", "Philot Settings")));
    Obj* action = makeUnityAction(openPanel, nullptr);
    if (!action) return;
    Obj* listeners = action;
    if (P.listenersIsArray) {
        Il2CppArray* arr = newArray(P.UnityAction, 1);
        arrayData(arr)[0] = action;
        listeners = (Obj*)arr;
    }
    callm<Obj*>(P.addButton, mgr, title, listeners);
    if (P.refreshItems) callm<void>(P.refreshItems, mgr);
    LOG("settings entry added");
}

static void hk_Setting_Start(Obj* self, const MethodInfo* m) {
    if (orig_Setting_Start) orig_Setting_Start(self, m);
    configLoad();
    if (P.addButton && P.MLTS && P.mltsCtor && P.mltsSet && P.settingItemsManager >= 0) addEntry(self);
    skinSettingStart(self);  // the delay preview's note, click effect and hit sound in the skin
}

static void hk_Setting_Update(Obj* self, const MethodInfo* m) {
    if (orig_Setting_Update) orig_Setting_Update(self, m);
    panelTick();
}

bool panelInstall() {
    Il2CppClass* Setting = findClass("", "Setting");
    if (!Setting) return false;
    Il2CppClass* SIM = findClass("", "SettingItemsManager");
    P.MLTS = findClass("Phigros2.Utils.MultiLanguageText", "MultiLanguageTextString");
    P.UnityAction = findClass("UnityEngine.Events", "UnityAction");
    P.settingItemsManager = fieldOffset(Setting, "settingItemsManager");
    P.addButton = SIM ? findMethod(SIM, "AddButton", 2) : nullptr;
    P.refreshItems = SIM ? findMethod(SIM, "RefreshItems", 0) : nullptr;
    P.mltsCtor = P.MLTS ? findMethod(P.MLTS, ".ctor", 0) : nullptr;
    P.mltsSet = P.MLTS ? findMethod(P.MLTS, "set_NewString", 1) : nullptr;
    if (P.addButton && P.mltsCtor && P.mltsSet && P.settingItemsManager >= 0)
        P.listenersIsArray = il2cpp_type_get_type(il2cpp_method_get_param(P.addButton, 1)) == IL2CPP_TYPE_SZARRAY;
    if (SIM) {  // what the manager offers (the arrow may be one flag on another overload)
        void* it = nullptr;
        int seen = 0;
        while (const MethodInfo* am = il2cpp_class_get_methods(SIM, &it)) {
            if (!am || strcmp(il2cpp_method_get_name(am), "AddButton") != 0) continue;
            uint32_t n = il2cpp_method_get_param_count(am);
            char sig[80] = {0};
            for (uint32_t i = 0; i < n && i < 3; i++) {
                const Il2CppType* pt = il2cpp_method_get_param(am, i);
                Il2CppClass* pc = pt ? il2cpp_class_from_type(pt) : nullptr;
                if (i) strncat(sig, ",", sizeof sig - strlen(sig) - 1);
                strncat(sig, pc ? il2cpp_class_get_name(pc) : "?", sizeof sig - strlen(sig) - 1);
            }
            const Il2CppType* rt = il2cpp_method_get_return_type ? il2cpp_method_get_return_type(am) : nullptr;
            Il2CppClass* rc = rt ? il2cpp_class_from_type(rt) : nullptr;
            LOG("setting: AddButton/%u (%s) -> %s", n, sig, !rt ? "?" : rc ? il2cpp_class_get_name(rc) : "void");
            seen++;
        }
        LOG("setting: AddButton overloads: %d", seen);
    }

    const MethodInfo* start = findMethod(Setting, "Start", 0);
    const MethodInfo* update = findMethod(Setting, "Update", 0);
    if (start) {
        orig_Setting_Start = (VoidFn)hookMethod(start, (void*)hk_Setting_Start);
        if (orig_Setting_Start) LOG("settings hooks installed (entry + skin preview)");
    }
    if (update) orig_Setting_Update = (VoidFn)hookMethod(update, (void*)hk_Setting_Update);
    return start && update;
}
