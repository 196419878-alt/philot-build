// Shared level hooks: ProgressControl.Start, NoteUpdateManager.Update and JudgeControl.Update drive the save
// sandbox (practice runs), the resume replay, practice mode, Critical Perfect and the in-level HUD.
#include "mod.h"

using namespace il2cpp;
using namespace unity;

ModConfig g_cfg;

void configLoad() {
    if (g_cfg.loaded) return;
    g_cfg.practice = prefGetInt("PhilotMod.practice", 0) != 0;
    g_cfg.practiceSpeed = prefGetInt("PhilotMod.practiceSpeed", 100);
    if (g_cfg.practiceSpeed < 5 || g_cfg.practiceSpeed > 200) g_cfg.practiceSpeed = 100;
    g_cfg.practiceLoop = prefGetInt("PhilotMod.practiceLoop", 0) != 0;
    g_cfg.practiceKeepPitch = prefGetInt("PhilotMod.practiceKeepPitch", 1) != 0;
    g_cfg.resumePreview = prefGetInt("PhilotMod.resumePreview", 1) != 0;
    g_cfg.resumePreviewTenths = prefGetInt("PhilotMod.resumePreviewTenths", 30);
    if (g_cfg.resumePreviewTenths < 0 || g_cfg.resumePreviewTenths > 30) g_cfg.resumePreviewTenths = 30;
    g_cfg.accShow = prefGetInt("PhilotMod.accShow", 0) != 0;
    g_cfg.fullStart = prefGetInt("PhilotMod.fullStart", 0) != 0;
    g_cfg.accMode = prefGetInt("PhilotMod.accMode", 0) == 1 ? 1 : 0;
    g_cfg.accSwap = prefGetInt("PhilotMod.accSwap", 0) != 0;
    g_cfg.judgeShow = prefGetInt("PhilotMod.judgeShow", 0) != 0;
    {
        int p = prefGetInt("PhilotMod.hudPos", -1);
        if (p < 0)
            p = prefGetInt("PhilotMod.judgePos", 0) == 1 || prefGetInt("PhilotMod.offsetPos", 0) == 1 ||
                        prefGetInt("PhilotMod.offsetMsPos", 0) == 1
                    ? 1
                    : 0;
        g_cfg.hudPos = p == 1 ? 1 : 0;
    }
    g_cfg.hideScore = prefGetInt("PhilotMod.hideScore", 0) != 0;
    {
        int c = prefGetInt("PhilotMod.hideCombo", -1);
        if (c < 0) {  // old combined "hide score and combo" switch: keep both parts hidden after the update
            g_cfg.hideCombo = g_cfg.hideScore;
            if (g_cfg.hideCombo) prefSetInt("PhilotMod.hideCombo", 1);
        } else {
            g_cfg.hideCombo = c != 0;
        }
    }
    g_cfg.hideLevel = prefGetInt("PhilotMod.hideLevel", 0) != 0;
    {
        int v = prefGetInt("PhilotMod.tapAssist", -1);
        if (v < 0) v = patchModeGet() == 1 ? 1 : 0;  // NPatch integrated defaults on; LSPatch/LSPosed off
        g_cfg.tapAssist = v != 0;
    }
    g_cfg.noBgSong = prefGetInt("PhilotMod.noBgSong", prefGetInt("PhilotMod.noBgFx", 0)) != 0;
    g_cfg.noBgChapter = prefGetInt("PhilotMod.noBgChapter", 0) != 0;
    g_cfg.noBgTitle = prefGetInt("PhilotMod.noBgTitle", 0) != 0;
    g_cfg.offsetBar = prefGetInt("PhilotMod.offsetBar", 0) != 0;
    {
        int s = prefGetInt("PhilotMod.offsetSize", 100);
        g_cfg.offsetSize = s < 50 ? 50 : s > 200 ? 200 : s;
    }

    g_cfg.offsetMs = prefGetInt("PhilotMod.offsetMs", 0) != 0;

    g_cfg.earlyLate = false;  // standalone EARLY / LATE hints removed (delay display keeps the ms text)
    g_cfg.earlyLatePerfect = false;
    {
        int f = prefGetInt("PhilotMod.practiceFlow", 100);
        g_cfg.practiceFlow = f < 50 ? 50 : f > 2000 ? 2000 : f;
    }
    g_cfg.fastLoad = prefGetInt("PhilotMod.fastLoad", 0) != 0;
    g_cfg.skip = prefGetInt("PhilotMod.skip", 1) != 0;
    g_cfg.critical = false;  // 区分大小 P removed: always off (the pref is no longer read)
    g_cfg.course = prefGetInt("PhilotMod.course", 0) != 0;
    g_cfg.lang = prefGetInt("PhilotMod.lang", 0) == 1 ? 1 : 0;
    g_cfg.panelLight = prefGetInt("PhilotMod.panelLight", 0) != 0;
    g_cfg.showCourse = prefGetInt("PhilotMod.showCourse", 1) != 0;
    g_cfg.showPractice = prefGetInt("PhilotMod.showPractice", 1) != 0;
    g_cfg.showOnline = prefGetInt("PhilotMod.showOnline", 0) != 0;
    g_cfg.fpsShow = prefGetInt("PhilotMod.fpsShow", 0) != 0;
    {
        int f = prefGetInt("PhilotMod.fpsLimit", 0);
        g_cfg.fpsLimit = (f == 30 || f == 60 || f == 90 || f == 120 || f == 144) ? f : 0;
    }
    g_cfg.resultAccBig = false;  // 结算页 分数/百分比 切换 removed
    g_cfg.rksFull = prefGetInt("PhilotMod.rksFull", 1) != 0;
    g_cfg.levelFull = prefGetInt("PhilotMod.levelFull", 1) != 0;
    g_cfg.levelFullSong = prefGetInt("PhilotMod.levelFullSong", g_cfg.levelFull ? 1 : 0) != 0;
    g_cfg.levelFullChart = prefGetInt("PhilotMod.levelFullChart", g_cfg.levelFull ? 1 : 0) != 0;
    g_cfg.percentFullSong = prefGetInt("PhilotMod.percentFullSong", 1) != 0;
    g_cfg.percentFullResult = prefGetInt("PhilotMod.percentFullResult", 1) != 0;
    g_cfg.songTopAcc = prefGetInt("PhilotMod.songTopAcc", 1) != 0;
    g_cfg.cpsShow = prefGetInt("PhilotMod.cpsShow", 0) != 0;
    g_cfg.timeShow = prefGetInt("PhilotMod.timeShow", 0) != 0;
    g_cfg.correctSound = prefGetInt("PhilotMod.correctSound", 0) != 0;
    g_cfg.skin = prefGetInt("PhilotMod.skin", 0) != 0;
    g_cfg.skinId = prefGetInt("PhilotMod.skinId", 0);
    if (prefGetString("PhilotMod.comboText", g_cfg.comboText, (int)sizeof g_cfg.comboText) <= 0 ||
        !g_cfg.comboText[0])
        snprintf(g_cfg.comboText, sizeof g_cfg.comboText, "COMBO");
    {
        int s = prefGetInt("PhilotMod.comboSize", 100);
        g_cfg.comboSize = s < 50 ? 50 : s > 200 ? 200 : s;
    }
    g_cfg.maskOn = prefGetInt("PhilotMod.maskOn", 0) != 0;
    {
        int m = prefGetInt("PhilotMod.maskPct", 25);
        g_cfg.maskPct = m < 0 ? 0 : m > 50 ? 50 : m;
    }
    int* vols[3] = {&g_cfg.volTap, &g_cfg.volDrag, &g_cfg.volFlick};
    const char* volKeys[3] = {"PhilotMod.volTap", "PhilotMod.volDrag", "PhilotMod.volFlick"};
    for (int i = 0; i < 3; i++) {
        int v = prefGetInt(volKeys[i], 100);
        *vols[i] = v < 0 ? 0 : v > 200 ? 200 : v;
    }
    if (g_cfg.skin) g_cfg.critical = false;  // skins have no Critical Perfect
    setFontLanguage(g_cfg.lang == 1);
    g_cfg.loaded = true;
}

