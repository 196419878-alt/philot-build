// In-level HUD extras, in the game's own score font:
//   - an accuracy line under the score: live (judged notes only) or the best still reachable
//     (100% minus what is already lost); optionally swapped with the score (accuracy big, score small)
//   - Perfect / Good / Bad+Miss counts under the combo label
//
// ScoreControl.Update (4.0.x) rewrites the score / combo strings every frame from its counters:
//   accuracy = (perfect + 0.65 * good) / levelInformation.numOfNotes
// so we run right after it and only touch our own Texts (plus the score Text when swapped).
// Our Texts are children of the game's Texts: they follow its slide-in / layout and die with the level.
#include "mod.h"

using namespace il2cpp;
using namespace unity;

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_SC_Update;

static struct {
    int levelInfo, perfect, good, bad, miss, scoreText, comboLabel, liNotes, scoreValue, maxCombo;
} S;

static Handle g_sc;                 // the ScoreControl our Texts were built for
static Handle g_acc, g_judge, g_judgeRoot;  // our Texts (null when that line is off); the counts' bottom overlay
static int g_judgePosShown = -1;
static Handle g_accStr, g_judgeStr, g_scoreStr; // cached strings, rebuilt only when the shown value changes
static int g_accKey = -1;           // shown accuracy in hundredths of a percent
static int g_judgeKey[5] = {-1, -1, -1, -1, -1};
static int g_scoreKey = -1;         // shown score with Criticals
static float g_lineRatio = 0;       // the score font's line height / font size

static Handle g_cps, g_time;                 // our CPS / remaining-time Texts under the accuracy
static Handle g_cpsStr, g_timeStr;           // cached strings (rebuilt only when the shown value changes)
static int g_cpsKey = -1;                    // shown taps per second (integer)
static int g_timeKey = -2;                   // shown remaining seconds (ceil); -1 = no data
static float g_cpsBaseT = -1;                // chart time of the last CPS sample
static int g_cpsBaseJ = 0;                   // judged count at that sample
static Handle g_pcHud;                       // the level's ProgressControl (for nowTime / judgeControl)
static struct {
    bool looked = false, ok = false;
    int pcNow = -1, pcJc = -1, jcSorted = -1, noteTime = -1, giOffset = -1, listItems = -1, listSize = -1;
    Il2CppClass* GI = nullptr;
} TW;

static int g_comboBaseSize = 0;
static Handle g_comboSizedLabel;
static int comboBaseFont(Obj* label) {
    if (!alive(label)) return 0;
    if ((Obj*)g_comboSizedLabel.get() == label && g_comboBaseSize > 0) return g_comboBaseSize;
    int fs = textFontSize(label);
    return fs > 0 ? fs : 0;
}

// best-effort line height of a Text's font, measured on the score (always a non-empty string)
static float lineRatio(Obj* scoreText) {
    int fs = textFontSize(scoreText);
    float h = textPreferredHeight(scoreText);
    float r = fs > 0 ? h / fs : 0;
    return r >= 0.8f && r <= 2.f ? r : 1.15f;
}

// A Text `line` lines under the host Text's glyph line (1 = the first line under it), same horizontal alignment,
// `size` big.
static Obj* lineUnderN(Obj* host, int size, int line, const char* what) {
    Obj* hrt = rt(host);
    Rect r;
    if (!rectOf(hrt, &r)) return nullptr;
    int a = textAlignment(host), row = a / 3, col = a % 3;
    float gh = textFontSize(host) * g_lineRatio;
    // top of the glyph line, measured from the bottom of the host rect
    float top = row == 0 ? r.h : row == 1 ? (r.h + gh) / 2 : gh;
    float ax = col * 0.5f;
    float w = r.w > 400 ? r.w : 400;
    float y = top - gh - (line - 1) * size * 1.1f;  // line 1 = right under the glyphs, then stacked below
    Obj* t = text(hrt, "", size, rgb(0xFFFFFF), col /* Upper + same column */, false, Vec2{ax, 0}, Vec2{ax, 1},
                  Vec2{0, y}, Vec2{w, size * 1.5f});
    setTextFont(t, textFont(host));
    LOG("hud: %s under a %d px text (align %d, rect %.0fx%.0f, line %.2f), size %d, line %d", what, textFontSize(host),
        a, r.w, r.h, g_lineRatio, size, line);
    return t;
}

// A Text right under the host Text's line of glyphs, same horizontal alignment, `size` big.
static Obj* lineUnder(Obj* host, int size, const char* what) { return lineUnderN(host, size, 1, what); }

static float bottomY() { return canvasH() / 3.f; }
static bool barAtBottom() {
    return g_cfg.hudPos == 1 && (g_cfg.offsetBar || g_cfg.offsetMs);
}
static bool msAtBottom() { return g_cfg.hudPos == 1 && g_cfg.offsetMs; }

static void build(Obj* sc) {
    g_sc.set(sc);
    // ours, and not the game's: a position switch while the level runs makes them again
    Obj* oldJudge = (Obj*)g_judge.get();
    if (alive(oldJudge)) destroy(gameObject(oldJudge));
    Obj* oldJudgeRoot = (Obj*)g_judgeRoot.get();
    if (alive(oldJudgeRoot)) destroy(gameObject(oldJudgeRoot));
    Obj* oldAcc = (Obj*)g_acc.get();
    if (alive(oldAcc)) destroy(gameObject(oldAcc));
    Obj* oldCps = (Obj*)g_cps.get();
    if (alive(oldCps)) destroy(gameObject(oldCps));
    Obj* oldTime = (Obj*)g_time.get();
    if (alive(oldTime)) destroy(gameObject(oldTime));
    g_acc.clear();
    g_cps.clear();
    g_time.clear();
    g_judge.clear();
    g_judgeRoot.clear();
    g_accKey = -1;
    g_scoreKey = -1;
    g_cpsKey = -1;
    g_timeKey = -2;
    for (int& k : g_judgeKey) k = -1;
    Obj* score = fld<Obj*>(sc, S.scoreText);
    Obj* label = fld<Obj*>(sc, S.comboLabel);
    g_lineRatio = lineRatio(score);
    if ((g_cfg.accShow || g_cfg.fullStart) && alive(score)) {
        int fs = textFontSize(score);
        int size = (int)(fs * 0.42f + 0.5f);
        if (size < 12) size = 12;
        g_acc.set(lineUnder(score, size, g_cfg.accSwap ? "score (swapped)" : "accuracy"));
    }
    if ((g_cfg.cpsShow || g_cfg.timeShow) && alive(score)) {
        int fs = textFontSize(score);
        int size = (int)(fs * 0.42f + 0.5f);
        if (size < 12) size = 12;
        int line = (g_cfg.accShow || g_cfg.fullStart) ? 2 : 1;  // right under the accuracy when it is shown
        if (g_cfg.cpsShow) g_cps.set(lineUnderN(score, size, line++, "CPS"));
        if (g_cfg.timeShow) g_time.set(lineUnderN(score, size, line++, "remaining time"));
    }
    if (g_cfg.judgeShow && alive(label)) {
        int size = comboBaseFont(label);
        if (size < 12) size = 12;
        if (g_cfg.hudPos == 1) {
            // an overlay of its own: below the timing bar when that one is at the bottom too
            Obj* canvas = overlayCanvas("PhilotJudge", 600);
            g_judgeRoot.set(canvas);
            float fs = (float)size, y = bottomY();
            if (barAtBottom() || msAtBottom()) y -= fs * 1.35f;
            Obj* t = text(canvas, "", size, rgb(0xFFFFFF), MiddleCenter, false, Vec2{0.5f, 0}, Vec2{0.5f, 0.5f},
                          Vec2{0, y}, Vec2{fs * 12, size * 1.5f});
            setTextFont(t, textFont(label));
            g_judge.set(t);
            LOG("hud: judgements at the bottom (%.0f), bar %s, delay %s", y, barAtBottom() ? "bottom" : "top",
                msAtBottom() ? "bottom" : "top");
        } else {
            g_judge.set(lineUnder(label, size, "judgements"));
        }
    }
    g_judgePosShown = g_cfg.hudPos;
}

