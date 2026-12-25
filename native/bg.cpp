#include "mod.h"
#include <stdio.h>
#include <string.h>

using namespace il2cpp;
using namespace unity;

static struct {
    Il2CppClass *SS, *CS, *TG;  // SongSelector, ChapterSelector, TriGridControl
    int fNormal, fSpecial;  // SongSelector.normalTriGrid / specialTriGrid (Image)
    int fChapterPanel;  // ChapterSelector.chapterPanel (RectTransform)
    Il2CppClass* GO;  // UnityEngine.GameObject
    const MethodInfo* findObjs;  // Object.FindObjectsOfType(Type)
    Handle normalImg, specialImg;
    Handle tg[4];  // TriGridControl instances (the tri-grid behind the title / chapter select)
    int tgPage[4];  // 0 title, 1 chapter, 2 song
    int tgDelay[4];  // frames to let the grid finish building before hiding
    bool tgHidden[4];
    int tgN;
    Il2CppClass *TF, *Rend;  // TriFrameCutOutBehavior, UnityEngine.Renderer
    Il2CppClass *Image, *RawImage, *MeshRend;  // component probes for the per-page dump
    const MethodInfo *getShared, *getShader, *shaderName, *getImgMat, *getSprite, *spriteName;  // material/shader probes
    int fImage, fBlackMask;  // image / blackMaskImage (Image)
    Il2CppClass* CI;  // CutInAnimation (the title cut-in: its triFrame is the glow line)
    int fCiTri;  // triFrame (Image)
    int fCiFront;  // frontMask (GameObject)
    int fCiBg;  // backGroundImage (SpriteRenderer: the main title background)
    int fCiEsc, fCiBlur, fCiVig;  // escSettings / dualKawaseBlurSettings / simpleVignette (PostEffectSettings)
    int fPeEnabled;  // PostEffectSettings.enabled
    Handle ci;  // the cached CutInAnimation instance
    const MethodInfo* stopAll;  // MonoBehaviour.StopAllCoroutines
    Handle tf[4];
    int tfPage[4];
    int tfN;
} B;

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_SS_Update;
typedef Obj* (*ObjFn)(Obj*, const MethodInfo*);
static ObjFn orig_TG_Start;
static VoidFn orig_TF_Start;
static VoidFn orig_CI_Start;

static void tfShow();
static void ciTick();

static void logTree(const char* tag, Obj* self, int page) {
    Obj* go = gameObject(self);
    char nm[64] = {0};
    objName(go, nm, sizeof nm);
    Obj* tr = goTransform(go);
    Obj* par = alive(tr) ? parentOf(tr) : nullptr;
    char pn[64] = "-";
    if (alive(par)) objName(gameObject(par), pn, sizeof pn);
    int cc = alive(tr) ? childCount(tr) : 0;
    char kids[256] = "";
    for (int i = 0; i < cc && i < 8; i++) {
        Obj* c = childAt(tr, i);
        char cn[40] = "?";
        if (alive(c)) objName(gameObject(c), cn, sizeof cn);
        if (kids[0]) strncat(kids, ",", sizeof kids - strlen(kids) - 1);
        strncat(kids, cn, sizeof kids - strlen(kids) - 1);
    }
    int sc = alive(par) ? childCount(par) : 0;
    char sibs[256] = "";
    for (int i = 0; i < sc && i < 12; i++) {
        Obj* c = childAt(par, i);
        if (c == tr) continue;
        char cn[40] = "?";
        if (alive(c)) objName(gameObject(c), cn, sizeof cn);
        if (sibs[0]) strncat(sibs, ",", sizeof sibs - strlen(sibs) - 1);
        strncat(sibs, cn, sizeof sibs - strlen(sibs) - 1);
    }
    LOG("bg: %s page %d '%s' parent '%s' kids %d [%s] sibs [%s]", tag, page, nm, pn, cc, kids, sibs);
}

static void songGridShow() {
    Obj* a = (Obj*)B.normalImg.get();
    Obj* b = (Obj*)B.specialImg.get();
    if (alive(a)) setEnabled(a, !g_cfg.noBgSong);
    if (alive(b)) setEnabled(b, !g_cfg.noBgSong);
}

