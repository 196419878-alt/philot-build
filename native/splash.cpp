// The opening splash ("开屏"): when the game boots, BootSceneControl.Start picks one of a few splash versions
// from the save's progress. The 测试 page can force one of them (1..4) for the next launch; this hook rewrites the
// version the Start coroutine holds. splashSceneVersion is a state-machine field (it survives the coroutine's
// yields), so setting it after the original runs each step makes the later steps read our value.
#include "mod.h"
#if defined(__ANDROID__)
#include <stdio.h>
#include <string.h>
#endif

using namespace il2cpp;

namespace {

typedef bool (*MoveNextFn)(Obj*, const MethodInfo*);
typedef void (*AwakeFn)(Obj*, const MethodInfo*);

struct Splash {
    Il2CppClass* boot = nullptr;
    Il2CppClass* iter = nullptr;
    const MethodInfo* moveNext = nullptr;
    const MethodInfo* awake = nullptr;
    MoveNextFn orig = nullptr;
    AwakeFn awakeOrig = nullptr;
    int fVersion = -1;
    int fBootThis = -1, fAudioSource = -1, fSs4 = -1;
    Il2CppClass* audioCls = nullptr;
    const MethodInfo *clipGet = nullptr, *clipSet = nullptr, *audioPlay = nullptr, *audioStop = nullptr,
                     *audioPlaying = nullptr;
    Obj* initialClip = nullptr;
    bool clipCaptured = false;
    bool installed = false;
};

static Splash S;
static const char* kKey = "philot_splash_style";
static int g_unlocked = 0;  // the game's own splash version this boot: 1..4; 0 = not seen yet

static int clampStyle(int v) { return v < 0 ? 0 : (v > 4 ? 4 : v); }
static int unlockedMax() { return g_unlocked > 0 ? g_unlocked : 4; }  // unknown: keep every choice usable
static int unlockedStyle(int v) {
    int m = unlockedMax();
    return v > m ? m : v;
}
static void captureUnlocked(int v) {
    if (g_unlocked || v <= 0) return;
    g_unlocked = v > 4 ? 4 : v;
    LOG("splash: unlocked through %d", g_unlocked);
}

static Obj* audioClip(Obj* source) {
    if (!unity::alive(source) || !S.clipGet) return nullptr;
    Obj* clip = callm<Obj*>(S.clipGet, source);
    return unity::alive(clip) ? clip : nullptr;
}

static void forceClip(Obj* source, Obj* clip) {
    if (!unity::alive(source) || !unity::alive(clip) || !S.clipSet) return;
    if (audioClip(source) == clip) return;
    bool playing = S.audioPlaying && callm<bool>(S.audioPlaying, source);
    callm<void>(S.clipSet, source, clip);
    if (playing) {
        if (S.audioStop) callm<void>(S.audioStop, source);
        if (S.audioPlay) callm<void>(S.audioPlay, source);
    }
    LOG("splash: audio clip switched (%s)", playing ? "restarted" : "not playing yet");
}

static void applyAudioClipToBoot(Obj* boot, int want) {
    if (!unity::alive(boot) || S.fAudioSource < 0) return;
    Obj* source = fld<Obj*>(boot, S.fAudioSource);
    if (!unity::alive(source)) return;
    if (!S.clipCaptured) {
        S.initialClip = audioClip(source);
        S.clipCaptured = true;
    }
    if (want == 4) {
        Obj* ss4 = S.fSs4 >= 0 ? fld<Obj*>(boot, S.fSs4) : nullptr;
        if (unity::alive(ss4)) {
            forceClip(source, ss4);
            return;
        }
    }
    if (unity::alive(S.initialClip)) forceClip(source, S.initialClip);
}

static void applyAudioClip(Obj* self, int want) {
    if (!S.boot || S.fBootThis < 0) return;
    Obj* boot = fld<Obj*>(self, S.fBootThis);
    applyAudioClipToBoot(boot, want);
}

// The prefab's own AudioSource.clip (3.0) is captured before the game's Awake can replace it with ss4Bgm;
// after Awake we put the clip the requested splash style needs back in place.
static void hk_Awake(Obj* self, const MethodInfo* m) {
    if (unity::alive(self) && S.fAudioSource >= 0) {
        Obj* source = fld<Obj*>(self, S.fAudioSource);
        if (!S.clipCaptured && unity::alive(source)) {
            S.initialClip = audioClip(source);
            S.clipCaptured = true;
        }
    }
    if (S.awakeOrig) S.awakeOrig(self, m);
    int style = clampStyle(unity::prefGetInt(kKey, 0));
    if (style > 0) applyAudioClipToBoot(self, style);
}

static bool hk_MoveNext(Obj* self, const MethodInfo* m) {
    int style = clampStyle(unity::prefGetInt(kKey, 0));
    int off = S.fVersion;
    if (off >= 0)
        captureUnlocked(fld<int>(self, off));  // first step: the game may already hold its own version
    int want = style > 0 && off >= 0 && g_unlocked ? unlockedStyle(style) : 0;
    if (want > 0 && off >= 0) {
        int before = fld<int>(self, off);
        if (before != want) {
            fld<int>(self, off) = want;
            LOG("splash: forcing version %d (was %d)", want, before);
        }
    }
    if (want > 0) applyAudioClip(self, want);
    bool r = S.orig ? S.orig(self, m) : false;
    if (off >= 0) {
        int after = fld<int>(self, off);
        captureUnlocked(after);
        if (style > 0) {
            int want = unlockedStyle(style);
            if (after != want) {
                fld<int>(self, off) = want;
                LOG("splash: version after original %d, forced to %d", after, want);
            }
        }
    }
    return r;
}

}  // namespace

