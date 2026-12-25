// Philot's own data inside the game's cloud save, the dialog card every Philot page uses, and the
// settings panel's buttons.
//
// The release dropped the save tools: official save export / import, Philot save export / import, the all-unlocked
// empty save and the cloud pull. The full old file is mod/disabled/saves/savedata.cpp (see mod/disabled/README.md).
#include "mod.h"

using namespace il2cpp;
using namespace unity;

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_CS_Start;

static struct {
    const MethodInfo *dirExists, *dirDelete, *dirCreate, *tmpPath, *allSongs, *openURL;
    Il2CppClass* GI = nullptr;
    int giSong = -1, songId = -1, songLevels = -1, songDiff = -1, lsi = -1, lsiId = -1, lsiLevel = -1;
} S;

// ======================= small helpers =======================
static Obj* gameInfo() {
    FieldInfo* f = S.GI ? il2cpp_class_get_field_from_name(S.GI, "_main") : nullptr;
    Obj* v = nullptr;
    if (f) il2cpp_field_static_get_value(f, &v);
    return v;
}

// elements of a List<T> or a T[]
static int seq(Obj* o, void*** out) {
    *out = nullptr;
    if (!o) return 0;
    Il2CppClass* k = il2cpp_object_get_class(o);
    FieldInfo* fi = il2cpp_class_get_field_from_name(k, "_items");
    FieldInfo* fs = il2cpp_class_get_field_from_name(k, "_size");
    Il2CppArray* a;
    int n;
    if (fi && fs) {
        a = fld<Il2CppArray*>(o, (int)il2cpp_field_get_offset(fi));
        n = fld<int>(o, (int)il2cpp_field_get_offset(fs));
        if (!a || n < 0 || (uintptr_t)n > a->max_length) return 0;
    } else {
        const char* nm = il2cpp_class_get_name(k);
        size_t L = strlen(nm);
        if (L < 2 || nm[L - 2] != '[' || nm[L - 1] != ']') return 0;
        a = (Il2CppArray*)o;
        n = (int)a->max_length;
    }
    *out = arrayData(a);
    return n;
}

void forEachChart(void (*cb)(const char*, const char*, void*), void* user) {
    Obj* gi = gameInfo();
    Obj* song = gi && S.giSong >= 0 ? fld<Obj*>(gi, S.giSong) : nullptr;
    if (!song || !S.allSongs || S.songId < 0 || S.songLevels < 0) return;
    bool ok;
    Obj* list = invokeObj(S.allSongs, song, nullptr, &ok);
    void** songs;
    int n = ok ? seq(list, &songs) : 0;
    for (int i = 0; i < n; i++) {
        Obj* s = (Obj*)songs[i];
        char id[160], lv[16];
        if (!s || utf8(fld<Il2CppString*>(s, S.songId), id, sizeof id) <= 0) continue;
        void** lvs;
        int nl = seq(fld<Obj*>(s, S.songLevels), &lvs);
        for (int l = 0; l < nl; l++)
            if (lvs[l] && utf8((Il2CppString*)lvs[l], lv, sizeof lv) > 0) cb(id, lv, user);
    }
}