static void hk_SS_Update(Obj* self, const MethodInfo* m) {
    orig_SS_Update(self, m);
    Obj* a = B.fNormal >= 0 ? fld<Obj*>(self, B.fNormal) : nullptr;
    Obj* b = B.fSpecial >= 0 ? fld<Obj*>(self, B.fSpecial) : nullptr;
    if (alive(a)) B.normalImg.set(a);
    if (alive(b)) B.specialImg.set(b);
    if (!g_cfg.noBgSong) return;
    if (alive(a)) setEnabled(a, false);  // the glowing grid behind the song list
    if (alive(b)) setEnabled(b, false);
}

// TriGridControl: the tri-grid behind the title and chapter select. It builds the grid from a coroutine
// (IEnumerator Start), so the page it belongs to is tagged from whichever selector is present at Start.
static bool tgHide(int page) {
    return page == 1 ? g_cfg.noBgChapter : page == 2 ? g_cfg.noBgSong : g_cfg.noBgTitle;
}

static int g_page = 0;  // 0 title, 1 chapter, 2 song
static int g_ciAt = -1;  // frame the title cut-in started: scan page 0 for a while so its glow line is cached
static bool g_ciStarted = false;  // only a CutInAnimation whose Start ran has live PostEffect assets to touch
static int g_pageTimer = 0;

static int detectPage() {
    Obj* cs = B.CS ? findObjectOfType(B.CS) : nullptr;
    Obj* ss = B.SS ? findObjectOfType(B.SS) : nullptr;
    bool c = cs && alive(cs), s = ss && alive(ss);
    if (c) {
        Obj* panel = B.fChapterPanel >= 0 ? fld<Obj*>(cs, B.fChapterPanel) : nullptr;
        bool pactive = panel && activeInHierarchy(gameObject(panel));
        if (s) return pactive ? 1 : 2;
        return 1;
    }
    if (s) return 2;
    return 0;
}

static bool anyMenu() {
    for (int i = 0; i < B.tgN; i++)
        if (alive((Obj*)B.tg[i].get())) return true;
    for (int i = 0; i < B.tfN; i++)
        if (alive((Obj*)B.tf[i].get())) return true;
    return false;
}

// A menu (title / chapter / song select) vs a chart, a result or the collection: only menus need scanning.
// In a chart none of the tri-grid pieces are alive, and FindObjectsOfType over the judge lines freezes for seconds.
static bool menuPage() {
    return g_page != 0 || anyMenu() || alive((Obj*)B.ci.get());
}

struct NamedGrid {
    Handle go;
    Handle img;
    int page;
    int shown;
};
static NamedGrid g_named[16];
static int g_namedN = 0;

static Obj* firstImage(Obj* g) {
    if (!B.Image) return nullptr;
    Il2CppArray* a = componentsInChildren(g, B.Image);
    for (uintptr_t i = 0; a && i < a->max_length; i++) {
        Obj* im = (Obj*)arrayData(a)[i];
        if (alive(im)) return im;
    }
    return nullptr;
}

// Turn every drawable in the subtree on/off without deactivating the GameObject: the TriGridControl builds
// its grid from a coroutine, and SetActive(false) stops that coroutine (which broke the song select).
static void setSubtreeVisible(Obj* g, bool on) {
    if (!alive(g)) return;
    if (B.Rend) {
        Il2CppArray* a = componentsInChildren(g, B.Rend);
        for (uintptr_t i = 0; a && i < a->max_length; i++) {
            Obj* r = (Obj*)arrayData(a)[i];
            if (alive(r)) setEnabled(r, on);
        }
    }
    if (B.Image) {
        Il2CppArray* a = componentsInChildren(g, B.Image);
        for (uintptr_t i = 0; a && i < a->max_length; i++) {
            Obj* r = (Obj*)arrayData(a)[i];
            if (alive(r)) setEnabled(r, on);
        }
    }
    if (B.RawImage) {
        Il2CppArray* a = componentsInChildren(g, B.RawImage);
        for (uintptr_t i = 0; a && i < a->max_length; i++) {
            Obj* r = (Obj*)arrayData(a)[i];
            if (alive(r)) setEnabled(r, on);
        }
    }
}