static int alphaOf(Obj* t) {
    if (!alive(t)) return 255;
    float a = getColor(t).a;
    return a <= 0 ? 0 : a >= 1 ? 255 : (int)(a * 255 + 0.5f);
}

// Score shown in the score slot: Critical mode adds 1 per Critical; full-start mode counts down
// from 1,000,000 by 满分倒扣: 1,000,000 - (0.315*Good + 0.9*(Bad+Miss) + 0.1*(N-MaxCombo)) / N * 1,000,000.
static Il2CppString* shownScore(Obj* sc, bool crit) {
    int key;
    if (g_cfg.fullStart) {
        int p = fld<int>(sc, S.perfect), g = fld<int>(sc, S.good), b = fld<int>(sc, S.bad), m = fld<int>(sc, S.miss);
        Obj* li = fld<Obj*>(sc, S.levelInfo);
        int notes = li ? fld<int>(li, S.liNotes) : 0;
        if ((courseLevelActive() || gameChallengeLevel()) && notes > 0) {
            key = courseScore(p, g, b, m, notes);
        } else {
            int judged = p + g + b + m;
            int maxCombo = S.maxCombo >= 0 ? fld<int>(sc, S.maxCombo) : judged;  // no field: no combo loss
            int lostCombo = judged - maxCombo;  // N - MaxCombo once every note is judged
            if (lostCombo < 0) lostCombo = 0;
            double lost = 0.315 * g + 0.9 * (b + m) + 0.1 * lostCombo;
            key = notes > 0 ? (int)(1000000.0 * (notes - lost) / notes + 0.5) : 1000000;
        }
        if (key < 0) key = 0;
        if (key > 1000000) key = 1000000;
    } else {
        float v = fld<float>(sc, S.scoreValue);
        key = (int)(v + 0.5f) + (crit ? critCount() : 0);
    }
    if (key != g_scoreKey || !g_scoreStr.h) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%07d", key);
        g_scoreStr.set(str(buf));
        g_scoreKey = key;
    }
    return (Il2CppString*)g_scoreStr.get();
}

static void updateAcc(Obj* sc, Obj* acc, Il2CppString* scoreStr) {
    int p = fld<int>(sc, S.perfect), g = fld<int>(sc, S.good), b = fld<int>(sc, S.bad), m = fld<int>(sc, S.miss);
    int judged = p + g + b + m;
    double got = p + 0.65 * g, pct = 100;
    if (g_cfg.fullStart || g_cfg.accMode == 1) {
        Obj* li = fld<Obj*>(sc, S.levelInfo);
        int notes = li ? fld<int>(li, S.liNotes) : 0;
        if (notes > 0) pct = 100.0 * (notes - (judged - got)) / notes;
    } else if (judged > 0) {
        pct = 100.0 * got / judged;
    }
    // floor to 0.01 %, so a single Good never shows as 100.00 %
    int key = (int)(pct * 100 + 1e-6);
    if (key < 0) key = 0;
    if (key > 10000) key = 10000;
    if (key != g_accKey || !g_accStr.h) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d.%02d%%", key / 100, key % 100);
        g_accStr.set(str(buf));
        g_accKey = key;
    }
    Il2CppString* accStr = (Il2CppString*)g_accStr.get();
    Obj* score = fld<Obj*>(sc, S.scoreText);
    if (g_cfg.accSwap && alive(score)) {
        // the game wrote this frame's score string (it skips frames before the level starts): move it down
        Il2CppString* cur = textStr(score);
        if (scoreStr) setTextStr(acc, scoreStr);  // Critical mode: our score
        else if (cur && cur != accStr) setTextStr(acc, cur);
        setTextStr(score, accStr);
    } else {
        setTextStr(acc, accStr);
    }
    if (alive(score)) {  // follow the score's colour / fades
        Color c = getColor(score);
        setColor(acc, c);
    }
}

static void updateJudge(Obj* sc, Obj* judge, bool crit) {
    int p = fld<int>(sc, S.perfect), g = fld<int>(sc, S.good);
    int bm = fld<int>(sc, S.bad) + fld<int>(sc, S.miss);
    int cp = crit ? critCount() : -1;
    // rich-text colours replace the Text colour, so the game's fade (alpha) goes into the tags
    int a = alphaOf(fld<Obj*>(sc, S.comboLabel));
    if (p == g_judgeKey[0] && g == g_judgeKey[1] && bm == g_judgeKey[2] && a == g_judgeKey[3] && cp == g_judgeKey[4] &&
        g_judgeStr.h)
        return;
    g_judgeKey[0] = p;
    g_judgeKey[1] = g;
    g_judgeKey[2] = bm;
    g_judgeKey[3] = a;
    g_judgeKey[4] = cp;
    char buf[224];
    if (crit)  // Critical (gold) / Perfect (orange-yellow, close to it) / Good / Bad + Miss
        snprintf(buf, sizeof(buf),
                 "<color=#FFF08A%02X>%d</color>  <color=#FFCB7A%02X>%d</color>  <color=#B4E1FF%02X>%d</color>  "
                 "<color=#A0A0A0%02X>%d</color>",
                 a, cp, a, p - cp, a, g, a, bm);
    else {
        // a skin's colorPerfect / colorGood, else the game's Perfect yellow and Good blue
        char ph[8] = "FFECA0", gh[8] = "B4E1FF";
        skinJudgeHex(ph, gh);
        snprintf(buf, sizeof(buf), "<color=#%s%02X>%d</color>  <color=#%s%02X>%d</color>  <color=#A0A0A0%02X>%d</color>", ph,
                 a, p, gh, a, g, a, bm);
    }
    g_judgeStr.set(str(buf));
    setTextStr(judge, (Il2CppString*)g_judgeStr.get());
}

// ---- CPS (点击速度) and remaining chart time (谱面剩余时间): follow ProgressControl.nowTime and the last note ----
static void twEnsure() {
    if (TW.looked) return;
    TW.looked = true;
    Il2CppClass* PC = findClass("", "ProgressControl");
    Il2CppClass* JC = findClass("", "JudgeControl");
    Il2CppClass* Note = findClass("", "ChartNote");
    TW.GI = findClass("", "GameInformation");
    TW.pcNow = PC ? fieldOffset(PC, "nowTime") : -1;
    TW.pcJc = PC ? fieldOffset(PC, "judgeControl") : -1;
    TW.jcSorted = JC ? fieldOffset(JC, "chartNoteSortByTime") : -1;
    TW.noteTime = Note ? fieldOffset(Note, "realTime") : -1;
    TW.giOffset = TW.GI ? fieldOffset(TW.GI, "offset") : -1;
    TW.ok = TW.pcNow >= 0 && TW.pcJc >= 0 && TW.jcSorted >= 0 && TW.noteTime >= 0;
    LOG("hud: CPS / remaining time %s", TW.ok ? "ready" : "off (fields missing)");
}

void hudLevelStart(Obj* pc) {
    twEnsure();
    g_pcHud.set(pc);
    g_cpsBaseT = -1;
    g_cpsBaseJ = 0;
    g_cpsKey = -1;
    g_timeKey = -2;
    LOG("hud: level start");
}

// the notes of JudgeControl.chartNoteSortByTime (a List<ChartNote> whose backing array we read directly)
static int noteListView(Obj* list, Obj*** out) {
    if (!list) return 0;
    if (TW.listItems < 0) {
        Il2CppClass* k = il2cpp_object_get_class(list);
        TW.listItems = fieldOffset(k, "_items");
        TW.listSize = fieldOffset(k, "_size");
        if (TW.listItems < 0 || TW.listSize < 0) return 0;
    }
    Il2CppArray* items = fld<Il2CppArray*>(list, TW.listItems);
    int n = fld<int>(list, TW.listSize);
    if (!items || n <= 0 || (uintptr_t)n > items->max_length) return 0;
    *out = (Obj**)arrayData(items);
    return n;
}

