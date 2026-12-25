// Entry point: wait for the IL2CPP VM, then install hooks. No code pages are modified.
#include "mod.h"

static int g_logFd = -2;
static int g_leastFd = -2;  // unused on Android now that everything is merged into PhilotMod.log
static char g_leastPath[512], g_fullPath[512];  // both point at PhilotMod.log (for 分析日志, logcheck.cpp)
const char* logLeastPath() { return g_leastPath; }
// One merged log for the whole process (native + module + Unity), so logcheck reads the same file.
const char* logFullPath() { return g_fullPath; }

#if !defined(__APPLE__)
// Android: /sdcard/Android/media/<pkg>/PhilotMod/PhilotMod.log, next to where updates go, so a file
// manager (MT) can open it. Opened in append mode: the Java side truncates it once per main-process
// launch, and everything written afterwards goes into the same file.
static int openAndroidLog() {
    char pkg[160] = {0};
    int fd = open("/proc/self/cmdline", 0);
    if (fd < 0) return -1;
    ssize_t n = read(fd, pkg, sizeof(pkg) - 1);
    close(fd);
    if (n <= 0) return -1;
    for (int i = 0; pkg[i]; i++)
        if (pkg[i] == ':') pkg[i] = 0;
    char path[320];
    snprintf(path, sizeof(path), "/sdcard/Android/media/%s", pkg);
    mkdir(path, 0770);
    snprintf(path, sizeof(path), "/sdcard/Android/media/%s/PhilotMod", pkg);
    mkdir(path, 0770);
    snprintf(path, sizeof(path), "/sdcard/Android/media/%s/PhilotMod/PhilotMod.log", pkg);
    snprintf(g_leastPath, sizeof g_leastPath, "%s", path);
    snprintf(g_fullPath, sizeof g_fullPath, "%s", path);
    return open(path, 0x0001 | 0x0040 | 0x0400, 0660);  // O_WRONLY|O_CREAT|O_APPEND
}
#endif

void pm_log(const char* fmt, ...) {
    char buf[768];
    int n = snprintf(buf, sizeof(buf), "[PhilotMod] ");
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    __builtin_va_end(ap);
#if defined(__APPLE__)
    syslog(4 /*LOG_WARNING*/, "%s", buf);
    if (g_logFd == -2) {  // Documents/PhilotMod.log inside the app container
        char path[512];
        const char* home = getenv("HOME");
        g_logFd = home ? open((snprintf(path, sizeof(path), "%s/Documents/PhilotMod.log", home), path), PM_O_FLAGS, 0644) : -1;
        g_leastFd = home ? open((snprintf(path, sizeof(path), "%s/Documents/PhilotMod-least.log", home), path), PM_O_REPLACE, 0644) : -1;
        if (home) {
            snprintf(g_leastPath, sizeof g_leastPath, "%s/Documents/PhilotMod-least.log", home);
            snprintf(g_fullPath, sizeof g_fullPath, "%s/Documents/PhilotMod.log", home);
        }
    }
#else
    __android_log_print(5 /*ANDROID_LOG_WARN*/, "PhilotMod", "%s", buf);
    if (g_logFd == -2) g_logFd = openAndroidLog();
#endif
    if (g_logFd >= 0) {
        size_t len = strlen(buf);
        if (len > sizeof(buf) - 2) len = sizeof(buf) - 2;
        buf[len] = '\n';
        write(g_logFd, buf, len + 1);
        if (g_leastFd >= 0) write(g_leastFd, buf, len + 1);
    }
}

// Two Philot builds injected at once (an old dylib left next to the new one) hook everything twice and draw
// their UI on top of each other. Each copy reports its version to the first-loaded copy's Philot_Claim (dlsym
// with the default handle finds that one) when it is loaded; once IL2CPP is up only the newest goes on. Builds before 0.14.2 don't
// take part.
extern "C" __attribute__((visibility("default"))) int Philot_Claim(int version) {
    static int best = 0;
    if (version > best) best = version;
    return best;
}

// Two copies of the SAME version (a signing tool injecting the dylib again into Philot's already-injected IPA) both
// passed the version check and ran side by side (1.0.0, seen on a user's iPad: every hook twice, the second set
// failing). So each copy also registers a marker of its own; of the copies with the newest version, the first one
// registered is the one that runs. Philot_Owner(0, null) asks who that is.
static char g_me;  // its address is unique to this copy
extern "C" __attribute__((visibility("default"))) void* Philot_Owner(int version, void* me) {
    static int bestV = 0;
    static void* owner = nullptr;
    if (me && (version > bestV || (version == bestV && !owner))) {
        bestV = version;
        owner = me;
    }
    return owner;
}