// The exact chart constant (定数) of the level being played: GameInformation.levelStartInfo gives the song id and the
// level name, then SongBase.get_AllSongs -> SongsItem.difficulty[] (Single[], parallel to SongsItem.levels[]). 0 = unknown.
bool currentChartConstant(float* out) {
    if (!out) return false;
    *out = 0;
    Obj* gi = gameInfo();
    if (!gi || S.lsi < 0 || S.lsiId < 0 || S.lsiLevel < 0 || S.songId < 0 || S.songLevels < 0 || S.songDiff < 0)
        return false;
    Obj* lsi = fld<Obj*>(gi, S.lsi);
    if (!lsi) return false;
    char id[160], lv[16];
    if (utf8(fld<Il2CppString*>(lsi, S.lsiId), id, sizeof id) <= 0) return false;
    if (utf8(fld<Il2CppString*>(lsi, S.lsiLevel), lv, sizeof lv) <= 0) return false;
    Obj* sb = S.giSong >= 0 ? fld<Obj*>(gi, S.giSong) : nullptr;
    if (!sb || !S.allSongs) return false;
    bool ok = false;
    Obj* list = invokeObj(S.allSongs, sb, nullptr, &ok);
    if (!ok) return false;
    void** songs;
    int n = seq(list, &songs);
    for (int i = 0; i < n; i++) {
        Obj* s = (Obj*)songs[i];
        if (!s) continue;
        char sid[160];
        if (utf8(fld<Il2CppString*>(s, S.songId), sid, sizeof sid) <= 0 || strcmp(sid, id) != 0) continue;
        Obj* diffObj = fld<Obj*>(s, S.songDiff);
        float* diffs = nullptr;
        int nd = 0;
        if (diffObj && !strcmp(il2cpp_class_get_name(il2cpp_object_get_class(diffObj)), "Single[]")) {
            diffs = (float*)arrayData((Il2CppArray*)diffObj);
            nd = (int)((Il2CppArray*)diffObj)->max_length;
        }
        void** lvs;
        int nl = seq(fld<Obj*>(s, S.songLevels), &lvs);
        for (int l = 0; l < nl; l++) {
            char nm[16];
            if (!lvs[l] || utf8((Il2CppString*)lvs[l], nm, sizeof nm) <= 0) continue;
            if (strcmp(nm, lv) != 0) continue;
            if (l < nd && diffs[l] > 0) {
                *out = diffs[l];
                return true;
            }
            return false;
        }
    }
    return false;
}

static bool fileExists(const char* path) {
    int fd = open(path, 0);
    if (fd < 0) return false;
    close(fd);
    return true;
}

// the PhilotMod folder: Android /sdcard/Android/media/<pkg>/PhilotMod (next to the log), iOS Documents/PhilotMod
static char g_base[384];
static const char* baseDir() {
    if (g_base[0]) return g_base;
#if defined(__APPLE__)
    const char* home = getenv("HOME");
    snprintf(g_base, sizeof g_base, "%s/Documents/PhilotMod", home ? home : ".");
    mkdir(g_base, 0755);
#else
    char pkg[160] = {0};
    int fd = open("/proc/self/cmdline", 0);
    if (fd >= 0) {
        ssize_t n = read(fd, pkg, sizeof(pkg) - 1);
        close(fd);
        if (n < 0) pkg[0] = 0;
    }
    for (int i = 0; pkg[i]; i++)
        if (pkg[i] == ':') pkg[i] = 0;
    if (!pkg[0]) snprintf(pkg, sizeof pkg, "com.PigeonGames.Phigros");
    snprintf(g_base, sizeof g_base, "/sdcard/Android/media/%s", pkg);
    mkdir(g_base, 0770);
    snprintf(g_base, sizeof g_base, "/sdcard/Android/media/%s/PhilotMod", pkg);
    mkdir(g_base, 0770);
#endif
    return g_base;
}
const char* modFolderPath() { return baseDir(); }
const char* saveFolderHint() {
#if defined(__APPLE__)
    return T("App 的 Documents/PhilotMod", "the app's Documents/PhilotMod");  // visible in the Files app when the IPA was signed with file sharing on
#else
    static char b[200];
    const char* base = baseDir();
    const char* p = strlen(base) > 8 && !memcmp(base, "/sdcard/", 8) ? base + 8 : base;
    snprintf(b, sizeof b, "%s", p);
    return b;
#endif
}

// ---- managed file system (the game's own calls) ----
static bool mdirExists(const char* p) {
    void* a[] = {str(p)};
    bool ok;
    Obj* r = invokeObj(S.dirExists, nullptr, a, &ok);
    return ok && r && *(bool*)il2cpp_object_unbox(r);
}
static bool mdirReset(const char* p) {
    if (mdirExists(p)) {
        bool rec = true;
        void* a[] = {str(p), &rec};
        invokeSafe(S.dirDelete, nullptr, a);
    }
    void* a[] = {str(p)};
    return invokeSafe(S.dirCreate, nullptr, a);
}
// an empty folder in the game's temporary cache: "<cache>/<name>/"
static bool tmpDir(char* out, int cap, const char* name) {
    if (!S.tmpPath || !S.dirExists || !S.dirDelete || !S.dirCreate) return false;
    bool ok;
    Il2CppString* t = (Il2CppString*)invokeObj(S.tmpPath, nullptr, nullptr, &ok);
    char b[320];
    if (!ok || utf8(t, b, sizeof b) <= 0) return false;
    snprintf(out, cap, "%s/%s/", b, name);
    return mdirReset(out);
}