// the player's delay setting (seconds), part of the level's offset (same as the on-time hit sounds)
static float hudUserDelay() {
    if (!TW.GI || TW.giOffset < 0) return 0;
    FieldInfo* f = il2cpp_class_get_field_from_name(TW.GI, "_main");
    Obj* gi = nullptr;
    if (f) il2cpp_field_static_get_value(f, &gi);
    float d = gi ? fld<float>(gi, TW.giOffset) : 0;
    return d > -5 && d < 5 ? d : 0;
}

static void updateCps(Obj* sc, Obj* cps) {
    Obj* pc = (Obj*)g_pcHud.get();
    if (pc && !alive(pc)) {
        g_pcHud.clear();  // level over: the ProgressControl is gone
        pc = nullptr;
    }
    int judged = fld<int>(sc, S.perfect) + fld<int>(sc, S.good) + fld<int>(sc, S.bad) + fld<int>(sc, S.miss);
    int key = g_cpsKey < 0 ? 0 : g_cpsKey;
    if (pc && TW.pcNow >= 0) {
        float now = fld<float>(pc, TW.pcNow);
        if (g_cpsBaseT < 0 || now < g_cpsBaseT - 0.05f) {  // first frame / a seek back
            g_cpsBaseT = now;
            g_cpsBaseJ = judged;
        } else {
            float dt = now - g_cpsBaseT;
            if (dt > 2.5f) {  // a jump forward (retry / practice seek): restart the window silently
                g_cpsBaseT = now;
                g_cpsBaseJ = judged;
                key = 0;
            } else if (dt >= 1.f) {
                float cps = (judged - g_cpsBaseJ) / dt;
                if (cps < 0) cps = 0;
                if (cps > 99) cps = 99;
                key = (int)(cps + 0.5f);
                g_cpsBaseT = now;
                g_cpsBaseJ = judged;
            }
        }
    }
    if (key != g_cpsKey || !g_cpsStr.h) {
        g_cpsKey = key;
        char buf[16];
        snprintf(buf, sizeof(buf), "CPS: %d", key);
        g_cpsStr.set(str(buf));
    }
    setTextStr(cps, (Il2CppString*)g_cpsStr.get());
}

static void updateTime(Obj* t) {
    Obj* pc = (Obj*)g_pcHud.get();
    if (pc && !alive(pc)) {
        g_pcHud.clear();  // level over: the ProgressControl is gone
        pc = nullptr;
    }
    int key = -1, mm = 0, ss = 0;
    bool have = false;
    if (pc && TW.ok) {
        Obj* jc = fld<Obj*>(pc, TW.pcJc);
        Obj* list = jc ? fld<Obj*>(jc, TW.jcSorted) : nullptr;
        Obj** notes = nullptr;
        int n = noteListView(list, &notes);
        if (n > 0 && notes[n - 1]) {
            float now = fld<float>(pc, TW.pcNow) + hudUserDelay();
            float last = fld<float>(notes[n - 1], TW.noteTime);
            float rem = last - now;
            if (rem < 0) rem = 0;
            int sec = (int)(rem + 0.999f);  // ceil: 0:00 only once the last note has passed
            key = sec;
            mm = sec / 60;
            ss = sec % 60;
            have = true;
        }
    }
    if (key != g_timeKey || !g_timeStr.h) {
        g_timeKey = key;
        char buf[28];
        if (have) snprintf(buf, sizeof(buf), "TIME：%d:%02d", mm, ss);
        else snprintf(buf, sizeof(buf), "TIME：--:--");
        g_timeStr.set(str(buf));
    }
    setTextStr(t, (Il2CppString*)g_timeStr.get());
}

// ---- 隐藏类: every UI field named *score* / *combo* / *level* on ScoreControl and LevelUICont is hidden each frame,
// plus the chart-level objects we can find by name under LevelUICont; our lines are their children and go with them ----
enum { HIDE_SCORE = 1, HIDE_COMBO = 2, HIDE_LEVEL = 4 };
struct HiddenEntry {
    int off;
    unsigned char mask;  // HIDE_*
    unsigned char mode;  // 0 = Graphic (enabled), 1 = GameObject (active), 2 = Transform (active)
};
struct Hidden {
    Il2CppClass* k;
    int n;
    bool scanned;
    HiddenEntry e[16];
};
static Hidden g_hideSC, g_hideUI;
static Il2CppClass* g_LevelUI = nullptr;
static Handle g_hideFor, g_levelUI;  // the ScoreControl the LevelUICont was looked up for
static Handle g_levelParts[16];     // chart-level objects found by name under it
static int g_levelPartN = 0;