static bool cacheNamed(Obj* g, int page) {
    for (int k = 0; k < g_namedN; k++)
        if ((Obj*)g_named[k].go.get() == g) return false;
    int slot = -1;
    for (int k = 0; k < g_namedN; k++)
        if (!alive((Obj*)g_named[k].go.get())) {
            slot = k;
            break;
        }
    if (slot < 0 && g_namedN < 16) slot = g_namedN++;
    if (slot < 0) return false;
    g_named[slot].go.set(g);
    Obj* im = firstImage(g);
    if (alive(im)) g_named[slot].img.set(im);
    else g_named[slot].img.clear();
    g_named[slot].page = page;
    g_named[slot].shown = -1;
    return true;
}

// Disable the TriGrid image itself (like the song-select grid): SetActive alone does not stop the
// Hidden/TriFrame glow, but disabling the Image component does.
static void namedShow() {
    int p = g_page;
    bool hide = tgHide(p);
    for (int i = 0; i < g_namedN; i++) {
        Obj* g = (Obj*)g_named[i].go.get();
        if (!alive(g)) {
            g_named[i].shown = -1;
            continue;
        }
        int want;
        if (hide) want = 0;
        else if (g_named[i].page == p) want = 1;
        else continue;
        setActive(g, want != 0);
        Obj* im = (Obj*)g_named[i].img.get();
        if (alive(im)) setEnabled(im, want != 0);
        if (g_named[i].shown != want) {
            g_named[i].shown = want;
            char nm[64] = {0};
            objName(g, nm, sizeof nm);
            LOG("bg: named '%s' page %d -> %s img %d", nm, p, want ? "show" : "hide", alive(im) ? 1 : 0);
        }
    }
}

static void dumpObj(Obj* g, int page) {
    char nm[64] = {0};
    objName(g, nm, sizeof nm);
    Obj* tr = goTransform(g);
    Obj* par = alive(tr) ? parentOf(tr) : nullptr;
    char pn[64] = "-";
    if (alive(par)) objName(gameObject(par), pn, sizeof pn);
    int cc = alive(tr) ? childCount(tr) : 0;
    int nr = 0, ni = 0, nraw = 0, nme = 0;
    if (B.Rend) { Il2CppArray* a = componentsInChildren(g, B.Rend); nr = a ? (int)a->max_length : 0; }
    if (B.Image) { Il2CppArray* a = componentsInChildren(g, B.Image); ni = a ? (int)a->max_length : 0; }
    if (B.RawImage) { Il2CppArray* a = componentsInChildren(g, B.RawImage); nraw = a ? (int)a->max_length : 0; }
    if (B.MeshRend) { Il2CppArray* a = componentsInChildren(g, B.MeshRend); nme = a ? (int)a->max_length : 0; }
    LOG("bg: obj '%s' page %d self=%d hier=%d kids=%d parent='%s' rend=%d img=%d raw=%d mesh=%d", nm, page,
        activeSelf(g) ? 1 : 0, activeInHierarchy(g) ? 1 : 0, cc, pn, nr, ni, nraw, nme);
}

static Handle g_dumped[64];
static int g_dumpedN = 0;
static bool dumpOnce(Obj* g) {
    for (int i = 0; i < g_dumpedN; i++)
        if ((Obj*)g_dumped[i].get() == g) return false;
    int slot = -1;
    for (int i = 0; i < g_dumpedN; i++)
        if (!alive((Obj*)g_dumped[i].get())) {
            slot = i;
            break;
        }
    if (slot < 0 && g_dumpedN < 64) slot = g_dumpedN++;
    if (slot < 0) return false;
    g_dumped[slot].set(g);
    return true;
}

static void dumpRenderers(Obj* go, int page) {
    if (!B.Rend || !B.getShared) return;
    Il2CppArray* rs = componentsInChildren(go, B.Rend);
    for (uintptr_t i = 0; rs && i < rs->max_length; i++) {
        Obj* r = (Obj*)arrayData(rs)[i];
        if (!alive(r)) continue;
        char rn[48] = {0};
        objName(gameObject(r), rn, sizeof rn);
        const char* cls = il2cpp_class_get_name(il2cpp_object_get_class(r));
        char sh[48] = "-";
        Obj* mat = callm<Obj*>(B.getShared, r);
        if (alive(mat) && B.getShader) {
            Obj* shd = callm<Obj*>(B.getShader, mat);
            if (alive(shd) && B.shaderName) utf8(callm<Il2CppString*>(B.shaderName, shd), sh, sizeof sh);
        }
        LOG("bg: rend '%s' page %d cls=%s shader='%s'", rn, page, cls, sh);
    }
}

