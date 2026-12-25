#pragma once
#include "unity.h"
#include "perf.h"

#define PM_VERSION "0.1.16"
#define PM_VERSION_NUM 115 // major * 10000 + minor * 100 + patch (Philot_Claim)

struct ModConfig {
    bool loaded = false;
    bool practice = false;   // practice mode (toggle beside the mirror switch in song select)
    int practiceSpeed = 100; // percent, step 5
    bool practiceLoop = false;
    bool practiceKeepPitch = true;
    int practiceFlow = 100;  // practice note flow speed, percent of the chart's (50..2000, log slider in practice_ui)
    bool resumePreview = true;     // own prepare countdown after "continue", replaying the chart
    int resumePreviewTenths = 30;  // prepare time, 0..30 tenths of a second (0 = start at once)
    // in-level HUD (hud.cpp)
bool accShow = false;   // accuracy line under the score
bool fullStart = false; // score / accuracy start at 1,000,000 / 100.00 % and lose for non-Perfect hits
int accMode = 0;        // 0 = live (judged notes only), 1 = best reachable (100% minus what is lost)
    bool accSwap = false;   // accuracy takes the big score slot, the score becomes the small line
    bool judgeShow = false; // Perfect / Good / Bad+Miss counts under the combo (or at the bottom)
    int hudPos = 0;         // all bottom HUD parts: 0 = under the combo, 1 = bottom
    bool hideScore = false; // hide the score + combo corner (combo number, COMBO label, score, our accuracy / counts)
    bool hideLevel = false; // hide the chart level while playing
    bool hideCombo = false; // hide the combo count / COMBO label while playing
    bool tapAssist = false; // take over the game's own TapTap login (account.cpp); default on for NPatch integrated
    bool noBgSong = false;     // 性能优化实验: turn off the glowing grid behind the song select (bg.cpp)
    bool noBgChapter = false;  // ... behind the chapter select
    bool noBgTitle = false;    // ... behind the title / start screen
    bool offsetBar = false;        // timing bar with a pointer under the combo (hud.cpp)
    int offsetSize = 100;          // its size, 50..200 %

    bool offsetMs = false;         // show the exact hit delay, e.g. EARLY 23ms

    bool earlyLate = false;        // EARLY / LATE under the combo for Good / Bad
    bool earlyLatePerfect = false; // ... and for plain Perfects (outside the Critical window)
    bool fastLoad = false;  // shorter song loading screen (loading.cpp), off by default (costs performance)
    bool skip = true;       // the SKIP pill in a level: long intro / after the last note (skip.cpp)
    bool critical = false;  // Critical Perfect (<= 40 ms) vs Perfect (critical.cpp)
    bool course = false;    // course (challenge) mode judging and scoring, records kept locally (course.cpp)
    int lang = 0;           // the mod's own UI: 0 = 中文, 1 = English (serif font)
    bool correctSound = false;  // 正解音: every hit sound at the note's exact time (hitsound.cpp)
    bool resultAccBig = false;  // result screen: accuracy as the big number (its switch is on that screen)
    bool rksFull = true;        // RKS with 3 decimals (rks.cpp)
    bool levelFull = true;      // (legacy) kept for old saves; split into levelFullSong / levelFullChart
    bool levelFullSong = true;  // song-select level tabs show the exact chart constant (定数) (details.cpp)
    bool levelFullChart = true; // in-chart "Lv.14" shows the exact chart constant (hud.cpp)
    bool percentFullSong = true;   // song select: accuracy with 4 decimals (details.cpp)
    bool percentFullResult = true; // result screen: accuracy with 4 decimals (resacc.cpp)
    bool songTopAcc = true;        // song select: accuracy pinned above the cover (details.cpp)
    bool cpsShow = false;          // in-level: taps per second under the accuracy (hud.cpp)
    bool timeShow = false;         // in-level: remaining chart time under the CPS (hud.cpp)
    bool skin = false;          // Phira-format skin (skin.cpp); forces critical off
    int skinId = 0;             // which pack of the library (skins/<id>.zip)
    char comboText[40] = "COMBO"; // 自定义 COMBO: the word under the combo (hud.cpp); "COMBO" = the game's
    int comboSize = 100;
    int volTap = 100, volDrag = 100, volFlick = 100;
    bool maskOn = false;        // 上隐条 (mask.cpp)
    int maskPct = 25;           // its height, 0..50 % of the screen from the top  // hit sound volume per note colour, 0..200 % (skinsound.cpp)
    bool panelLight = false;    // the settings panel's light theme
bool showCourse = true;     // show the 普通|课题 switch in song select
bool showPractice = true;   // show the 练习 switch in song select
bool showOnline = false;    // show the 联机模式 entry in song select (BETA, hidden by default)
    bool fpsShow = false;   // draw the FPS counter at the top left while playing
    int fpsLimit = 0;       // Application.targetFrameRate: 0 = leave the game alone, else 30/60/90/120/144
};