static bool hasWord(const char* s, const char* w) {  // w in lower case, any case in s
    size_t n = strlen(s), m = strlen(w);
    for (size_t i = 0; i + m <= n; i++) {
        size_t j = 0;
        for (; j < m; j++) {
            char c = s[i + j];
            if (c >= 'A' && c <= 'Z') c = char(c + 32);
            if (c != w[j]) break;
        }
        if (j == m) return true;
    }
    return false;
}
static unsigned maskOf(const char* s) {
    unsigned m = 0;
    if (hasWord(s, "score")) m |= HIDE_SCORE;
    if (hasWord(s, "combo")) m |= HIDE_COMBO;
    if (!strcmp(s, "lv") || hasWord(s, "level") || hasWord(s, "diff") || hasWord(s, "rank") || hasWord(s, "rating"))
        m |= HIDE_LEVEL;
    return m;
}
static bool isGraphic(Il2CppClass* k) {
    for (; k; k = il2cpp_class_get_parent(k))
        if (!strcmp(il2cpp_class_get_name(k), "Graphic")) return true;
    return false;
}
static int fieldMode(Il2CppClass* k) {
    const char* n = il2cpp_class_get_name(k);
    if (!strcmp(n, "GameObject")) return 1;
    if (!strcmp(n, "Transform") || !strcmp(n, "RectTransform")) return 2;
    return isGraphic(k) ? 0 : -1;
}
static void scanHidden(Hidden& h, Il2CppClass* k) {
    h.k = k;
    h.n = 0;
    h.scanned = true;
    char names[240] = "";
    void* it = nullptr;
    while (FieldInfo* f = il2cpp_class_get_fields(k, &it)) {
        if (h.n >= 16) break;
        if (il2cpp_field_get_flags(f) & 0x10) continue;  // static
        const Il2CppType* t = il2cpp_field_get_type(f);
        if (il2cpp_type_get_type(t) != IL2CPP_TYPE_CLASS) continue;
        Il2CppClass* ft = il2cpp_class_from_type(t);
        int mode = ft ? fieldMode(ft) : -1;
        if (mode < 0) continue;
        const char* name = il2cpp_field_get_name(f);
        unsigned m = maskOf(name);
        if (!m) continue;
        h.e[h.n++] = HiddenEntry{(int)il2cpp_field_get_offset(f), (unsigned char)m, (unsigned char)mode};
        size_t l = strlen(names);
        snprintf(names + l, sizeof names - l, "%s%s", l ? ", " : "", name);
    }
    LOG("hud: hide fields on %s: %s", il2cpp_class_get_name(k), h.n ? names : "nothing found");
}
static void hideIn(Obj* o, Hidden& h, unsigned mask) {
    if (!o || !mask) return;
    if (!h.scanned) scanHidden(h, il2cpp_object_get_class(o));
    for (int i = 0; i < h.n; i++) {
        if (!(h.e[i].mask & mask)) continue;
        Obj* v = fld<Obj*>(o, h.e[i].off);
        if (!alive(v)) continue;
        if (h.e[i].mode == 0) {
            setEnabled(v, false);
        } else if (h.e[i].mode == 1) {
            setActive(v, false);
        } else {
            Obj* go = gameObject(v);
            if (alive(go)) setActive(go, false);
        }
    }
}
static bool levelName(const char* n) {
    if (hasWord(n, "score") || hasWord(n, "combo")) return false;
    return !strcmp(n, "lv") || hasWord(n, "level") || hasWord(n, "diff") || hasWord(n, "rank") || hasWord(n, "rating");
}
static void scanLevelParts(Obj* ui) {
    for (Handle& h : g_levelParts) h.clear();
    g_levelPartN = 0;
    Obj* root = alive(ui) ? rt(ui) : nullptr;
    if (!alive(root)) return;
    Obj* stack[64];
    int depth[64], sp = 0;
    stack[sp] = root;
    depth[sp++] = 0;
    while (sp) {
        --sp;
        Obj* t = stack[sp];
        int d = depth[sp], nc = childCount(t);
        for (int i = 0; i < nc; i++) {
            Obj* c = childAt(t, i);
            if (!alive(c)) continue;
            Obj* go = gameObject(c);
            if (alive(go) && childCount(c) == 0 && g_levelPartN < 16) {
                char nm[128];
                objName(go, nm, sizeof nm);
                if (levelName(nm)) g_levelParts[g_levelPartN++].set(go);
            }
            if (d < 8 && sp < 64) {
                stack[sp] = c;
                depth[sp++] = d + 1;
            }
        }
    }
    LOG("hud: hide chart level objects: %d", g_levelPartN);
}
static void hideLevelParts() {
    for (int i = 0; i < g_levelPartN; i++) {
        Obj* go = (Obj*)g_levelParts[i].get();
        if (alive(go)) setActive(go, false);
    }
}
static const MethodInfo* g_levelOverflow;  // Text.set_horizontalOverflow
static int g_levelUISongsLevel = -1;       // LevelUICont.songsLevel: the bottom-right "Lv.<n>" GameObject
static Handle g_constUI;                    // the LevelUICont g_constLevel / g_constWant were resolved for
static bool g_constOk = false;
static int g_constTry = 0, g_constLevel = -1;
static char g_constWant[16];
// Overflow so a wide difficulty (e.g. "IN 15.7") is not cut off at the Text's rect edge.
static void widenLevelParts() {
    if (!g_levelOverflow) return;
    for (int i = 0; i < g_levelPartN; i++) {
        Obj* go = (Obj*)g_levelParts[i].get();
        if (!alive(go)) continue;
        Obj* t = getComponent(go, textClass());
        if (alive(t)) callm<void>(g_levelOverflow, t, 1);
    }
}
// Replace the level's integer in a text ("Lv.14", "IN 14", "14") with the exact constant ("14.1"), keeping any prefix.
static bool lvHas(const char* s, const char* w) {
    size_t n = strlen(w);
    if (!n) return true;
    for (const char* p = s; *p; ++p) {
        size_t i = 0;
        while (i < n && p[i] && p[i] == w[i]) i++;
        if (i == n) return true;
    }
    return false;
}
static bool lvReplaceInt(const char* in, int level, const char* dec, char* out, int cap) {
    const char* run = nullptr;
    const char* runEnd = nullptr;
    for (const char* p = in; *p;) {
        if (*p >= '0' && *p <= '9') {
            const char* q = p;
            int v = 0;
            while (*q >= '0' && *q <= '9') {
                v = v * 10 + (*q - '0');
                if (v > 100000) break;
                q++;
            }
            if (v == level) {
                run = p;
                runEnd = q;
                break;
            }
            p = q;
        } else {
            p++;
        }
    }
    if (!run) return false;
    int pre = (int)(run - in);
    int decLen = (int)strlen(dec);
    int postLen = (int)strlen(runEnd);
    if (pre + decLen + postLen + 1 > cap) return false;
    char* o = out;
    for (int i = 0; i < pre; i++) *o++ = in[i];
    for (int i = 0; i < decLen; i++) *o++ = dec[i];
    for (int i = 0; i < postLen; i++) *o++ = runEnd[i];
    *o = 0;
    return true;
}
static void lvApplyTree(Obj* t, int level, const char* dec) {
    if (!alive(t)) return;
    Obj* stack[48];
    int sp = 0;
    stack[sp++] = t;
    while (sp) {
        Obj* c = stack[--sp];
        Obj* go = gameObject(c);
        if (alive(go)) {
            Obj* tx = getComponent(go, textClass());
            if (alive(tx)) {
                Il2CppString* cur = textStr(tx);
                char b[64];
                if (cur && utf8(cur, b, sizeof b) > 0) {
                    if (!lvHas(b, dec)) {
                        char nb[80];
                        if (lvReplaceInt(b, level, dec, nb, sizeof nb)) setText(tx, nb);
                    }
                    if (g_levelOverflow) callm<void>(g_levelOverflow, tx, 1);
                }
            }
        }
        int nc = childCount(c);
        for (int i = 0; i < nc && sp < 48; i++) {
            Obj* k = childAt(c, i);
            if (alive(k)) stack[sp++] = k;
        }
    }
}
// The in-chart bottom-right level ("Lv.14") shows the integer; put the exact constant there once the save lookup is ready.
static void applyLevelConstant(Obj* ui) {
    if (!g_cfg.levelFullChart || !alive(ui)) return;
    if (ui != g_constUI.get()) {
        g_constUI.clear();
        g_constUI.set(ui);
        g_constOk = false;
        g_constTry = 0;
        g_constLevel = -1;
        g_constWant[0] = 0;
    }
    if (!g_constOk) {
        if (g_constTry >= 40) return;
        g_constTry++;
        float k = 0;
        if (!(currentChartConstant(&k) && k > 0)) return;
        g_constOk = true;
        g_constLevel = (int)k;
        snprintf(g_constWant, sizeof g_constWant, "%.1f", k);
    }
    if (g_constLevel < 0 || !g_constWant[0]) return;
    Obj* sl = g_levelUISongsLevel >= 0 ? fld<Obj*>(ui, g_levelUISongsLevel) : nullptr;
    if (!alive(sl)) return;
    lvApplyTree(rt(sl), g_constLevel, g_constWant);
}
static void hideScoreCorner(Obj* sc) {
    unsigned mask = (g_cfg.hideScore ? HIDE_SCORE : 0) | (g_cfg.hideCombo ? HIDE_COMBO : 0);
    hideIn(sc, g_hideSC, mask);
    if (sc != g_hideFor.get()) {  // a new level: LevelUICont looked up once
        g_hideFor.clear();
        g_hideFor.set(sc);
        g_levelUI.clear();
        if (!g_LevelUI) g_LevelUI = findClass("", "LevelUICont");
        Obj* ui = g_LevelUI ? findObjectOfType(g_LevelUI) : nullptr;
        if (ui) {
            g_levelUI.set(ui);
            scanLevelParts(ui);
        } else {
            for (Handle& h : g_levelParts) h.clear();
            g_levelPartN = 0;
        }
    }
    Obj* ui = (Obj*)g_levelUI.get();
    if (alive(ui)) {
        hideIn(ui, g_hideUI, mask | (g_cfg.hideLevel ? HIDE_LEVEL : 0));
        if (g_cfg.hideLevel) hideLevelParts();
        else widenLevelParts();
    }
}
static Handle g_offSc, g_offRoot, g_offGroup, g_offPtr, g_offText, g_offSeg[4], g_offTick;
static Handle g_offMsRoot, g_offMsGroup;  // the delay text alone at the bottom (the bar stays under the combo)
static void hideOwnHud() {
    if (g_cfg.hideScore) {
        Obj* acc = (Obj*)g_acc.get();
        if (alive(acc)) setEnabled(acc, false);
    }
    if (g_cfg.hideCombo) {
        Obj* j = (Obj*)g_judge.get();
        if (alive(j)) setEnabled(j, false);
        Obj* roots[3] = {(Obj*)g_judgeRoot.get(), (Obj*)g_offRoot.get(), (Obj*)g_offMsRoot.get()};
        for (Obj* root : roots)
            if (alive(root)) setActive(gameObject(root), false);
    }
}