static void dumpImages(Obj* go, int page) {
    if (!B.Image) return;
    Il2CppArray* rs = componentsInChildren(go, B.Image);
    for (uintptr_t i = 0; rs && i < rs->max_length; i++) {
        Obj* im = (Obj*)arrayData(rs)[i];
        if (!alive(im)) continue;
        char rn[48] = {0};
        objName(gameObject(im), rn, sizeof rn);
        char sp[48] = "-";
        if (B.getSprite) {
            Obj* s = callm<Obj*>(B.getSprite, im);
            if (alive(s) && B.spriteName) utf8(callm<Il2CppString*>(B.spriteName, s), sp, sizeof sp);
        }
        char sh[48] = "-";
        if (B.getImgMat) {
            Obj* mat = callm<Obj*>(B.getImgMat, im);
            if (alive(mat) && B.getShader) {
                Obj* shd = callm<Obj*>(B.getShader, mat);
                if (alive(shd) && B.shaderName) utf8(callm<Il2CppString*>(B.shaderName, shd), sh, sizeof sh);
            }
        }
        LOG("bg: img '%s' page %d sprite='%s' shader='%s'", rn, page, sp, sh);
    }
}

static void scanPage(int page, bool listNames) {
    if (!B.findObjs || !B.GO) {
        if (listNames) LOG("bg: page %d (FindObjectsOfType missing)", page);
        return;
    }
    Il2CppArray* arr = callm<Il2CppArray*>(B.findObjs, typeObject(B.GO));
    int n = arr ? (int)arr->max_length : 0;
    char buf[900] = "";
    for (int i = 0; i < n; i++) {
        Obj* g = (Obj*)arrayData(arr)[i];
        if (!g || !alive(g)) continue;
        char nm[64] = {0};
        objName(g, nm, sizeof nm);
        bool hit = strstr(nm, "Tri") || strstr(nm, "Grid") || strstr(nm, "Glow") ||
                   strstr(nm, "Cut") || strstr(nm, "Line") || strstr(nm, "Ray") ||
                   strstr(nm, "Bg") || strstr(nm, "Back") || strstr(nm, "Mesh");
        if (hit && strlen(buf) + strlen(nm) + 2 < sizeof buf) {
            if (buf[0]) strncat(buf, ",", sizeof buf - strlen(buf) - 1);
            strncat(buf, nm, sizeof buf - strlen(buf) - 1);
        }
        if (strstr(nm, "TriGrid") || strstr(nm, "TriFrame")) {
            if (cacheNamed(g, page)) LOG("bg: cache '%s' page %d", nm, page);
        }
        if (page <= 1 && hit && !strstr(nm, "BackgroundImage") && dumpOnce(g)) {
            dumpObj(g, page);
            dumpRenderers(g, page);
            dumpImages(g, page);
        }
    }
    if (listNames) LOG("bg: page %d names [%s]", page, buf);
}

static int g_settle = 0;  // extra scans right after a page change, so a grid built a few frames late is still caught
static void pageTick() {
    if (--g_pageTimer > 0) return;
    g_pageTimer = 15;
    int p = detectPage();
    bool changed = p != g_page;
    if (changed) {
        g_page = p;
        g_settle = 6;
        LOG("bg: page %d", g_page);
    }
    // Never scan during a chart: FindObjectsOfType + the object dumps over the judge-line clones cost seconds
    // (the 3-8 s freeze in the logs).
    if (!menuPage()) {
        g_settle = 0;
        g_ciAt = -1;
        return;
    }
    bool burst = g_page == 0 && g_ciAt >= 0 && frameCount() - g_ciAt < 120;
    if (changed || g_settle > 0 || burst) {  // full scans only around a page change: FindObjectsOfType is costly
        if (g_settle > 0) g_settle--;
        scanPage(g_page, changed);
    }
    // The title tri-grid is built in pieces (TriGridCanvas / TriGridRoot / TriGrid) and some parts appear after
    // the cut-in started; keep rescanning so the late ones are cached and hidden too.
    if (g_page == 0 && g_cfg.noBgTitle && alive((Obj*)B.ci.get())) scanPage(0, false);
}