// a file in an emptied folder of the game's cache (skin.cpp: where the picker copies a skin pack)
bool saveTempFile(char* out, int cap, const char* dirName, const char* file) {
    char dir[400];
    if (!tmpDir(dir, sizeof dir, dirName)) return false;
    snprintf(out, cap, "%s%s", dir, file);
    return true;
}

// ======================= Philot's own PlayerPrefs, kept across the game's DeleteAll =======================
// Loading a cloud save wipes PlayerPrefs, where Philot keeps its settings and course records: they are read before
// and written back after.
struct KV {
    char k[256], v[64];
};
static KV* g_kv = nullptr;
static int g_kvN = 0, g_kvCap = 0;
static void snapOne(const char* id, const char* lv, void*) {
    char k[256], v[64];
    snprintf(k, sizeof k, "PhilotMod.course.%s.%s", id, lv);
    if (prefGetString(k, v, sizeof v) <= 0) return;
    if (g_kvN == g_kvCap) {
        int c = g_kvCap ? g_kvCap * 2 : 64;
        KV* q = (KV*)malloc(sizeof(KV) * c);
        if (!q) return;
        if (g_kv) {
            memcpy(q, g_kv, sizeof(KV) * g_kvN);
            free(g_kv);
        }
        g_kv = q;
        g_kvCap = c;
    }
    snprintf(g_kv[g_kvN].k, sizeof g_kv[g_kvN].k, "%s", k);
    snprintf(g_kv[g_kvN].v, sizeof g_kv[g_kvN].v, "%s", v);
    g_kvN++;
}
static void modPrefsSnapshot() {
    configLoad();
    g_kvN = 0;
    forEachChart(snapOne, nullptr);
}
static void modPrefsRestore() {
    configSave();
    for (int i = 0; i < g_kvN; i++) prefSetStringRaw(g_kv[i].k, g_kv[i].v);
    prefSave();
    LOG("savedata: Philot settings and %d course records put back", g_kvN);
}

// ======================= Philot data inside the cloud save =======================
// The game's sync writes its 5 module files into <temporaryCachePath>/save/ and uploads a zip of that whole folder
// (ZipFile.CreateFromDirectory); a download is extracted into a freshly emptied /save/ and LoadFromFolder reads only
// the 5 module names. So a philot.json put into /save/ while the game writes it travels with the cloud save, and
// the unmodified game simply ignores it (its next upload leaves it out; this device keeps its own copy anyway).
// Writing: GameKeySaveModule.Serialize (the last module SaveToFolder serialises, through an interface call, so the
// vtable is patched). Reading: the game's LoadFromFolder wipes PlayerPrefs first (result.cpp's DeleteAll hook calls
// saveWipe), while the extracted folder is still there.
typedef Obj* (*SerFn)(Obj*, const MethodInfo*);
static SerFn orig_keySerialize;
static bool cloudDir(char* out, int cap) {
    bool ok;
    Il2CppString* t = S.tmpPath ? (Il2CppString*)invokeObj(S.tmpPath, nullptr, nullptr, &ok) : nullptr;
    char b[320];
    if (!t || utf8(t, b, sizeof b) <= 0) return false;
    snprintf(out, cap, "%s/save/", b);
    return true;
}
static Obj* hk_keySerialize(Obj* self, const MethodInfo* m) {
    Obj* r = orig_keySerialize(self, m);
    char dir[400], path[480];
    // only while the game is filling /save/ for an upload
    if (cloudDir(dir, sizeof dir) && fileExists(dir)) {
        snprintf(path, sizeof path, "%sphilot.json", dir);
        int rec = 0, course = 0;
        bool w = detailsExportFile(path, &rec, &course);
        LOG("savedata: philot.json for the cloud save, %d details, %d course records%s", rec, course,
            w ? "" : " (NOT written)");
    }
    return r;
}
// PlayerPrefs.DeleteAll outside the save sandbox (the game loading a cloud save): Philot's own keys (settings,
// course records) are kept, and the loaded save's philot.json, if any, is merged in.
void saveWipe(bool after) {
    if (!after) {
        modPrefsSnapshot();
        return;
    }
    modPrefsRestore();
    char dir[400], path[480];
    if (!cloudDir(dir, sizeof dir)) return;
    snprintf(path, sizeof path, "%sphilot.json", dir);
    if (!fileExists(path)) return;
    int rec = 0, course = 0;
    bool ok = detailsImportFile(path, &rec, &course);
    LOG("savedata: cloud save's philot.json merged: %s (%d details, %d course records)", ok ? "ok" : "FAILED", rec,
        course);
}