// ---- 判定偏移条 + EARLY / LATE, under the combo (and under the judgement counts when they are on) ----
// A bar over the game's windows (Bad .. Good .. Perfect .. Critical, early on the left), in the judgement colours (a
// skin's colorPerfect / colorGood when one is on), and a pointer that springs to each hit's offset: a damped spring
// (fast, a hint of overshoot, so the move reads as a curve), with a 2 ms dead band so near-identical hits leave it
// still. Taps and hold heads only (drags / flicks have no timing). The hits come from critical.cpp, which sees every
// tap the update is about to judge.
static int g_offPosShown = -1, g_offMsPosShown = -1;
static float g_offW = 0, g_offBarH = 3, g_offBarY = 0;
static float g_win[4] = {-1, -1, -1, -1};  // the windows the bar is laid out for
static bool g_winCrit = false, g_winSkin = false;
static float g_px = 0, g_pv = 0, g_pTarget = 0;  // pointer: shown offset, velocity, target (seconds; + = early)
static bool g_pMoving = false;
static Color g_pCol{1, 1, 1, 1};
static float g_pColT = 9;               // time since the pointer took a judgement's colour
static float g_txtT = 9, g_groupA = -1, g_msGroupA = -1;  // EARLY / LATE age; the group alpha last set
static Obj* g_recent[64];                // taps / holds already reported (a flagged tap can stay a frame)
static int g_recentI = 0;
static float g_hits[16];
static int g_hitN = 0;

void hudOffsetHit(Obj* note, float offset) {
    if (!g_cfg.offsetBar && !g_cfg.offsetMs) return;
    for (Obj* r : g_recent)
        if (r == note) return;
    g_recent[g_recentI++ & 63] = note;
    if (g_hitN < 16) g_hits[g_hitN++] = offset;
}

static int gradeOf(float off) {  // 0 Critical, 1 Perfect, 2 Good, 3 Bad, -1 outside (a miss: not shown)
    float t = off < 0 ? -off : off;
    return t <= g_win[0] ? 0 : t < g_win[1] ? 1 : t < g_win[2] ? 2 : t < g_win[3] ? 3 : -1;
}
static Color gradeColor(int g) {
    Color sk[2];
    bool skin = skinLineColors(sk);
    if (g == 3) return rgb(0xE8826E);
    if (g == 2) return skin ? sk[1] : rgb(0xB4E1FF);
    if (skin) return sk[0];
    if (critEnabled()) return rgb(g == 0 ? 0xFFF08A : 0xFFCB7A);
    return rgb(0xFFECA0);
}
static float easeOut3(float u) {
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    return 1 - (1 - u) * (1 - u) * (1 - u);
}

// The bar is one texture, made again when the windows or colours change: the zones' colours blend into each other
// (smoothstep across each boundary, over a third of the narrower zone beside it) and both ends are round (a capsule
// mask, anti-aliased). Its pixel size keeps the bar's aspect, so the round ends stay round.
static struct {
    bool looked, ok;
    Il2CppClass *C32, *Img;
    Il2CppClass* Tex2D;
    const MethodInfo *ctor, *setPx, *apply, *wrap, *spCreate, *imgSprite;
} GB;
static Handle g_barTex, g_barSprite;
static void gbLook() {
    if (GB.looked) return;
    GB.looked = true;
    GB.Tex2D = findClass("UnityEngine", "Texture2D");
    GB.C32 = findClass("UnityEngine", "Color32");
    GB.Img = findClass("UnityEngine.UI", "Image");
    Il2CppClass* Tex = findClass("UnityEngine", "Texture");
    Il2CppClass* Sp = findClass("UnityEngine", "Sprite");
    GB.ctor = GB.Tex2D ? findMethod(GB.Tex2D, ".ctor", 2, IL2CPP_TYPE_I4) : nullptr;
    GB.setPx = GB.Tex2D ? findMethod(GB.Tex2D, "SetPixels32", 1) : nullptr;
    GB.apply = GB.Tex2D ? findMethod(GB.Tex2D, "Apply", 0) : nullptr;
    GB.wrap = Tex ? findMethod(Tex, "set_wrapMode", 1) : nullptr;
    GB.spCreate = Sp ? findMethod(Sp, "Create", 7) : nullptr;
    GB.imgSprite = GB.Img ? findMethod(GB.Img, "set_sprite", 1) : nullptr;
    GB.ok = GB.Tex2D && GB.C32 && GB.ctor && GB.setPx && GB.apply && GB.spCreate && GB.imgSprite;
    LOG("hud: timing bar gradient %s", GB.ok ? "on" : "OFF (texture methods missing, plain colours)");
}
static float smooth01(float u) {
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    return u * u * (3 - 2 * u);
}
static void offLayout() {
    Obj* bar = (Obj*)g_offSeg[0].get();
    if (!alive(bar)) return;
    bool critShown = critEnabled() && !skinActive();
    // zones from the centre out: their outer edges and colours
    float edge[4];
    Color col[4];
    int nz = 0;
    if (critShown) edge[nz] = g_win[0], col[nz++] = gradeColor(0);
    edge[nz] = g_win[1], col[nz++] = gradeColor(1);
    edge[nz] = g_win[2], col[nz++] = gradeColor(2);
    edge[nz] = g_win[3], col[nz++] = gradeColor(3);
    gbLook();
    if (!GB.ok) {  // no textures: the bar in the Perfect colour at least
        Color c = col[critShown ? 1 : 0];
        setColor(bar, Color{c.r, c.g, c.b, 0.85f});
        return;
    }
    const int H = 16;
    int W = (int)(H * g_offW / g_offBarH + 0.5f);
    if (W < 64) W = 64;
    if (W > 2048) W = 2048;
    Il2CppArray* px = newArray(GB.C32, (uintptr_t)(W * H));
    if (!px) return;
    uint8_t* p = (uint8_t*)arrayData(px);
    float r = H * 0.5f, b = g_win[3];
    for (int x = 0; x < W; x++) {
        // the colour at this offset
        float xc = (x + 0.5f) / W * 2 - 1, t = (xc < 0 ? -xc : xc) * b;
        int z = 0;
        while (z < nz - 1 && t >= edge[z]) z++;
        Color c = col[z];
        for (int k = 0; k < nz - 1; k++) {  // near a boundary: blend the two zones
            float B = edge[k], wIn = B - (k ? edge[k - 1] : 0), wOut = edge[k + 1] - B;
            float hw = (wIn < wOut ? wIn : wOut) * 0.33f;
            if (hw <= 0 || t < B - hw || t > B + hw) continue;
            float u = smooth01((t - (B - hw)) / (2 * hw));
            Color a = col[k], o = col[k + 1];
            c = Color{a.r + (o.r - a.r) * u, a.g + (o.g - a.g) * u, a.b + (o.b - a.b) * u, 1};
        }
        // the round ends: distance outside the capsule's straight part
        float fx = x + 0.5f, dx = fx < r ? r - fx : fx > W - r ? fx - (W - r) : 0;
        for (int y = 0; y < H; y++) {
            float dy = (y + 0.5f) - r, d = __builtin_sqrtf(dx * dx + dy * dy);
            float a = r - d + 0.5f;
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            uint8_t* q = p + (y * W + x) * 4;
            q[0] = (uint8_t)(c.r * 255 + 0.5f);
            q[1] = (uint8_t)(c.g * 255 + 0.5f);
            q[2] = (uint8_t)(c.b * 255 + 0.5f);
            q[3] = (uint8_t)(a * 0.88f * 255 + 0.5f);
        }
    }
    Obj* oldTex = (Obj*)g_barTex.get();
    Obj* oldSp = (Obj*)g_barSprite.get();
    Obj* tex = il2cpp_object_new(GB.Tex2D);
    callm<void>(GB.ctor, tex, W, H);
    if (GB.wrap) callm<void>(GB.wrap, tex, 1);  // clamp: no bleeding between the two ends
    callm<void>(GB.setPx, tex, px);
    callm<void>(GB.apply, tex);
    Obj* sp = callm<Obj*>(GB.spCreate, tex, Rect{0, 0, (float)W, (float)H}, Vec2{0.5f, 0.5f}, 100.f, 0u, 0, Vec4{0, 0, 0, 0});
    callm<void>(GB.imgSprite, bar, sp);
    setColor(bar, Color{1, 1, 1, 1});
    g_barTex.set(tex);
    g_barSprite.set(sp);
    if (alive(oldSp)) destroy(oldSp);  // the last layout's (ours, referenced by nothing else now)
    if (alive(oldTex)) destroy(oldTex);
}