void configSave() {
    prefSetInt("PhilotMod.practice", g_cfg.practice ? 1 : 0);
    prefSetInt("PhilotMod.practiceSpeed", g_cfg.practiceSpeed);
    prefSetInt("PhilotMod.practiceLoop", g_cfg.practiceLoop ? 1 : 0);
    prefSetInt("PhilotMod.practiceKeepPitch", g_cfg.practiceKeepPitch ? 1 : 0);
    prefSetInt("PhilotMod.resumePreview", g_cfg.resumePreview ? 1 : 0);
    prefSetInt("PhilotMod.resumePreviewTenths", g_cfg.resumePreviewTenths);
    prefSetInt("PhilotMod.accShow", g_cfg.accShow ? 1 : 0);
    prefSetInt("PhilotMod.fullStart", g_cfg.fullStart ? 1 : 0);
    prefSetInt("PhilotMod.accMode", g_cfg.accMode);
    prefSetInt("PhilotMod.accSwap", g_cfg.accSwap ? 1 : 0);
    prefSetInt("PhilotMod.judgeShow", g_cfg.judgeShow ? 1 : 0);
    prefSetInt("PhilotMod.hudPos", g_cfg.hudPos);
    prefSetInt("PhilotMod.judgePos", g_cfg.hudPos);
    prefSetInt("PhilotMod.hideScore", g_cfg.hideScore ? 1 : 0);
    prefSetInt("PhilotMod.hideCombo", g_cfg.hideCombo ? 1 : 0);
    prefSetInt("PhilotMod.hideLevel", g_cfg.hideLevel ? 1 : 0);
    prefSetInt("PhilotMod.tapAssist", g_cfg.tapAssist ? 1 : 0);
    prefSetInt("PhilotMod.noBgSong", g_cfg.noBgSong ? 1 : 0);
    prefSetInt("PhilotMod.noBgChapter", g_cfg.noBgChapter ? 1 : 0);
    prefSetInt("PhilotMod.noBgTitle", g_cfg.noBgTitle ? 1 : 0);
    prefSetInt("PhilotMod.offsetBar", g_cfg.offsetBar ? 1 : 0);
    prefSetInt("PhilotMod.offsetSize", g_cfg.offsetSize);
    prefSetInt("PhilotMod.offsetPos", g_cfg.hudPos);
    prefSetInt("PhilotMod.offsetMs", g_cfg.offsetMs ? 1 : 0);
    prefSetInt("PhilotMod.offsetMsPos", g_cfg.hudPos);
    prefSetInt("PhilotMod.earlyLate", g_cfg.earlyLate ? 1 : 0);
    prefSetInt("PhilotMod.earlyLatePerfect", g_cfg.earlyLatePerfect ? 1 : 0);
    prefSetInt("PhilotMod.practiceFlow", g_cfg.practiceFlow);
    prefSetInt("PhilotMod.fastLoad", g_cfg.fastLoad ? 1 : 0);
    prefSetInt("PhilotMod.skip", g_cfg.skip ? 1 : 0);
    prefSetInt("PhilotMod.critical", g_cfg.critical ? 1 : 0);
    prefSetInt("PhilotMod.course", g_cfg.course ? 1 : 0);
    prefSetInt("PhilotMod.lang", g_cfg.lang);
    prefSetInt("PhilotMod.panelLight", g_cfg.panelLight ? 1 : 0);
    prefSetInt("PhilotMod.showCourse", g_cfg.showCourse ? 1 : 0);
    prefSetInt("PhilotMod.showPractice", g_cfg.showPractice ? 1 : 0);
    prefSetInt("PhilotMod.showOnline", g_cfg.showOnline ? 1 : 0);
    prefSetInt("PhilotMod.fpsShow", g_cfg.fpsShow ? 1 : 0);
    prefSetInt("PhilotMod.fpsLimit", g_cfg.fpsLimit);
    prefSetInt("PhilotMod.resultAccBig", g_cfg.resultAccBig ? 1 : 0);
    prefSetInt("PhilotMod.rksFull", g_cfg.rksFull ? 1 : 0);
    prefSetStringRaw("PhilotMod.comboText", g_cfg.comboText);
    prefSetInt("PhilotMod.comboSize", g_cfg.comboSize);
    prefSetInt("PhilotMod.levelFull", g_cfg.levelFull ? 1 : 0);
    prefSetInt("PhilotMod.levelFullSong", g_cfg.levelFullSong ? 1 : 0);
    prefSetInt("PhilotMod.levelFullChart", g_cfg.levelFullChart ? 1 : 0);
    prefSetInt("PhilotMod.percentFullSong", g_cfg.percentFullSong ? 1 : 0);
    prefSetInt("PhilotMod.percentFullResult", g_cfg.percentFullResult ? 1 : 0);
    prefSetInt("PhilotMod.songTopAcc", g_cfg.songTopAcc ? 1 : 0);
    prefSetInt("PhilotMod.cpsShow", g_cfg.cpsShow ? 1 : 0);
    prefSetInt("PhilotMod.timeShow", g_cfg.timeShow ? 1 : 0);
    prefSetInt("PhilotMod.correctSound", g_cfg.correctSound ? 1 : 0);
    prefSetInt("PhilotMod.skin", g_cfg.skin ? 1 : 0);
    prefSetInt("PhilotMod.skinId", g_cfg.skinId);
    prefSetInt("PhilotMod.maskOn", g_cfg.maskOn ? 1 : 0);
    prefSetInt("PhilotMod.maskPct", g_cfg.maskPct);
    prefSetInt("PhilotMod.volTap", g_cfg.volTap);
    prefSetInt("PhilotMod.volDrag", g_cfg.volDrag);
    prefSetInt("PhilotMod.volFlick", g_cfg.volFlick);
    setFontLanguage(g_cfg.lang == 1);
    prefSave();
}