static void dialog(const char* title, const char* body, const char* cancel, void (*onCancel)(), const char* ok,
                   void (*onOk)(), bool modal = false);
static void savedataFrame(void*);

void saveMessage(const char* title, const char* body) {
    // Skin-import / log export notices: a compact themed card instead of the big save-tools dialog.
    SaveDialog d = {};
    d.title = title;
    d.body = body;
    d.ok = T("好", "OK");
    d.compact = true;
    d.modal = true;  // only the card's button works: taps outside must not reach the panel
    d.width = 620;
    float bh = textHeight(body, 20, false, d.width - 2 * 32);
    if (bh < 96) bh = 96;
    d.height = 180 + bh;
    saveDialog(d);
}

// ======================= the panel's buttons =======================
// the license's summary page on the Creative Commons site, in the mod's language
static void openLicense() {
    const char* url = langEn() ? "https://creativecommons.org/licenses/by-nc-sa/4.0/deed.en"
                               : "https://creativecommons.org/licenses/by-nc-sa/4.0/deed.zh-hans";
    if (S.openURL) {
        void* a[] = {str(url)};
        if (invokeSafe(S.openURL, nullptr, a)) {
            LOG("savedata: license page opened (%s)", url);
            return;
        }
    }
    LOG("savedata: Application.OpenURL %s, the license link is shown instead", S.openURL ? "FAILED" : "not found");
    char b[400];
    snprintf(b, sizeof b, T("没能打开浏览器。协议原文在：\n%s", "Could not open a browser. The license is at:\n%s"), url);
    saveMessage(T("开源协议", "License"), b);
}

static void loginNow() {
    if (accountLoggedIn()) return;
    if (!accountLoginNow()) nativeToast(T("登录失败", "Login failed"));
}

void saveAction(int action) {
    onEveryFrame(savedataFrame);  // picker results arrive through it
    if (action == SAVE_LICENSE) {
        openLicense();
        return;
    }
    if (action == SAVE_LOG_CHECK) {
        logCheckOpen();
        return;
    }
    if (action == SAVE_LOGIN) {
        loginNow();
        return;
    }
    if (action == SAVE_MASK_PREVIEW) {
        panelCloseNow();
        maskAdjustOpen();
        return;
    }
    if (action == SAVE_SKIN_IMPORT) {
        skinImport();
        return;
    }
    if (action == SAVE_OPEN_FOLDER) {
        // Android: the PhilotMod folder (logs and skins); iOS: Documents (log + PhilotMod/)
#if defined(__APPLE__)
        const char* home = getenv("HOME");
        char docs[400];
        snprintf(docs, sizeof docs, "%s/Documents", home ? home : ".");
        const char* dir = docs;
        const char* how = T("在「文件」App 里找：我的 iPad / iPhone → Phigros。\n\n如果那里没有 Phigros，是安装包没开文件共享（UIFileSharingEnabled），用 Philot 打的 ipa 已经开好了；签名工具里一般也有「文件共享」选项。", "In the Files app: On My iPad / iPhone → Phigros.\n\nIf Phigros is missing there, the IPA was signed without file sharing (UIFileSharingEnabled); Philot's packaged IPA has it on, and signing tools usually have a file sharing option.");
#else
        baseDir();
        const char* dir = g_base;
        const char* how = T("用文件管理器（比如 MT 管理器）打开这个文件夹：", "Open this folder in a file manager (e.g. MT Manager):");
#endif
        if (openFolder(dir)) return;
        char b[900];
#if defined(__APPLE__)
        snprintf(b, sizeof b, "%s", how);
#else
        snprintf(b, sizeof b, "%s\n%s\n\n%s", how, saveFolderHint(), T("日志 PhilotMod.log 和皮肤都在这里；增强随模块 APK 一起加载。", "PhilotMod.log and skins are here; the mod loads with the module APK."));
#endif
        dialog(T("Mod 文件夹", "Mod folder"), b, nullptr, nullptr, T("好", "OK"), nullptr);
        return;
    }
}