static void offBuild(Obj* sc) {
    Obj* old = (Obj*)g_offRoot.get();
    if (alive(old)) destroy(gameObject(old));  // ours: a former combo child or a bottom overlay
    Obj* oldMs = (Obj*)g_offMsRoot.get();
    if (alive(oldMs)) destroy(gameObject(oldMs));
    g_offSc.set(sc);
    g_offRoot.clear();
    g_offMsRoot.clear();
    g_offMsGroup.clear();
    g_offPtr.clear();
    g_offText.clear();
    g_offTick.clear();
    for (Handle& h : g_offSeg) h.clear();
    for (Obj*& r : g_recent) r = nullptr;
    g_hitN = 0;
    g_px = g_pv = g_pTarget = 0;
    g_pMoving = true;
    g_pColT = g_txtT = 9;
    g_groupA = g_msGroupA = -1;
    g_win[0] = -1;
    Obj* label = fld<Obj*>(sc, S.comboLabel);
    Rect r;
    if (!alive(label) || !rectOf(rt(label), &r)) return;
    int fs = comboBaseFont(label);
    if (fs < 12) fs = 24;
    Obj* score = fld<Obj*>(sc, S.scoreText);
    float ratio = alive(score) ? lineRatio(score) : 1.15f;
    int a = textAlignment(label), row = a / 3, col = a % 3;
    float gh = fs * ratio, top = row == 0 ? r.h : row == 1 ? (r.h + gh) / 2 : gh;
    bool judgeBottom = g_cfg.judgeShow && !g_cfg.hideScore && g_cfg.hudPos == 1;
    // under the label's glyphs, and under the judgement counts (a line fs tall, box 1.5 fs) when they sit there too
    float y = top - gh - (g_cfg.judgeShow && !g_cfg.hideScore && !judgeBottom ? fs * 1.5f : 0) - fs * 0.15f;
    float ax = col * 0.5f;
    g_offW = fs * 10.f;
    g_offBarH = fs * 0.16f < 3 ? 3 : fs * 0.16f;
    bool bottom = g_cfg.hudPos == 1;
    Obj* root;
    if (bottom) {
        // an overlay of its own, 2/3 down the screen (well clear of the bottom edge)
        Obj* canvas = overlayCanvas("PhilotOffset", 600);
        g_offRoot.set(canvas);
        root = newUI("holder", canvas);
        place(root, Vec2{0.5f, 0}, Vec2{0.5f, 0.5f}, Vec2{0, canvasH() / 3.f}, Vec2{g_offW, fs * 2.6f});
    } else {
        root = newUI("PhilotOffset", rt(label));
        place(root, Vec2{ax, 0}, Vec2{ax, 1}, Vec2{0, y}, Vec2{g_offW, fs * 2.6f});
        g_offRoot.set(root);
    }
    g_offGroup.set(addCanvasGroup(gameObject(root)));
    setScale(root, g_cfg.offsetSize / 100.f);  // 偏移条大小 (top: grows downward; bottom: around its centre)
    Vec2 barAnchor = bottom ? Vec2{0.5f, 0.5f} : Vec2{0.5f, 1};
    float textY = bottom ? fs * 1.15f : -fs * 0.5f;  // bottom: the delay reads above the bar
    if (g_cfg.offsetBar) {
        g_offBarY = bottom ? 0 : -fs * 0.55f;
        // the bar: one image, its gradient sprite made by offLayout
        Obj* s = image(root, "bar", SPR_SOLID, Color{1, 1, 1, 0}, barAnchor, Vec2{0, g_offBarY}, Vec2{g_offW, g_offBarH});
        place(rt(s), barAnchor, Vec2{0.5f, 0.5f}, Vec2{0, g_offBarY}, Vec2{g_offW, g_offBarH});
        g_offSeg[0].set(s);
        float tw = fs * 0.1f < 2 ? 2 : fs * 0.1f;
        Obj* tick = image(root, "centre", SPR_ROUND, Color{1, 1, 1, 0.75f}, barAnchor, Vec2{0, g_offBarY},
                          Vec2{tw, g_offBarH * 2.4f}, tw * 0.5f);
        place(rt(tick), barAnchor, Vec2{0.5f, 0.5f}, Vec2{0, g_offBarY}, Vec2{tw, g_offBarH * 2.4f});
        g_offTick.set(tick);
        Vec2 ps{fs * 0.22f, fs * 0.95f};
        Obj* p = image(root, "pointer", SPR_ROUND, rgb(0xFFFFFF), barAnchor, Vec2{0, g_offBarY}, ps, ps.x * 0.5f);
        place(rt(p), barAnchor, Vec2{0.5f, 0.5f}, Vec2{0, g_offBarY}, ps);
        g_offPtr.set(p);
        if (!bottom) textY = g_offBarY - fs * 1.05f;
    }
    if (g_cfg.offsetMs) {
        int ts = (int)(fs * 0.8f + 0.5f);
        Obj* msRoot = root;
        Vec2 msAnchor = barAnchor;
        float msY = textY;
        if (msAtBottom() && !bottom) {
            // the delay alone at the bottom, its own overlay while the bar stays under the combo
            Obj* canvas = overlayCanvas("PhilotOffsetMs", 600);
            g_offMsRoot.set(canvas);
            msRoot = newUI("holder", canvas);
            place(msRoot, Vec2{0.5f, 0}, Vec2{0.5f, 0.5f}, Vec2{0, bottomY() + (judgeBottom ? fs * 0.95f : 0)},
                  Vec2{g_offW, fs * 2.6f});
            g_offMsGroup.set(addCanvasGroup(gameObject(msRoot)));
            msAnchor = Vec2{0.5f, 0.5f};
            msY = 0;
        }
        Obj* t = text(msRoot, "", ts, Color{1, 1, 1, 0}, MiddleCenter, true, msAnchor, Vec2{0.5f, 0.5f}, Vec2{0, msY},
                      Vec2{fs * 9.f, ts * 1.5f});
        setTextFont(t, textFont(label));
        g_offText.set(t);
    }
    g_offPosShown = g_cfg.hudPos;
    g_offMsPosShown = g_cfg.hudPos;
    LOG("hud: timing bar %s (size %d%%, %s), exact delay %s, under a %d px combo label (align %d)",
        g_cfg.offsetBar ? "on" : "off", g_cfg.offsetSize, bottom ? "bottom" : "top", g_cfg.offsetMs ? "on" : "off", fs, a);
}