static struct {
    int listItems = -1, listSize = -1;
    // the resume replay's pause button
    int jcFingers, jcPC, pcNow, fmList, fPhase, pcLevelInfo, liCanPause;
    const MethodInfo* checkPause;
} O;

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_NUM_Update, orig_PC_Start, orig_JC_Update;

// View into a System.Collections.Generic.List<T> of reference types. Returns the element count.
static int listView(Obj* list, Obj*** out) {
    if (!list) return 0;
    if (O.listItems < 0) {
        Il2CppClass* k = il2cpp_object_get_class(list);
        O.listItems = fieldOffset(k, "_items");
        O.listSize = fieldOffset(k, "_size");
        if (O.listItems < 0 || O.listSize < 0) return 0;
    }
    Il2CppArray* items = fld<Il2CppArray*>(list, O.listItems);
    int n = fld<int>(list, O.listSize);
    if (!items || n <= 0 || (uintptr_t)n > items->max_length) return 0;
    *out = (Obj**)arrayData(items);
    return n;
}

// ---- the resume replay: its own pauses, but no touch judging ----
static void hk_JC_Update(Obj* self, const MethodInfo* m) {
    if (!resumeActive()) {
        orig_JC_Update(self, m);
        return;
    }
    Obj* fm = fld<Obj*>(self, O.jcFingers);
    Obj** fingers = nullptr;
    int n = fm ? listView(fld<Obj*>(fm, O.fmList), &fingers) : 0;
    if (n > 32) n = 32;

    Obj* pc = fld<Obj*>(self, O.jcPC);
    Obj* li = pc ? fld<Obj*>(pc, O.pcLevelInfo) : nullptr;
    bool judging = pc && fld<float>(pc, O.pcNow) >= 0;
    if (judging && li && fld<bool>(li, O.liCanPause) && O.checkPause) {
        for (int i = 0; i < n; i++)
            if (fingers[i] && fld<int>(fingers[i], O.fPhase) == 0) callm<void>(O.checkPause, self, i);
    }
}