static void tgShow(bool respectDelay) {
    for (int i = 0; i < B.tgN; i++) {
        Obj* tg = (Obj*)B.tg[i].get();
        if (!alive(tg)) continue;
        bool hide = tgHide(g_page);
        bool wait = hide && respectDelay && B.tgDelay[i] > 0;
        if (wait) {
            B.tgDelay[i]--;
            continue;
        }
        // Never SetActive the control: its Start coroutine builds the grid, and stopping it left the song
        // select half built. Mute the drawables instead, every frame while hidden so late children go too.
        if (hide) {
            setSubtreeVisible(gameObject(tg), false);
        } else if (B.tgHidden[i]) {
            setSubtreeVisible(gameObject(tg), true);
        }
        B.tgHidden[i] = hide;
    }
}

static bool registerTg(Obj* tg, int page) {
    for (int i = 0; i < B.tgN; i++)
        if ((Obj*)B.tg[i].get() == tg) return false;
    int slot = -1;
    for (int i = 0; i < B.tgN; i++)
        if (!alive((Obj*)B.tg[i].get())) {
            slot = i;
            break;
        }
    if (slot < 0 && B.tgN < 4) slot = B.tgN++;
    if (slot < 0) return false;
    B.tg[slot].set(tg);
    B.tgPage[slot] = page;
    B.tgDelay[slot] = 0;
    return true;
}

static bool registerTf(Obj* tf, int page) {
    for (int i = 0; i < B.tfN; i++)
        if ((Obj*)B.tf[i].get() == tf) return false;
    int slot = -1;
    for (int i = 0; i < B.tfN; i++)
        if (!alive((Obj*)B.tf[i].get())) {
            slot = i;
            break;
        }
    if (slot < 0 && B.tfN < 4) slot = B.tfN++;
    if (slot < 0) return false;
    B.tf[slot].set(tf);
    B.tfPage[slot] = page;
    return true;
}

// CutInAnimation (namespace SplashScene3) draws the title's tri-frame line and ramps exposure/blur: a flash
// then a breathing loop. While the title glow is off, disable the line and stop the component.
static void ciShow(int page) {
    if (!B.CI || !B.findObjs) return;
    bool hide = page == 0 && g_cfg.noBgTitle;
    Il2CppArray* arr = callm<Il2CppArray*>(B.findObjs, typeObject(B.CI));
    for (uintptr_t i = 0; arr && i < arr->max_length; i++) {
        Obj* ci = (Obj*)arrayData(arr)[i];
        if (!alive(ci)) continue;
        Obj* tri = B.fCiTri >= 0 ? fld<Obj*>(ci, B.fCiTri) : nullptr;
        if (alive(tri)) setEnabled(tri, !hide);
        B.ci.set(ci);
    }
}

// The title / chapter tri-grid already started before our hooks were installed, so Start never fires for it.
// Poll the active instance each tick so it is picked up and handled like the song-select one.
static int g_pollTimer = 0;
static int g_pollBudget = 60;  // FindObjectOfType scans every object: poll only while a pre-hook instance may exist
static void pollCurrent() {
    int page = detectPage();
    if (B.TG) {
        Obj* tg = findObjectOfType(B.TG);
        if (alive(tg) && registerTg(tg, page)) {
            char nm[64] = {0};
            objName(gameObject(tg), nm, sizeof nm);
            LOG("bg: poll TG page %d '%s'", page, nm);
        }
    }
    if (B.TF) {
        Obj* tf = findObjectOfType(B.TF);
        if (alive(tf) && registerTf(tf, page)) LOG("bg: poll TF page %d", page);
    }
    // CutInAnimation draws the title's tri-frame glow line itself; hide its Image while the title glow is off.
    ciShow(page);
}

static void tgTick(void*) {
    if (!g_cfg.loaded) {  // load settings on the first main-thread frame, before any menu is shown
        configLoad();
        LOG("bg: cfg loaded song %d chapter %d title %d", g_cfg.noBgSong, g_cfg.noBgChapter, g_cfg.noBgTitle);
    }
    pageTick();
    tgShow(true);
    tfShow();
    namedShow();
    ciTick();
    if (g_pollBudget > 0 && --g_pollTimer <= 0) {
        g_pollTimer = 10;
        g_pollBudget--;
        pollCurrent();
    }
}