// ======================= dialog =======================
static const int C_CLAY = 0xD97757, C_IVORY = 0xFAF9F5, C_LINE = 0xE8E6DC, C_TEXT = 0x141413, C_BODY = 0x3D3D3A;
static const float kDW = 760, kDH = 470, kDPad = 44, kDTop = kDH / 2;
static Handle g_dRoot, g_dCard, g_dDim, g_dBody;
static float g_dOpenT = -1, g_dTop = kDTop;  // g_dTop: half the open card's height
static void (*g_dOk)() = nullptr;
static void (*g_dCancel)() = nullptr;
static void (*g_dExtra)() = nullptr;
static bool g_dModal = false;

static void dialogClose() {
    Obj* r = (Obj*)g_dRoot.get();
    uiFadeAway(r, (Obj*)g_dCard.get());  // fades out (the card shrinking a little), then destroyed
    g_dRoot.clear();
    g_dCard.clear();
    g_dDim.clear();
    g_dBody.clear();
    g_dOpenT = -1;
    panelBlockInput(false);
}
static void onDlgButton(void* u) {
    intptr_t k = (intptr_t)u;
    void (*f)() = k == 1 ? g_dOk : k == 2 ? g_dExtra : g_dCancel;
    dialogClose();
    if (f) f();
}
static void onDlgDim(void*) {
    if (!g_dModal) onDlgButton(nullptr);
}


// right >= 0: from the right edge; right < 0: at the left edge (the extra button)
struct DlgStyle {
    float pad, btnY, btnH, btnFont;
    int accent, onAccent, line, card, text;
};

// right >= 0: from the right edge; right < 0: at the left edge (the extra button)
static Obj* button(Obj* card, float right, const char* label, bool primary, void* user, const DlgStyle& s) {
    float w = textWidth(label, (int)s.btnFont, primary) + (s.btnH > 50 ? 56 : 48);
    if (w < (s.btnH > 50 ? 120 : 100)) w = s.btnH > 50 ? 120 : 100;
    bool left = right < 0;
    Obj* b = image(card, "button", SPR_ROUND, rgb(primary ? s.accent : s.line), Vec2{left ? 0.f : 1.f, 0},
                   Vec2{left ? s.pad + w / 2 : -right - w / 2, s.btnY}, Vec2{w, s.btnH}, s.btnH > 50 ? 14 : 12,
                   true);
    if (!primary)
        image(rt(b), "fill", SPR_ROUND, rgb(s.card), Vec2{0.5f, 0.5f}, Vec2{0, 0},
              Vec2{w - 4, s.btnH - 4}, s.btnH > 50 ? 12 : 10);
    text(rt(b), label, (int)s.btnFont, rgb(primary ? s.onAccent : s.text), MiddleCenter, primary, Vec2{0.5f, 0.5f},
         Vec2{0.5f, 0.5f}, Vec2{0, 1}, Vec2{w, s.btnH - 6});
    onClick(gameObject(b), b, onDlgButton, user);
    return b;
}