static void hk_NUM_Update(Obj* self, const MethodInfo* m) {
    PM_ONCE("hook alive: NoteUpdateManager.Update");
    floorCapBeforeNotes(self);  // charts with more than 100 judge lines: room before the chart reads floorPositions
    bool replay = resumeBeforeNotes(self);  // resume preview judges its own replay notes
    // Critical mode runs the original itself, in one or two passes
    if (!critRunNotes(self, orig_NUM_Update, m, !replay)) {
        PerfScope ps(PF_GAME_NOTES);
        orig_NUM_Update(self, m);
    }
    if (replay) resumeAfterNotes();
    practiceTickFromUpdate();
}

static void hk_PC_Start(Obj* self, const MethodInfo* m) {
    configLoad();
    LOG("level start");
    // Practice runs do not save (sandbox set before the original Start, which may save). The game's own course mode
    // is never a practice level (1.3.2 and older: with 练习 on, its levels opened the section editor and blocked the
    // result screen, so the course could not go on, and its results were dropped)
    bool challenge = challengeRunning();
    sandboxBegin(g_cfg.practice && !challenge);
    challengeBeforeLevel("level start");
    detailsTimingReset();  // this play starts a fresh timing curve (a quit mid-play must not leak into the next result)
    orig_PC_Start(self, m);
    courseLevelStart(self);  // after the original: it knows by then whether this is the game's own challenge
    if (!challenge && gameChallengeLevel() && g_cfg.practice) {
        sandboxBegin(false);  // its flag says challenge after all: its results are kept
        LOG("level start: the game's course mode (seen after Start), practice and its sandbox off");
    } else if (challenge && g_cfg.practice) {
        LOG("level start: the game's course mode, practice off for this level");
    }
    practiceLevelStart(self);
    hitsoundLevelStart(self);
    hudLevelStart(self);
    skipLevelStart(self);
    skinLevelStart(self);
    maskLevelStart(self);
}