static Obj* hk_TG_Start(Obj* self, const MethodInfo* m) {
    Obj* ret = orig_TG_Start(self, m);
    int page = 0;  // title
    Obj* cs = B.CS ? findObjectOfType(B.CS) : nullptr;
    Obj* ss = B.SS ? findObjectOfType(B.SS) : nullptr;
    if (cs && alive(cs)) page = 1;
    else if (ss && alive(ss)) page = 2;
    int slot = -1;
    for (int i = 0; i < B.tgN; i++)
        if (!alive((Obj*)B.tg[i].get())) {
            slot = i;
            break;
        }
    if (slot < 0 && B.tgN < 4) slot = B.tgN++;
    if (slot >= 0) {
        B.tg[slot].set(self);
        B.tgPage[slot] = page;
        B.tgDelay[slot] = 30;  // let the coroutine build the grid first, then hide it
    }
    g_page = page;
    logTree("TriGridControl", self, page);
    return ret;
}

// TriFrameCutOutBehavior draws the tri-grid image (with _GridBrightness / _GlowBrightness) itself.
static void tfShow() {
    for (int i = 0; i < B.tfN; i++) {
        Obj* tf = (Obj*)B.tf[i].get();
        if (!alive(tf)) continue;
        bool hide = tgHide(g_page);
        Obj* img = B.fImage >= 0 ? fld<Obj*>(tf, B.fImage) : nullptr;
        Obj* mask = B.fBlackMask >= 0 ? fld<Obj*>(tf, B.fBlackMask) : nullptr;
        if (alive(img)) setEnabled(img, !hide);
        if (alive(mask)) setEnabled(mask, !hide);
    }
}

static void hk_TF_Start(Obj* self, const MethodInfo* m) {
    orig_TF_Start(self, m);
    int page = 0;  // title
    Obj* cs = B.CS ? findObjectOfType(B.CS) : nullptr;
    Obj* ss = B.SS ? findObjectOfType(B.SS) : nullptr;
    if (cs && alive(cs)) page = 1;
    else if (ss && alive(ss)) page = 2;
    int slot = -1;
    for (int i = 0; i < B.tfN; i++)
        if (!alive((Obj*)B.tf[i].get())) {
            slot = i;
            break;
        }
    if (slot < 0 && B.tfN < 4) slot = B.tfN++;
    if (slot >= 0) {
        B.tf[slot].set(self);
        B.tfPage[slot] = page;
    }
    g_page = page;
    char nm[96] = {0};
    objName(gameObject(self), nm, (int)sizeof nm);
    LOG("bg: TriFrameCutOut page %d obj '%s' img %d mask %d", page, nm,
        B.fImage >= 0 ? (alive(fld<Obj*>(self, B.fImage)) ? 1 : 0) : -1,
        B.fBlackMask >= 0 ? (alive(fld<Obj*>(self, B.fBlackMask)) ? 1 : 0) : -1);
    logTree("TriFrameCutOut", self, page);
    tfShow();
}

// The title cut-in runs a splash coroutine that must be allowed to finish (it unblocks input by disabling
// frontMask), so we never stop it; instead ciTick mutes its render passes every frame while the title is up.
static void hk_CI_Start(Obj* self, const MethodInfo* m) {
    orig_CI_Start(self, m);
    B.ci.set(self);  // the title cut-in is recreated when coming back from a level: cache it here, no polling
    g_ciStarted = true;  // Start has run, so simpleVignette/esc/blur assets are assigned and safe to touch
    if (g_cfg.loaded && g_cfg.noBgTitle) {
        g_ciAt = frameCount();
        Obj* tri = B.fCiTri >= 0 ? fld<Obj*>(self, B.fCiTri) : nullptr;
        Obj* fm = B.fCiFront >= 0 ? fld<Obj*>(self, B.fCiFront) : nullptr;
        Obj* bg = B.fCiBg >= 0 ? fld<Obj*>(self, B.fCiBg) : nullptr;
        char tn[64] = "-", fn[64] = "-", bn[64] = "-";
        if (alive(tri)) objName(gameObject(tri), tn, sizeof tn);
        if (alive(fm)) objName(fm, fn, sizeof fn);
        if (alive(bg)) objName(gameObject(bg), bn, sizeof bn);
        LOG("bg: CutInAnimation.Start (title glow off) tri '%s' front '%s' bg '%s'", tn, fn, bn);
    }
}