// title, wrapped body, up to two buttons (`ok` is the primary one, on the right). No buttons = a status card.
static void dialog(const char* title, const char* body, const char* cancel, void (*onCancel)(), const char* ok,
                   void (*onOk)(), bool modal) {
    SaveDialog d = {};
    d.title = title;
    d.body = body;
    d.cancel = cancel;
    d.onCancel = onCancel;
    d.ok = ok;
    d.onOk = onOk;
    d.modal = modal;
    saveDialog(d);
}

bool saveDialogOpen() { return g_dRoot.h && alive((Obj*)g_dRoot.get()); }
void saveDialogClose() { dialogClose(); }
void saveDialogBody(const char* body) {
    Obj* t = (Obj*)g_dBody.get();
    if (saveDialogOpen() && alive(t)) setText(t, body);
}

void saveDialog(const SaveDialog& d) {
    const char *title = d.title, *body = d.body, *cancel = d.cancel, *ok = d.ok;
    dialogClose();
    g_dOk = d.onOk;
    g_dCancel = d.onCancel;
    g_dExtra = d.onExtra;
    g_dModal = d.modal || (!ok && !cancel);
    Obj* root = overlayCanvas("PhilotDialog", 32100);  // above the settings panel
    g_dRoot.set(root);
    panelBlockInput(true);
    Obj* dim = image(root, "dim", SPR_SOLID, Color{0.08f, 0.07f, 0.06f, 0.f}, Vec2{0.5f, 0.5f}, Vec2{0, 0},
                     Vec2{100, 100}, 0, true);
    stretch(rt(dim), -20);
    onClick(gameObject(dim), nullptr, onDlgDim, nullptr);
    g_dDim.set(dim);
    bool compact = d.compact;
    float W = d.width > 0 ? d.width : kDW;
    float H = d.height > 0 ? d.height : kDH, top = H / 2;
    UiColors u = philotUiColors();
    DlgStyle s;
    s.pad = compact ? 32 : kDPad;
    s.btnH = compact ? 48 : 56;
    // the buttons are anchored to the card's bottom edge (y = 0), so btnY is measured from there
    s.btnY = (compact ? 24 : 30) + s.btnH / 2;
    s.btnFont = compact ? 21 : 23;
    s.accent = compact ? u.accent : C_CLAY;
    s.onAccent = compact ? u.onAccent : 0xFFFFFF;
    s.line = compact ? u.line : C_LINE;
    s.card = compact ? u.card : C_IVORY;
    s.text = compact ? u.text : C_TEXT;
    g_dTop = top;
    Obj* card = newUI("card", root);
    place(card, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, -16}, Vec2{W, H});
    g_dCard.set(card);
    image(card, "border", SPR_ROUND, rgb(s.line), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{W + 4, H + 4},
          compact ? 22 : 26);
    image(card, "bg", SPR_ROUND, rgb(s.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{W, H}, compact ? 20 : 24, true);
    text(card, title, compact ? 26 : 30, rgb(s.text), MiddleLeft, true, Vec2{0, 0.5f}, Vec2{0, 0.5f},
         Vec2{s.pad, top - (compact ? 40 : 52)}, Vec2{W - 2 * s.pad, compact ? 32.f : 44.f});
    image(card, "divider", SPR_SOLID, rgb(s.line), Vec2{0.5f, 0.5f}, Vec2{0, top - (compact ? 74 : 92)},
          Vec2{W - 2 * s.pad, 2});
    float bw = d.bodyW > 0 ? d.bodyW : W - 2 * s.pad;
    Obj* bt = text(card, body, compact ? 20 : 22, rgb(compact ? u.body : C_BODY), UpperLeft, false,
                   Vec2{0, 0.5f}, Vec2{0, 1}, Vec2{s.pad, top - (compact ? 92 : 116)},
                   Vec2{bw, compact ? H - 180 : 230 + (H - kDH)});
    setTextWrap(bt, true);
    g_dBody.set(bt);
    float right = s.pad;
    if (ok) {
        Obj* b = button(card, right, ok, true, (void*)1, s);
        Rect r{0, 0, 120, 56};
        rectOf(rt(b), &r);
        right += r.w + (compact ? 14 : 16);
    }
    if (cancel) button(card, right, cancel, false, nullptr, s);
    if (d.extra) button(card, -1, d.extra, false, (void*)2, s);
    if (d.decorate) d.decorate(card);
    setScale(card, 0.96f);
    g_dOpenT = 0;
    onEveryFrame(savedataFrame);  // the opening animation
}