bool levelHooksInstall() {
    Il2CppClass* NUM = findClass("", "NoteUpdateManager");
    Il2CppClass* PC = findClass("", "ProgressControl");
    if (!NUM || !PC) return false;

    O.pcNow = fieldOffset(PC, "nowTime");

    // the resume replay's pause button (optional)
    Il2CppClass* JC = findClass("", "JudgeControl");
    Il2CppClass* FM = findClass("", "FingerManagement");
    Il2CppClass* Fingers = findClass("", "Fingers");
    Il2CppClass* LI = findClass("", "LevelInformation");
    const MethodInfo* jcUpdate = nullptr;
    if (JC && FM && Fingers && LI) {
        O.jcFingers = fieldOffset(JC, "fingerManagement");
        O.jcPC = fieldOffset(JC, "progressControl");
        O.fmList = fieldOffset(FM, "fingers");
        O.fPhase = fieldOffset(Fingers, "phase");
        O.pcLevelInfo = fieldOffset(PC, "levelInformation");
        O.liCanPause = fieldOffset(LI, "canPause");
        O.checkPause = findMethod(JC, "CheckPause", 1);
        const int jc[] = {O.jcFingers, O.jcPC, O.pcNow, O.fmList, O.fPhase, O.pcLevelInfo, O.liCanPause};
        bool ok = O.checkPause != nullptr;
        for (int v : jc) ok = ok && v >= 0;
        if (ok) jcUpdate = findMethod(JC, "Update", 0);
    }

    const MethodInfo* numUpdate = findMethod(NUM, "Update", 0);
    const MethodInfo* pcStart = findMethod(PC, "Start", 0);
    if (!numUpdate || !pcStart) return false;

    orig_NUM_Update = (VoidFn)hookMethod(numUpdate, (void*)hk_NUM_Update);
    orig_PC_Start = (VoidFn)hookMethod(pcStart, (void*)hk_PC_Start);
    if (jcUpdate) orig_JC_Update = (VoidFn)hookMethod(jcUpdate, (void*)hk_JC_Update);
    return true;
}