extern ModConfig g_cfg;
void configLoad();  // main thread
void configSave();  // main thread

// the mod's UI text in the chosen language: T("中文", "English")
inline const char* T(const char* zh, const char* en) { return g_cfg.lang == 1 ? en : zh; }
inline bool langEn() { return g_cfg.lang == 1; }

// log the first time a hook fires (helps confirm hooks work on a new device / game version)
#define PM_ONCE(msg)              \
    do {                          \
        static bool _done = false; \
        if (!_done) {             \
            _done = true;         \
            LOG("%s", msg);       \
        }                         \
    } while (0)

bool levelHooksInstall();    // game hooks (any thread)
bool panelInstall();         // floating entry + panel hooks (any thread)
bool settingsTabInstall();   // the game's own settings: an extra 测试 tab (any thread)
void settingsTabStart(Obj* setting);  // Setting.Start, after the original
void settingsTabTick(Obj* setting);   // Setting.Update
bool splashInstall();        // splash.cpp: force the opening splash version on the next boot (any thread)
int splashStyleGet();        // 0 = follow the original, 1..4 = a forced splash version
void splashStyleSet(int style);
int splashUnlockedMax();     // highest splash version the save has unlocked (4 = unknown / all)
int patchModeGet();          // 0 unknown, 1 NPatch integrated, 2 LSPatch embedded, 3 LSPosed
bool resultInstall();        // save sandbox + result-screen decorations (any thread)
bool practiceInstall();     // practice mode hooks (any thread)
void practiceLevelStart(Obj* progressControl);  // called from the ProgressControl.Start hook
void levelGlassBadge(il2cpp::Handle& slot, const char* canvasName, const char* label, float y, int dot);  // practice.cpp
void practiceTickFromUpdate();                  // backup per-frame driver (NoteUpdateManager.Update)
bool practiceHudPaused();                     // practice.cpp: the game's pause menu is showing
bool floorCapInstall();                         // floorcap.cpp: room for charts with more than 100 judge lines
void floorCapBeforeNotes(Obj* noteUpdateManager);  // NoteUpdateManager.Update, before the chart reads floorPositions

// TapTap QR login (cloud.cpp + Java on Android), used only by the panel's fallback login (account.cpp)
void cloudPoll();                    // per frame (savedata.cpp)
bool cloudAvailable();               // Android: the Java side loaded
// a TapTap login only (saved token or QR): onToken(sessionToken, nickname) on success; false = could not start
bool cloudLogin(void (*onToken)(const char* token, const char* nick));
void cloudForget();                  // delete the saved token
void cloudComplianceStart();         // after the game's SDK has the user: run its TapTap real-name flow
bool accountInstall();
bool accountLoggedIn();  // TapSDKWrapper.LoggedIn
bool accountLoginNow();  // start the fallback login from anywhere; false = could not start
bool accountModLogin();  // the panel's login runs Philot's QR login
const char* accountBundleId();
const char* accountNick();  // the TapTap nickname after a Philot login in this session ("" = unknown)

// resume (resume.cpp): our own prepare time after "continue", with a chart replay
bool resumeInstall();
bool resumeBeforeNotes(Obj* noteUpdateManager);  // NoteUpdateManager.Update, before the original
void resumeAfterNotes();                         // ... and after it
bool resumeActive();                             // replay running: no touch judging at all
void resumeAbort();                              // put the real notes back now (practice seeks)