static void offTick(Obj* sc) {
    if (!g_cfg.offsetBar && !g_cfg.offsetMs) return;
    if (sc != g_offSc.get() || g_cfg.hudPos != g_offPosShown || g_cfg.hudPos != g_offMsPosShown ||
        (g_cfg.judgeShow && !g_cfg.hideScore && g_cfg.hudPos != g_judgePosShown))
        offBuild(sc);
    Obj* root = (Obj*)g_offRoot.get();
    if (!alive(root)) {
        g_hitN = 0;
        return;
    }
    float dt = unscaledDt();
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 0) dt = 0;
    // windows (course mode changes them every frame by a hair) and colours (critical / skin switched)
    float w[4];
    critWindows(&w[0], &w[1], &w[2], &w[3]);
    bool crit = critEnabled(), skin = skinActive();
    bool relayout = crit != g_winCrit || skin != g_winSkin;
    // (2 ms: course mode moves the windows with the frame time; the texture is not remade for every hair)
    for (int i = 0; i < 4; i++) relayout = relayout || w[i] - g_win[i] > 0.002f || g_win[i] - w[i] > 0.002f;
    if (relayout) {
        for (int i = 0; i < 4; i++) g_win[i] = w[i];
        g_winCrit = crit;
        g_winSkin = skin;
        offLayout();
    }
    // this frame's hits: the pointer goes to their mean, the text shows the worst of them
    if (g_hitN) {
        float sum = 0, textOff = 0;
        int n = 0, worst = -1;
        for (int i = 0; i < g_hitN; i++) {
            int g = gradeOf(g_hits[i]);
            if (g < 0) continue;
            sum += g_hits[i];
            n++;
            if (g > worst) worst = g, textOff = g_hits[i];
        }
        g_hitN = 0;
        if (n) {
            float mean = sum / n, d = mean - g_pTarget;
            if (d > 0.002f || d < -0.002f) {  // dead band: a near-identical hit does not nudge the pointer
                g_pTarget = mean;
                g_pMoving = true;
            }
            g_pCol = gradeColor(gradeOf(mean));
            g_pColT = 0;
            bool say = g_cfg.offsetMs;
            Obj* t = (Obj*)g_offText.get();
            if (say && alive(t)) {
                bool early = textOff > 0;
                char buf[40];
                if (g_cfg.offsetMs) {
                    float ms = textOff * 1000.f;
                    float ams = ms < 0 ? -ms : ms;
                    if (ams < 0.5f) snprintf(buf, sizeof buf, "0ms");
                    else snprintf(buf, sizeof buf, "%s %.0fms", early ? "EARLY" : "LATE", ams);
                } else {
                    snprintf(buf, sizeof buf, "%s", early ? "EARLY" : "LATE");
                }
                setText(t, buf);
                g_txtT = 0;
                setColor(t, rgb(early ? 0x8FD3FF : 0xFF9E7A));
            }
        }
    }
    // the pointer: a damped spring toward the target (two half steps on a long frame keep it stable)
    Obj* p = (Obj*)g_offPtr.get();
    if (alive(p)) {
        if (g_pMoving) {
            const float w0 = 34.f, zeta = 0.68f;
            int steps = dt > 0.017f ? 2 : 1;
            float h = dt / steps;
            for (int s = 0; s < steps; s++) {
                float acc = w0 * w0 * (g_pTarget - g_px) - 2 * zeta * w0 * g_pv;
                g_pv += acc * h;
                g_px += g_pv * h;
            }
            float e = g_pTarget - g_px;
            if (e < 0.00005f && e > -0.00005f && g_pv < 0.002f && g_pv > -0.002f) {
                g_px = g_pTarget;
                g_pv = 0;
                g_pMoving = false;
            }
            float lim = g_win[3] > 0 ? g_win[3] : 0.22f, x = g_px > lim ? lim : g_px < -lim ? -lim : g_px;
            // early on the left
            setPos(rt(p), Vec2{-x / lim * (g_offW / 2), g_offBarY});
        }
        if (g_pColT < 0.6f) {  // the hit's colour, back to white
            g_pColT += dt;
            float u = easeOut3(g_pColT / 0.6f);
            setColor(p, Color{g_pCol.r + (1 - g_pCol.r) * u, g_pCol.g + (1 - g_pCol.g) * u, g_pCol.b + (1 - g_pCol.b) * u, 1});
        }
    }
    // EARLY / LATE: pops in (scale 1.25 -> 1), stays, fades out
    Obj* t = (Obj*)g_offText.get();
    if (alive(t) && g_txtT < 0.8f) {
        g_txtT += dt;
        float s = 1 + 0.25f * (1 - easeOut3(g_txtT / 0.12f));
        setScale(rt(t), s);
        float a = g_txtT < 0.45f ? 1.f : 1 - (g_txtT - 0.45f) / 0.3f;
        Color c = getColor(t);
        setColor(t, Color{c.r, c.g, c.b, a < 0 ? 0 : a});
    }
    // with the HUD: the combo label's fade (the game fades the corner in at the start)
    Obj* label = fld<Obj*>(sc, S.comboLabel);
    float ga = alive(label) ? getColor(label).a : 1;
    Obj* grp = (Obj*)g_offGroup.get();
    if (alive(grp) && ga != g_groupA) {
        setGroupAlpha(grp, ga);
        g_groupA = ga;
    }
    Obj* mgrp = (Obj*)g_offMsGroup.get();
    if (alive(mgrp) && ga != g_msGroupA) {
        setGroupAlpha(mgrp, ga);
        g_msGroupA = ga;
    }
}

// The bottom overlays are not children of the score corner, so they do not follow its pause fade: copy the combo
// label's visibility (the same signal the top HUD follows).
static void syncBottomHud(bool visible) {
    if (g_cfg.hudPos != 1) return;
    if (practiceHudPaused()) visible = false;  // the bottom overlays are not the corner's children: pause must hide them too
    Obj* roots[3] = {(Obj*)g_judgeRoot.get(), (Obj*)g_offRoot.get(), (Obj*)g_offMsRoot.get()};
    for (Obj* root : roots)
        if (alive(root)) setActive(gameObject(root), visible);
}

static Handle g_fpsSc;                       // the ScoreControl of the level the counter belongs to
static Handle g_fpsRoot, g_fpsText;          // our own overlay canvas + its "FPS n" Text
static const MethodInfo *g_fpsGet, *g_fpsSet;  // UnityEngine.Application.targetFrameRate
static bool g_fpsApiTried = false, g_fpsOrigSaved = false;
static int g_fpsOrig = 0, g_fpsApplied = 0;
static uint64_t g_fpsT0 = 0;
static int g_fpsFrames = 0, g_fpsValue = -1;

static void fpsApi() {
    if (g_fpsApiTried) return;
    g_fpsApiTried = true;
    Il2CppClass* app = findClass("UnityEngine", "Application");
    if (app) {
        g_fpsGet = findMethod(app, "get_targetFrameRate", 0);
        g_fpsSet = findMethod(app, "set_targetFrameRate", 1);
    }
    LOG("hud: frame-rate API %s", g_fpsSet ? "ok" : "missing");
}

// Keep the game's own rate when the switch is off; apply ours every frame so scene loads / menu code cannot reset it.
static void fpsApplyLimit() {
    fpsApi();
    if (!g_fpsSet) return;
    if (g_cfg.fpsLimit > 0) {
        if (!g_fpsOrigSaved) {
            g_fpsOrig = g_fpsGet ? callm<int>(g_fpsGet) : 0;
            g_fpsOrigSaved = true;
            LOG("hud: original target frame rate %d", g_fpsOrig);
        }
        if (g_fpsApplied != g_cfg.fpsLimit) {
            LOG("hud: target frame rate %d", g_cfg.fpsLimit);
            g_fpsApplied = g_cfg.fpsLimit;
        }
        callm<void>(g_fpsSet, g_cfg.fpsLimit);
    } else if (g_fpsApplied) {
        LOG("hud: target frame rate restored to %d", g_fpsOrig);
        callm<void>(g_fpsSet, g_fpsOrig);
        g_fpsApplied = 0;
    }
}

static void fpsLevel(Obj* sc) {
    if (g_fpsSc.get() == sc) return;
    g_fpsSc.set(sc);
    g_fpsT0 = 0;
    g_fpsFrames = 0;
    g_fpsValue = -1;
    Obj* t = (Obj*)g_fpsText.get();
    if (alive(t)) setText(t, "FPS --");
}

static void fpsEnsureOverlay() {
    if (alive((Obj*)g_fpsRoot.get())) return;
    Obj* c = overlayCanvas("PhilotFps", 650);
    if (!alive(c)) return;
    g_fpsRoot.set(c);
    g_fpsText.set(text(c, "FPS --", 26, rgb(0xFFFFFF), UpperLeft, true, Vec2{0, 1}, Vec2{0, 1}, Vec2{24, -96},
                            Vec2{240, 40}));
    LOG("hud: fps overlay built");
}