// The splash coroutine writes exposure/blur every frame; our per-frame tick runs after it and turns those
// effects off, so the flash and breathing never reach the screen while the animation still cleans up normally.
static int g_ciPoll = 0;
static void ciTick() {
    if (!B.CI || !B.findObjs || !g_cfg.loaded) return;
    bool hide = g_page == 0 && g_cfg.noBgTitle;
    Obj* ci = (Obj*)B.ci.get();
    if (!alive(ci)) {
        B.ci.clear();
        g_ciStarted = false;
        if (g_page == 0 && !anyMenu()) return;  // chart / result: no cut-in here, never scan there
        if (--g_ciPoll > 0) return;  // FindObjectsOfType is costly: retry the lookup at most every 20 frames
        g_ciPoll = 20;
        Il2CppArray* arr = callm<Il2CppArray*>(B.findObjs, typeObject(B.CI));
        for (uintptr_t i = 0; arr && i < arr->max_length; i++) {
            Obj* c = (Obj*)arrayData(arr)[i];
            if (alive(c)) { ci = c; B.ci.set(c); break; }
        }
    }
    if (!alive(ci)) return;
    Obj* tri = B.fCiTri >= 0 ? fld<Obj*>(ci, B.fCiTri) : nullptr;
    if (alive(tri)) {
        setEnabled(tri, !hide);
        Obj* tg = gameObject(tri);
        if (alive(tg)) setActive(tg, !hide);  // the glow line may hang children off triFrame
    }
    if (hide) {  // frontMask is the input-blocking bar; only ever turn it off, never back on
        Obj* fm = B.fCiFront >= 0 ? fld<Obj*>(ci, B.fCiFront) : nullptr;
        if (alive(fm)) setActive(fm, false);
    }
    Obj* esc = B.fCiEsc >= 0 ? fld<Obj*>(ci, B.fCiEsc) : nullptr;
    if (alive(esc) && B.fPeEnabled >= 0) *(bool*)((char*)esc + B.fPeEnabled) = !hide;
    Obj* blur = B.fCiBlur >= 0 ? fld<Obj*>(ci, B.fCiBlur) : nullptr;
    if (alive(blur) && B.fPeEnabled >= 0) *(bool*)((char*)blur + B.fPeEnabled) = !hide;
    // SimpleVignette draws the faint horizontal scan lines over the whole title (its shader has a _LineOpacity
    // term); turning it off with the rest of the glow removes the "small horizontal bars". Only touch it once the
    // cut-in's Start has run, so we never poke a half-loaded / already-unloaded PostEffect asset during a scene load.
    if (g_ciStarted) {
        Obj* vig = B.fCiVig >= 0 ? fld<Obj*>(ci, B.fCiVig) : nullptr;
        if (alive(vig) && B.fPeEnabled >= 0) *(bool*)((char*)vig + B.fPeEnabled) = !hide;
    }
}

void bgFxApply() {
    songGridShow();
    tgShow(false);
    tfShow();
    ciShow(g_page);
}