// in-level HUD (hud.cpp): accuracy line and judgement counts
bool hudInstall();
void hudLevelStart(Obj* progressControl);  // ProgressControl.Start, after the original (CPS / remaining time)
// faster chapter loading screen (loading.cpp)
bool loadingInstall();
// Critical Perfect (critical.cpp)
bool criticalInstall();
bool critEnabled();                 // switch on and hooks resolved
int critCount();                    // Criticals so far in this level
void critWindows(float* crit, float* perfect, float* good, float* bad);  // the judge windows now (seconds)
void hudOffsetHit(Obj* note, float offset);  // a tap / hold head judged this update, offset = note time - now (s)
// Runs NoteUpdateManager.Update (`orig`) so every Perfect gets its Critical / Perfect effect and count;
// false = mode off, the caller runs the original. counting = false during the resume replay (restored anyway).
void critResultStart(Obj* levelOverControl);  // result screen: split the Perfect count (LevelOverControl.Start)
bool critRunNotes(Obj* noteUpdateManager, void (*orig)(Obj*, const MethodInfo*), const MethodInfo* m,
                  bool counting);
int critResultCount(int perfect);  // Criticals of the level whose result has `perfect` Perfects, -1 = mode was off
// course mode (course.cpp): the game's own challenge-mode windows and score, records on this device only
bool courseInstall();
bool courseLevelActive();             // the current / last level runs in course mode
int courseScore(int p, int g, int b, int m, int n);  // 课题倒扣: 1,000,000 - round(1,000,000/n * (0.35g + b + m))
bool gameChallengeLevel();            // the current / last level is the game's own challenge mode
void courseLevelStart(Obj* pc);       // ProgressControl.Start, after the original
void courseSongSelect(Obj* ss);       // song select: show course or normal records (SongSelector.Start / toggle)
void courseResultStart(Obj* loc);     // LevelOverControl.Start: COURSE MODE label, best, local record
void prefSetStringRaw(const char* key, const char* value);  // result.cpp: a write the save sandbox lets through
// score details (details.cpp): 4-decimal accuracy and judgement counts in song select, a details card;
// judgement counts of the best play per chart kept in our own JSON file (this device only)
bool detailsInstall();
void detailsSongSelect(Obj* ss);    // SongSelector.Start (after the original)
void detailsResultStart(Obj* loc);  // LevelOverControl.Start: remember this play's judgements
void detailsTimingReset();            // a new level started: clear the in-progress timing histogram
void detailsTimingHit(float offset);  // a judged tap / hold head: offset in seconds (+ = early), for the timing curve
// world x of the level tabs .. rank badge bar under the cover; *yMid = the tabs' vertical middle (world)
bool songBarSpan(Obj* ss, float* x0, float* x1, float* yMid = nullptr, bool* exact = nullptr);
// the Philot save file (philot.json inside the game's cloud save): judgement details + course records (merged)
bool detailsExportFile(const char* path, int* records, int* course);
bool detailsImportFile(const char* path, int* records, int* course);
// course records (course.cpp), for the Philot save file; courseRecMerge needs a prefSave() afterwards
bool courseRecGet(const char* id, const char* lv, int* s, float* a, bool* c);
void courseRecMerge(const char* id, const char* lv, int s, float a, bool c);
// savedata.cpp: Philot's data inside the game's cloud save and the dialog card (save import / export and the
// all-unlocked save were removed for the release: mod/disabled/saves)
bool savedataInstall();
void saveWipe(bool after);       // PlayerPrefs.DeleteAll outside the sandbox: keep Philot's keys, merge philot.json
bool detailsResultPending();     // details.cpp: this result's judgements are not recorded yet
bool titleInstall();  // title screen: Philot version next to the game's (title.cpp)
bool rksInstall();    // RKS with 3 decimals (g_cfg.rksFull) (rks.cpp)
// result accuracy (resacc.cpp): 4 decimals, [分数 | ACC] switch for the big number and its best line
bool resAccInstall();
// 正解音 (hitsound.cpp): the game's hit sounds muted, each note's sound played at its exact time
bool hitsoundInstall();
void hitsoundLevelStart(Obj* progressControl);  // ProgressControl.Start, after the original
int themeAccent(bool dark);                   // theme.cpp: the app's extracted accent, 0 = none
int themeMix(int a, int b, float t);          // theme.cpp: blend two RRGGBB colours
// the settings panel's palette (panel.cpp): the practice editor and the hide-bar preview use the same colours,
// so every Philot screen follows the panel's light / dark theme and the accent extracted from the app's image
struct UiColors {
    int accent, card, line, text, muted, body, onAccent, trackOff, segBg, side;
};
UiColors philotUiColors();
bool skinInstall();
void skinLevelStart(Obj* progressControl);  // ProgressControl.Start, after the original
bool skinActive();                          // on and a pack is loaded
// the panel's 皮肤 page: the library, the pack in use (0 = the game's own), switching / deleting
int skinLibCount();
bool skinLibEntry(int i, int* id, const char** name, const char** author);
int skinCurrent();
bool skinBroken(int id);
bool skinLibPreview(int id, Obj* uiImage);  // the card's click-note preview (0 = the game's own)
void skinUse(int id);
void skinAskDelete(int id);
void skinImport();                          // the panel's 导入 button: system picker, checks, keeps skin.zip
void skinOnClone(Obj* src, Obj* clone);     // critical.cpp's Instantiate hook: hit effects
void skinRefreshNotes();
void skinSettingStart(Obj* setting);   // the settings' delay preview (Setting.Start)
struct SkinPack;
void skinSoundsLoad(const SkinPack& p);  // skinsound.cpp: decode a pack's hit sounds (kept as PCM)
void skinSoundsApply(bool on);          // level start: SEPlayer's tap / drag / flick sounds -> the skin's (or back)
bool skinLineColors(Color out[2]);
bool skinJudgeHex(char perf[8], char good[8]);  // skin on: its Perfect / Good colours as RRGGBB      // skin on: its AP (colorPerfect) / FC (colorGood) judge line colours
// the shared animated sun / moon theme button (themeicon.cpp): the settings panel and the details card use it.
// A theme change morphs the sun (spinning, shrinking, fading) into a moon that rises while four little stars
// twinkle in, over a soft glow that breathes and warms to cool.
struct ThemeIcon {
    bool built = false;
    bool animating = false;
    il2cpp::Handle sun, moon, stars[4];
    il2cpp::Handle sunParts[10], moonParts[4];
    int sunN = 0, moonN = 0;
    float u = 1.f;
    int colFrom = 0, colTo = 0, cutFrom = 0, cutTo = 0;
    float nightFrom = 0, nightTo = 0, night = 0;
    float elapsed = 0, duration = 1.f, clock = 0;
};
void themeIconBuild(ThemeIcon& t, Obj* btn, int cutFrom, int cutTo, int colFrom, int colTo, float nightFrom,
                    float nightTo, bool animate, float scale = 1.05f);