typedef int (*ClaimFn)(int);
typedef void* (*OwnerFn)(int, void*);
static void claimNow() {  // at load time: every injected copy has reported long before IL2CPP is up
    ClaimFn c = (ClaimFn)dlsym(PM_RTLD_DEFAULT, "Philot_Claim");
    if (c) c(PM_VERSION_NUM);
    OwnerFn o = (OwnerFn)dlsym(PM_RTLD_DEFAULT, "Philot_Owner");
    if (o) o(PM_VERSION_NUM, &g_me);
}
static bool newestCopy() {
    ClaimFn c = (ClaimFn)dlsym(PM_RTLD_DEFAULT, "Philot_Claim");
    if (!c) return true;
    int best = c(0);
    if (best > PM_VERSION_NUM) {
        pm_log("PhilotMod v" PM_VERSION ": a newer copy (%d) is loaded too, this one stays off", best);
        return false;
    }
    OwnerFn o = (OwnerFn)dlsym(PM_RTLD_DEFAULT, "Philot_Owner");
    void* owner = o ? o(0, nullptr) : nullptr;
    if (owner && owner != &g_me) {
        pm_log("PhilotMod v" PM_VERSION ": another copy of this version is loaded too (injected twice?), this one stays off");
        return false;
    }
    return true;
}

static void* initThread(void*) {
    // up to ~2 minutes for the game to boot
    for (int i = 0; i < 1200; i++) {
        if (il2cpp::resolveApi() && il2cpp::ready()) break;
        usleep(100000);
    }
    if (!il2cpp::ready()) {
        pm_log("IL2CPP not found, mod disabled");
        return nullptr;
    }
    if (!newestCopy()) return nullptr;
    void* thread = il2cpp::il2cpp_thread_attach(il2cpp::il2cpp_domain_get());
    pm_log("PhilotMod v" PM_VERSION " starting");
    bool u = unity::init();
    bool lv = u && levelHooksInstall();
    bool ac = u && accountInstall();  // official TapTap login takeover + the panel's fallback login
    bool p = u && panelInstall();
    bool r = u && resultInstall();
    bool pr = u && practiceInstall();
    bool fc = u && floorCapInstall();
    bool rs = u && resumeInstall();
    bool h = u && hudInstall();  // after practice: chains onto its ScoreControl.Update hook
    bool l = u && loadingInstall();
    bool c = u && criticalInstall();
    bool co = u && courseInstall();  // after resume: chains onto its ProgressControl.Update hook
    bool d = u && detailsInstall();
    bool sv = u && savedataInstall();
    bool ti = u && titleInstall();
    bool rk = u && rksInstall();
    bool ra = u && resAccInstall();
    bool hs = u && hitsoundInstall();
    bool sk = u && skipInstall();
    bool sn = u && skinInstall();
    bool ch = u && challengeInstall();
    bool mk = u && maskInstall();
    bool bg = u && bgFxInstall();
    bool sp = u && splashInstall();  // splash.cpp: the 测试 page's opening-splash override
    bool on = u && onlineInstall();  // LAN co-op bridge: charts, name, RKS, live score
    if (u) unityLogInstall();
    pm_log("init: unity=%d level=%d panel=%d result=%d practice=%d floorcap=%d resume=%d hud=%d loading=%d "
           "critical=%d course=%d details=%d savedata=%d title=%d account=%d rks=%d resacc=%d hitsound=%d skip=%d "
           "skin=%d challenge=%d mask=%d bg=%d splash=%d online=%d",
           u, lv, p, r, pr, fc, rs, h, l, c, co, d, sv, ti, ac, rk, ra, hs, sk, sn, ch, mk, bg, sp, on);
    // this thread is about to exit: unregister it so the GC never tries to suspend a dead thread
    if (thread) il2cpp::il2cpp_thread_detach(thread);
    return nullptr;
}

__attribute__((constructor)) static void philotModInit() {
    claimNow();
    void* th = nullptr;
    if (pthread_create(&th, nullptr, initThread, nullptr) == 0) pthread_detach(th);
}