int splashUnlockedMax() { return unlockedMax(); }

int splashStyleGet() { return unlockedStyle(clampStyle(unity::prefGetInt(kKey, 0))); }

void splashStyleSet(int style) {
    style = unlockedStyle(clampStyle(style));
    unity::prefSetInt(kKey, style);
    unity::prefSave();
    LOG("splash: style set to %d", style);
}

bool splashInstall() {
    if (S.installed) return true;
    S.boot = findClass("", "BootSceneControl");
    S.iter = findNestedPrefix(S.boot, "<Start>d__");
    if (S.iter) S.moveNext = findMethod(S.iter, "MoveNext", 0);
    if (S.iter) {
        S.fVersion = fieldOffset(S.iter, "<splashSceneVersion>5__2");
        if (S.fVersion < 0) S.fVersion = 0x28;  // the dump's offset, if the metadata name differs
        S.fBootThis = fieldOffset(S.iter, "<>4__this");
        if (S.fBootThis < 0) S.fBootThis = 0x20;
    }
    if (S.boot) {
        S.fAudioSource = fieldOffset(S.boot, "audioSource");
        if (S.fAudioSource < 0) S.fAudioSource = 0x38;
        S.fSs4 = fieldOffset(S.boot, "ss4Bgm");
        if (S.fSs4 < 0) S.fSs4 = 0x40;
    }
    S.audioCls = findClass("UnityEngine", "AudioSource");
    if (S.audioCls) {
        S.clipGet = findMethod(S.audioCls, "get_clip", 0);
        S.clipSet = findMethod(S.audioCls, "set_clip", 1);
        S.audioPlay = findMethod(S.audioCls, "Play", 0);
        S.audioStop = findMethod(S.audioCls, "Stop", 0);
        S.audioPlaying = findMethod(S.audioCls, "get_isPlaying", 0);
    }
    S.awake = S.boot ? findMethod(S.boot, "Awake", 0) : nullptr;
    if (S.awake) S.awakeOrig = (AwakeFn)hookMethod(S.awake, (void*)hk_Awake);
    if (S.moveNext) S.orig = (MoveNextFn)hookMethod(S.moveNext, (void*)hk_MoveNext);
    S.installed = S.boot && S.iter && S.moveNext && S.orig;
    LOG("splash: install %s (boot=%d iter=%d moveNext=%d awake=%d versionOff=%d)", S.installed ? "ok" : "failed",
        S.boot ? 1 : 0, S.iter ? 1 : 0, S.moveNext ? 1 : 0, S.awake ? 1 : 0, S.fVersion);
    return S.installed;
}

// ---- Java -> native bridge (com.philot.app.bridge.PhilotBridge) ----
// The in-game Java overlay lives on the Unity main thread, so its click handlers reach
// these on the main thread; touching Unity PlayerPrefs here is the same as the C++ panel.
extern "C" __attribute__((used, visibility("default")))
int Java_com_philot_app_bridge_PhilotBridge_getSplashStyle(void*, void*) {
    if (!ready()) return 0;
    return splashStyleGet();
}

extern "C" __attribute__((used, visibility("default")))
void Java_com_philot_app_bridge_PhilotBridge_setSplashStyle(void*, void*, int style) {
    if (!ready()) return;
    splashStyleSet(style);
}

// How this APK was patched (see NativeModLoader.patchMode): set at startup, long before configLoad().
static int g_patchMode = 0;
int patchModeGet() {
    if (g_patchMode) return g_patchMode;
#if defined(__ANDROID__)
    FILE* f = fopen("/proc/self/maps", "r");  // fallback when the Java bridge was not called
    if (!f) return 0;
    char line[512];
    int mode = 0;
    while (fgets(line, sizeof line, f)) {
        if (strstr(line, "libnpatch")) {
            mode = 1;
            break;
        }
        if (strstr(line, "liblspatch"))
            mode = 2;
        else if (strstr(line, "liblspd") || strstr(line, "liblsposed"))
            mode = 3;
    }
    fclose(f);
    if (mode) {
        g_patchMode = mode;
        LOG("patch: mode %d (maps)", mode);
    }
    return mode;
#else
    return 0;
#endif
}
extern "C" __attribute__((used, visibility("default")))
void Java_com_philot_app_bridge_PhilotBridge_setPatchMode(void*, void*, int mode) {
    g_patchMode = mode;
    LOG("patch: mode %d", mode);
}