static void fpsFrame(void*) {
    configLoad();
    fpsApplyLimit();
    Obj* sc = (Obj*)g_fpsSc.get();
    bool show = g_cfg.fpsShow && alive(sc) && activeInHierarchy(gameObject(sc)) && !practiceHudPaused();
    if (show) {
        fpsEnsureOverlay();
        if (!g_fpsT0) {
            g_fpsT0 = perfNow();
            g_fpsFrames = 0;
        }
        g_fpsFrames++;
        uint64_t now = perfNow();
        if (g_fpsT0 && now > g_fpsT0 && now - g_fpsT0 >= 400000000ull) {
            int v = (int)((double)g_fpsFrames * 1e9 / (double)(now - g_fpsT0) + 0.5);
            g_fpsT0 = now;
            g_fpsFrames = 0;
            if (v != g_fpsValue) {
                g_fpsValue = v;
                char b[32];
                snprintf(b, sizeof b, "FPS %d", v);
                Obj* t = (Obj*)g_fpsText.get();
                if (alive(t)) setText(t, b);
            }
        }
    } else {
        g_fpsT0 = 0;
        g_fpsFrames = 0;
    }
    Obj* root = (Obj*)g_fpsRoot.get();
    if (alive(root)) {
        bool on = activeInHierarchy(gameObject(root));
        if (on != show) setActive(gameObject(root), show);
    }
}

static void hudFrame(void*) {
    // WillRender keeps running while the level is paused (ScoreControl.Update may not): the bottom overlays must
    // still hide behind the pause menu, exactly like the game corner does.
    if (g_cfg.hudPos != 1) return;
    Obj* sc = (Obj*)g_sc.get();
    bool visible = !g_cfg.hideCombo;
    if (alive(sc)) {
        Obj* label = fld<Obj*>(sc, S.comboLabel);
        visible = visible && uiAlphaOf(label) > 0.01f;
    }
    syncBottomHud(visible);
}
// 自定义 COMBO: the word under the combo count ("COMBO" by default). ScoreControl.Update writes "COMBO" only
// from 3 combo on and clears the label below that, so an empty label must stay empty (no COMBO at 0..2 combo).
static void comboWordTick(Obj* sc) {
    if (!sc || S.comboLabel < 0) return;
    Obj* label = fld<Obj*>(sc, S.comboLabel);
    if (!alive(label)) return;
    if ((Obj*)g_comboSizedLabel.get() != label) {
        g_comboSizedLabel.set(label);
        g_comboBaseSize = textFontSize(label);
        if (g_comboBaseSize <= 0) g_comboBaseSize = 26;
        setTextWrap(label, false);
    }
    int pct = g_cfg.comboSize;
    if (pct < 50) pct = 50;
    if (pct > 200) pct = 200;
    int wantSize = g_comboBaseSize * pct / 100;
    if (wantSize < 1) wantSize = 1;
    if (textFontSize(label) != wantSize) setTextSize(label, wantSize);
    Il2CppString* cur = textStr(label);
    if (!cur || il2cpp_string_length(cur) == 0) return;  // below 3 combo: the game hides the word itself
    const char* want = g_cfg.comboText[0] ? g_cfg.comboText : "COMBO";
    char b[160] = {0};
    utf8(cur, b, sizeof b);
    if (strcmp(b, want) != 0) setText(label, want);
}

static void hk_SC_Update(Obj* self, const MethodInfo* m) {
    orig_SC_Update(self, m);
    PerfScope ps(PF_HUD);
    configLoad();
    fpsLevel(self);
    comboWordTick(self);
    // online bridge first: it must see every level even when the HUD extras are all off
    {
        int p = fld<int>(self, S.perfect), g = fld<int>(self, S.good);
        int b = fld<int>(self, S.bad), mi = fld<int>(self, S.miss);
        Obj* li = fld<Obj*>(self, S.levelInfo);
        int notes = li ? fld<int>(li, S.liNotes) : 0;
        int score = (int)(fld<float>(self, S.scoreValue) + 0.5f) + (critEnabled() ? critCount() : 0);
        onlineOnScore(p, g, b, mi, score, notes);
    }
    offTick(self);
    Obj* label = fld<Obj*>(self, S.comboLabel);
    bool hudVisible = uiAlphaOf(label) > 0.01f;
    bool hideScore = g_cfg.hideScore, hideCombo = g_cfg.hideCombo;
    hideScoreCorner(self);  // scan the chart-level text even when nothing is hidden
    applyLevelConstant((Obj*)g_levelUI.get());
    hideOwnHud();
    if (hideScore && hideCombo && !g_cfg.cpsShow && !g_cfg.timeShow) return;  // no accuracy line / counts to keep up
    syncBottomHud(hideCombo ? false : hudVisible);
    if (!g_cfg.judgeShow) {  // turned off while the level runs: drop our line at once
        Obj* oldJudge = (Obj*)g_judge.get();
        if (alive(oldJudge)) destroy(gameObject(oldJudge));
        Obj* oldRoot = (Obj*)g_judgeRoot.get();
        if (alive(oldRoot)) destroy(gameObject(oldRoot));
        g_judge.clear();
        g_judgeRoot.clear();
    }
    bool crit = critEnabled();
    bool showAcc = g_cfg.accShow || g_cfg.fullStart;
    if (!showAcc && !g_cfg.judgeShow && !crit && !g_cfg.cpsShow && !g_cfg.timeShow) {
        hideOwnHud();
        return;
    }
    if (self != g_sc.get() || (g_cfg.judgeShow && g_cfg.hudPos != g_judgePosShown) || (showAcc && !g_acc.h) ||
        (g_cfg.cpsShow && !g_cps.h) || (g_cfg.timeShow && !g_time.h) || (!g_cfg.cpsShow && g_cps.h) ||
        (!g_cfg.timeShow && g_time.h))
        build(self);  // a new level (or a retry / moved counts, or CPS / time switched)
    Obj* acc = (Obj*)g_acc.get();
    Obj* judge = (Obj*)g_judge.get();
    Il2CppString* scoreStr = (crit || g_cfg.fullStart) ? shownScore(self, crit) : nullptr;
    bool swapped = showAcc && g_cfg.accSwap && alive(acc);
    if (scoreStr && !swapped) setTextStr(fld<Obj*>(self, S.scoreText), scoreStr);
    if (showAcc && alive(acc)) updateAcc(self, acc, scoreStr);
    if (g_cfg.judgeShow && alive(judge)) updateJudge(self, judge, crit);
    if (g_cfg.cpsShow && alive((Obj*)g_cps.get())) updateCps(self, (Obj*)g_cps.get());
    if (g_cfg.timeShow && alive((Obj*)g_time.get())) updateTime((Obj*)g_time.get());
}

bool hudInstall() {
    configLoad();
    Il2CppClass* Score = findClass("", "ScoreControl");
    Il2CppClass* LI = findClass("", "LevelInformation");
    if (!Score || !LI) return false;
    S.levelInfo = fieldOffset(Score, "levelInformation");
    S.perfect = fieldOffset(Score, "perfect");
    S.good = fieldOffset(Score, "good");
    S.bad = fieldOffset(Score, "bad");
    S.miss = fieldOffset(Score, "miss");
    S.scoreText = fieldOffset(Score, "score");
    S.comboLabel = fieldOffset(Score, "comboText");
    S.liNotes = fieldOffset(LI, "numOfNotes");
    S.scoreValue = fieldOffset(Score, "_score");
    S.maxCombo = fieldOffset(Score, "maxcombo");
    const int must[] = {S.levelInfo, S.perfect, S.good, S.bad, S.miss, S.scoreText, S.comboLabel, S.liNotes,
                        S.scoreValue};
    for (int v : must)
        if (v < 0) return false;
    g_levelOverflow = textClass() ? findMethod(textClass(), "set_horizontalOverflow", 1) : nullptr;
    if (!g_LevelUI) g_LevelUI = findClass("", "LevelUICont");
    g_levelUISongsLevel = g_LevelUI ? fieldOffset(g_LevelUI, "songsLevel") : -1;
    orig_SC_Update = (VoidFn)hookMethod(findMethod(Score, "Update", 0), (void*)hk_SC_Update);
    if (!orig_SC_Update) return false;
    onEveryFrame(fpsFrame);  // the FPS counter / frame limit work even when the HUD extras below are unavailable
    onEveryFrame(hudFrame);
    return true;
}