static void dialogTick() {
    if (!g_dRoot.h) return;
    Obj* root = (Obj*)g_dRoot.get();
    if (!alive(root)) {
        dialogClose();
        return;
    }
    float dt = unscaledDt();
    if (g_dOpenT >= 0) {
        g_dOpenT += dt / 0.18f;
        float t = g_dOpenT >= 1 ? 1 : g_dOpenT, u = 1 - t, e = 1 - u * u * u;
        Obj* card = (Obj*)g_dCard.get();
        if (alive(card)) setScale(card, 0.96f + 0.04f * e);
        Obj* dim = (Obj*)g_dDim.get();
        if (alive(dim)) setColor(dim, Color{0.08f, 0.07f, 0.06f, 0.45f * e});
        if (g_dOpenT >= 1) g_dOpenT = -1;
    }
}

// ======================= per frame =======================
static void savedataFrame(void*) {
    dialogTick();
    pickerPoll();
    cloudPoll();
}

static void hk_CS_Start(Obj* self, const MethodInfo* m) {
    orig_CS_Start(self, m);
    onEveryFrame(savedataFrame);
}

// ======================= install =======================
bool savedataInstall() {
    Il2CppClass* Dir = findClass("System.IO", "Directory");
    Il2CppClass* App = findClass("UnityEngine", "Application");
    Il2CppClass* SongBase = findClass("", "SongBase");
    Il2CppClass* Song = findClass("", "SongsItem");
    Il2CppClass* KeyMod = findClass("", "GameKeySaveModule");
    S.GI = findClass("", "GameInformation");
    S.dirExists = Dir ? findMethod(Dir, "Exists", 1) : nullptr;
    S.dirDelete = Dir ? findMethod(Dir, "Delete", 2) : nullptr;
    S.dirCreate = Dir ? findMethod(Dir, "CreateDirectory", 1) : nullptr;
    S.tmpPath = App ? findMethod(App, "get_temporaryCachePath", 0) : nullptr;
    S.openURL = App ? findMethod(App, "OpenURL", 1) : nullptr;
    S.giSong = S.GI ? fieldOffset(S.GI, "song") : -1;
    S.allSongs = SongBase ? findMethod(SongBase, "get_AllSongsBypassLimitedAndOthers", 0) : nullptr;
    if (!S.allSongs && SongBase) S.allSongs = findMethod(SongBase, "get_AllSongs", 0);
    S.songId = Song ? fieldOffset(Song, "songsId") : -1;
    S.songLevels = Song ? fieldOffset(Song, "levels") : -1;
    S.songDiff = Song ? fieldOffset(Song, "difficulty") : -1;
    Il2CppClass* LSI = findClass("", "LevelStartInfo");
    S.lsiId = LSI ? fieldOffset(LSI, "songsId") : -1;
    S.lsiLevel = LSI ? fieldOffset(LSI, "songsLevel") : -1;
    S.lsi = S.GI ? fieldOffset(S.GI, "levelStartInfo") : -1;
    const MethodInfo* keySer = KeyMod ? findMethod(KeyMod, "Serialize", 0) : nullptr;
    if (keySer) orig_keySerialize = (SerFn)hookVirtual(KeyMod, keySer, (void*)hk_keySerialize);
    Il2CppClass* CS = findClass("", "ChapterSelector");
    const MethodInfo* csStart = CS ? findMethod(CS, "Start", 0) : nullptr;
    if (csStart) orig_CS_Start = (VoidFn)hookMethod(csStart, (void*)hk_CS_Start);
    bool temp = S.tmpPath && S.dirExists && S.dirDelete && S.dirCreate;
    LOG("savedata: philot.json in the cloud save %s, temp folder %s, OpenURL %s, frame hook %s",
        orig_keySerialize ? "on" : "off", temp ? "on" : "off", S.openURL ? "on" : "off", orig_CS_Start ? "on" : "off");
    return temp;
}