bool bgFxInstall() {
    B.SS = findClass("", "SongSelector");
    const MethodInfo* ssUpd = B.SS ? findMethod(B.SS, "Update", 0) : nullptr;
    B.fNormal = B.SS ? fieldOffset(B.SS, "normalTriGrid") : -1;
    B.fSpecial = B.SS ? fieldOffset(B.SS, "specialTriGrid") : -1;
    if (ssUpd) orig_SS_Update = (VoidFn)hookMethod(ssUpd, (void*)hk_SS_Update);
    B.CS = findClass("", "ChapterSelector");
    B.fChapterPanel = B.CS ? fieldOffset(B.CS, "chapterPanel") : -1;
    B.TG = findClass("", "TriGridControl");
    const MethodInfo* tgStart = B.TG ? findMethod(B.TG, "Start", 0) : nullptr;
    if (tgStart) orig_TG_Start = (ObjFn)hookMethod(tgStart, (void*)hk_TG_Start);
    B.TF = findClass("", "TriFrameCutOutBehavior");
    B.Rend = findClass("UnityEngine", "Renderer");
    B.Image = findClass("UnityEngine.UI", "Image");
    B.RawImage = findClass("UnityEngine.UI", "RawImage");
    B.MeshRend = findClass("UnityEngine", "MeshRenderer");
    B.GO = findClass("UnityEngine", "GameObject");
    Il2CppClass* ObjC = findClass("UnityEngine", "Object");
    B.findObjs = ObjC ? findMethod(ObjC, "FindObjectsOfType", 1) : nullptr;
    Il2CppClass* MB = findClass("UnityEngine", "MonoBehaviour");
    B.stopAll = MB ? findMethod(MB, "StopAllCoroutines", 0) : nullptr;
    B.getShared = B.Rend ? findMethod(B.Rend, "get_sharedMaterial", 0) : nullptr;
    Il2CppClass* Mat = findClass("UnityEngine", "Material");
    Il2CppClass* Shd = findClass("UnityEngine", "Shader");
    Il2CppClass* Spr = findClass("UnityEngine", "Sprite");
    B.getShader = Mat ? findMethod(Mat, "get_shader", 0) : nullptr;
    B.shaderName = Shd ? findMethod(Shd, "get_name", 0) : nullptr;
    B.getImgMat = B.Image ? findMethod(B.Image, "get_material", 0) : nullptr;
    B.getSprite = B.Image ? findMethod(B.Image, "get_sprite", 0) : nullptr;
    B.spriteName = Spr ? findMethod(Spr, "get_name", 0) : nullptr;
    LOG("bg: build names6+cfg (GO %d, FOT %d)", B.GO ? 1 : 0, B.findObjs ? 1 : 0);
    B.fImage = B.TF ? fieldOffset(B.TF, "image") : -1;
    B.fBlackMask = B.TF ? fieldOffset(B.TF, "blackMaskImage") : -1;
    B.CI = findClass("SplashScene3", "CutInAnimation");
    B.fCiTri = B.CI ? fieldOffset(B.CI, "triFrame") : -1;
    const MethodInfo* ciStart = B.CI ? findMethod(B.CI, "Start", 0) : nullptr;
    if (ciStart) orig_CI_Start = (VoidFn)hookMethod(ciStart, (void*)hk_CI_Start);
    B.fCiFront = B.CI ? fieldOffset(B.CI, "frontMask") : -1;
    B.fCiBg = B.CI ? fieldOffset(B.CI, "backGroundImage") : -1;
    B.fCiVig = B.CI ? fieldOffset(B.CI, "simpleVignette") : -1;
    B.fCiEsc = B.CI ? fieldOffset(B.CI, "escSettings") : -1;
    B.fCiBlur = B.CI ? fieldOffset(B.CI, "dualKawaseBlurSettings") : -1;
    Il2CppClass* PE = findClass("", "PostEffectSettings");
    B.fPeEnabled = PE ? fieldOffset(PE, "enabled") : -1;
    LOG("bg: CutInAnimation %d (triFrame %d, Start %d, esc %d blur %d en %d)", B.CI ? 1 : 0, B.fCiTri,
        ciStart ? 1 : 0, B.fCiEsc, B.fCiBlur, B.fPeEnabled);
    const MethodInfo* tfStart = B.TF ? findMethod(B.TF, "Start", 0) : nullptr;
    if (tfStart) orig_TF_Start = (VoidFn)hookMethod(tfStart, (void*)hk_TF_Start);
    if (!orig_SS_Update && !orig_TG_Start && !orig_TF_Start) {
        LOG("bg: no background-glow hooks found (SongSelector/TriGridControl/TriFrameCutOutBehavior missing)");
        return false;
    }
    onEveryFrame(tgTick);
    LOG("bg: song grid %d (fields %d/%d); tri grid %d (CS %d); cutout %d (f %d/%d)", orig_SS_Update ? 1 : 0,
        B.fNormal, B.fSpecial, orig_TG_Start ? 1 : 0, B.CS ? 1 : 0, orig_TF_Start ? 1 : 0, B.fImage, B.fBlackMask);
    return true;
}