void themeIconTick(ThemeIcon& t, float dt);
void themeIconClear(ThemeIcon& t);
void themeTweenStart(Obj* oldRoot, Obj* newRoot, float duration);  // themetween.cpp: in-place palette morph
void themeTweenTick(float dt);
void themeTweenFinish();
void themeTweenClear();
void critTintRenderer(Obj* renderer, Color k);  // critical.cpp: a tinted copy of its material (cached)                    // practice.cpp after it recreated notes
const char* modFolderPath();                // savedata.cpp: the PhilotMod folder (absolute)
void panelRefresh();                        // panel.cpp: rebuild the open page (values changed elsewhere)
void nativeToast(const char* text);         // Android: a short Toast; iOS: log only
// challenge.cpp: the game's own course mode, one mirror switch per song
bool challengeInstall();
void challengeSongSelectStart(Obj* songSelector);
void challengeSongSelectFrame();  // per frame
bool challengeUiActive();        // song select shows the 1st / 2nd / 3rd bar
bool challengeRunning();         // a level of the game's own course mode is being entered / played
void challengeBeforeLevel(const char* when);  // Loading.Start / ProgressControl.Start
bool maskInstall();                      // mask.cpp: 上隐条, a black band over the top of the chart
void maskLevelStart(Obj* progressControl);
bool bgFxInstall();  // bg.cpp: the menu background glow toggle (TriGridControl)
void bgFxApply();    // re-apply it at once
void maskAdjustOpen();     // the panel's 开始: adjust the band on the current page
void panelCloseNow();      // panel.cpp
void panelBlockInput(bool on);  // panel.cpp: a dialog owns the finger, the panel must not react
bool skipInstall();                       // skip.cpp: SKIP pill for long intros and after the last note
void skipLevelStart(Obj* progressControl);  // ProgressControl.Start, after the original
void resAccStart(Obj* levelOverControl);  // LevelOverControl.Start, before the original
bool resAccOwnsBest();                    // the ACC best line is shown (course.cpp leaves the line alone)
bool resAccOldBest(float* acc);           // this result's record accuracy from before the play (false = unknown)
void prefSetIntRaw(const char* key, int v);  // result.cpp: past the save sandbox
void forEachChart(void (*cb)(const char* id, const char* level, void* user), void* user);  // every song, every level
bool currentChartConstant(float* out);  // savedata.cpp: the exact chart constant (定数) of the level being played
enum { SAVE_OPEN_FOLDER, SAVE_SKIN_IMPORT, SAVE_LICENSE, SAVE_LOG_CHECK, SAVE_MASK_PREVIEW, SAVE_LOGIN };
const char* logLeastPath();  // main.cpp: the merged PhilotMod.log ("" if none)
const char* logFullPath();   // iOS: every launch's log; Android: the same merged PhilotMod.log
void logCheckOpen();         // logcheck.cpp: 分析日志 (a summary of what the log says, and export)
bool unityLogInstall();  // unitylog.cpp: Unity's own errors / exceptions into PhilotMod.log
bool openFolder(const char* path);  // filepicker.cpp: the Files app (iOS) / a file manager (Android) at this folder
void saveAction(int action);       // the settings panel's buttons
const char* saveFolderHint();      // the mod folder, short form for the panel
// the save page's dialog card (760 x 470): `ok` primary on the right, `cancel` beside it, `extra` at the left edge;
// tapping outside = cancel unless modal; no buttons = a status card. decorate(card) adds own content
// (card-local coordinates, centre origin). The callbacks run after the card closed.
struct SaveDialog {
    const char *title, *body, *cancel, *ok, *extra;
    void (*onCancel)();
    void (*onOk)();
    void (*onExtra)();
    bool modal;
    float bodyW;  // 0 = full width
    void (*decorate)(Obj* card);
    float height;  // 0 = 470; taller cards get a taller text box
    float width;   // 0 = 760
    bool compact;  // smaller card, themed like the settings panel
};
void saveDialog(const SaveDialog& d);
bool saveDialogOpen();
void saveDialogClose();
void saveDialogBody(const char* body);  // new text for the open card
void saveMessage(const char* title, const char* body);  // a card with one "好"
bool saveTempFile(char* out, int cap, const char* dir, const char* file);  // "<game cache>/<dir>/<file>", dir emptied
// the system file picker (filepicker.cpp): iOS UIDocumentPicker / Android Storage Access Framework
enum { PICK_ZIP, PICK_JSON, PICK_TEXT };
// status 1 = done (open: `path` is a readable copy of the chosen file), 0 = cancelled, -1 = failed (`name` = why);
// `name` = the chosen file's name. Runs on the main thread, from pickerPoll().
typedef void (*PickDone)(int status, const char* path, const char* name);
bool pickerAvailable();
bool pickerOpen(int type, const char* copyTo, PickDone done);  // Android copies the file to copyTo
bool pickerSave(const char* path, int type, PickDone done);    // a copy of `path`, wherever the user puts it
void pickerPoll();                                                  // per frame
float displayMaxRefresh();                                          // Android: the display's highest refresh rate, 0 = unknown
float unityScreenRefresh();                                         // the refresh rate Unity reported via its own log, 0 = not seen
// settings panel (panel.cpp): open it from anywhere (song select's entry button)
void panelOpen();
bool panelIsOpen();
// shared sidebar status (panel.cpp): local time + battery, reused by the details card
void sidebarStatusBuild(Obj* parent, float cx, float ty, float lineY, float batY, int textColor, int mutedColor,
                        int sideColor, int accentColor);
void sidebarStatusTick();
bool detailsCardOpen();  // the score details card (details.cpp)
// song select buttons (practice.cpp): repaint after the settings changed elsewhere
void songButtonsRepaint();
void songButtonsRelabel();  // language switched: the song select labels again
void detailsRelabel();      // ... and the 详情 pill (details.cpp)

// online mode bridge (online.cpp): charts, account name, RKS and the live in-level score,
// written to PhilotMod/online_status.txt and read by the app through StatusReporter
bool onlineInstall();
void onlineOpen();
bool onlineEntryAllowed();  // true only in the "全部谱面" (all charts) collection
void onlineOnScore(int perfect, int good, int bad, int miss, int score, int notes);  // ScoreControl.Update
void onlineResultStart();                                                            // LevelOverControl.Start
void onlineSetChart(const char* id, const char* level);

// save sandbox (result.cpp): drop PlayerPrefs writes while a sandboxed run is on screen
void sandboxBegin(bool on);
void sandboxAddScene();
bool sandboxActive();

