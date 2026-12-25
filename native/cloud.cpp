// TapTap login without the game's TapTap SDK, for account.cpp (both platforms).
//
// Why: the game's own login is refused on a modded install. Android: the re-signed APK fails TapTap's signature check
// ("signature not match"). iOS: Apple-ID signing changes the bundle ID, and TapTap answers "-101 sdk_not_matched".
// The account server does not care, so Philot logs in with TapTap's device login -> a LeanCloud sessionToken,
// which account.cpp hands to the game's own SDK. The token is kept on the device, so the next login needs no scan.
//
// The network part runs on a background thread and reports events here: Android in Java (com.philot.picker.Cloud,
// android/picker/src/com/philot/picker/Cloud.java, same dex as the file picker), iOS natively (cloud_ios.cpp, NSURLSession).
// This file has what both share: the event queue and the login job. The login opens TapTap directly (no card).
// (The release dropped the cloud save pull, the download + import: the full old file is mod/disabled/saves/cloud.cpp.)
#include "mod.h"

using namespace il2cpp;
using namespace unity;

enum { OP_PULL, OP_PASTE, OP_CANCEL, OP_OPEN_TAPTAP, OP_OPEN_BROWSER, OP_LOGOUT, OP_LANG, OP_LOGIN, OP_COMPLIANCE };
enum { EV_FAIL = -1, EV_CANCELLED = 0, EV_DONE = 1, EV_QR = 2, EV_PROGRESS = 3, EV_TOKEN = 4, EV_UID = 5 };

// ---- events from the worker thread, handed to the main thread ----
struct Ev {
    int id, kind;
    char *a, *b;
};
static Ev g_q[32];
static int g_qn = 0, g_lock = 0;
static void lock() {
    while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) usleep(50);
}
static void unlock() { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }
static char* dupStr(const char* s) {
    if (!s) return nullptr;
    size_t n = strlen(s);
    char* p = (char*)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}
// any thread
void cloudPush(int id, int kind, const char* a, const char* b) {
    Ev e{id, kind, dupStr(a), dupStr(b)};
    lock();
    if (g_qn < 32) {
        g_q[g_qn++] = e;
    } else {
        free(e.a);
        free(e.b);
    }
    unlock();
}

// ======================= the backend =======================
#if defined(__APPLE__)
bool iosCloudStart(int id);  // cloud_ios.mm: the login job
void iosCloudCancel();
void iosCloudForget();
void iosCloudSetLang(bool en);
static bool backendReady() { return true; }
static bool backend(int id, int op, const char* arg) {
    if (op == OP_LANG) {
        iosCloudSetLang(arg && strcmp(arg, "en") == 0);
        return true;
    }
    if (op == OP_LOGIN) return iosCloudStart(id);
    if (op == OP_CANCEL) iosCloudCancel();
    if (op == OP_LOGOUT) iosCloudForget();
    return true;
}
#else
#include "jni_lite.h"

// com.philot.picker.Cloud.event(int id, int kind, String a, String b), on a Java thread
static void jniEvent(void* env, JObj, int id, int kind, JObj a, JObj b) {
    J j;
    j.e = env;
    const char* ca = j.chars(a);
    const char* cb = j.chars(b);
    cloudPush(id, kind, ca, cb);
    j.release(a, ca);
    j.release(b, cb);
}

static JObj g_cls = nullptr, g_cmd = nullptr;
static bool g_tried = false, g_ok = false;

static bool setup(J& j) {
    if (g_tried) return g_ok;
    if (!jniActivity(j)) {  // too early (the mod is still starting): try again when asked next, don't give up
        j.exc();
        return false;
    }
    g_tried = true;
    if (j.pushFrame(16) != 0) {
        j.exc();
        return false;
    }
    JObj k = jniModClass(j, "com.philot.picker.Cloud");
    if (k) {
        JNINativeMethod nm = {"event", "(IILjava/lang/String;Ljava/lang/String;)V", (void*)jniEvent};
        if (j.registerNatives(k, &nm, 1) == 0 && !j.exc()) {
            g_cmd = j.staticMethod(k, "cmd", "(Landroid/app/Activity;IILjava/lang/String;)V");
            if (!j.exc() && g_cmd) {
                g_cls = k;
                g_ok = true;
            }
        }
    }
    j.popFrame();
    LOG("cloud: Java side %s", g_ok ? "ready" : "FAILED");
    return g_ok;
}
static bool backendReady() {
    J j;
    return jniEnv(j) && setup(j);
}
static bool backend(int id, int op, const char* arg) {
    J j;
    if (!jniEnv(j) || !setup(j)) return false;
    if (j.pushFrame(8) != 0) {
        j.exc();
        return false;
    }
    bool ok = false;
    JObj act = jniActivity(j);
    if (act) {
        JValue a[4];
        a[0].l = act;
        a[1].i = id;
        a[2].i = op;
        a[3].l = j.newString(arg ? arg : "");
        j.callStaticVoid(g_cls, g_cmd, a);
        ok = !j.exc();
    }
    j.popFrame();
    return ok;
}
#endif

bool cloudAvailable() { return backendReady(); }
static bool cmd(int id, int op, const char* arg) { return backend(id, op, arg); }

// ======================= the login job =======================
static int g_seq = 0, g_id = 0;  // the running job (0 = none)
static char g_link[600];        // the link TapTap handed over (iOS opens it in the browser)
static char g_complianceId[220];  // openId \x01 LeanCloud objectId, for the game's TapTap compliance
// the login job (the game's account screen, account.cpp) ends with the sessionToken
static void (*g_onToken)(const char* token, const char* nick) = nullptr;

static void stopJob() {
    if (g_id) cmd(g_id, OP_CANCEL, nullptr);
    g_id = 0;
}

#if defined(__APPLE__)
// iOS: the link opens in Safari (TapTap's page there hands over to the TapTap app when it is installed)
static void openLoginLink() {
    static const MethodInfo* open = nullptr;
    if (!open) open = findMethod(findClass("UnityEngine", "Application"), "OpenURL", 1);
    if (open && g_link[0]) {
        void* a[] = {str(g_link)};
        invokeSafe(open, nullptr, a);
        LOG("cloud: login link opened in the browser");
    }
}
#endif

// ---- results ----
static void handle(const Ev& e) {
    switch (e.kind) {
    case EV_PROGRESS:
        LOG("cloud: %s", e.b ? e.b : "");
        break;
    case EV_UID:
        snprintf(g_complianceId, sizeof g_complianceId, "%s", e.a ? e.a : "");
        break;
    case EV_QR:
        snprintf(g_link, sizeof g_link, "%s", e.a ? e.a : "");
        LOG("cloud: login link %s (opening TapTap)", e.a ? e.a : "?");
#if defined(__APPLE__)
        openLoginLink();
#else
        cmd(g_id, OP_OPEN_TAPTAP, nullptr);  // 登录 goes straight into TapTap's authorization page
#endif
        break;
    case EV_TOKEN: {
        LOG("cloud: logged in as %s", e.b ? e.b : "?");
        g_id = 0;
        void (*cb)(const char*, const char*) = g_onToken;
        g_onToken = nullptr;
        if (cb && e.a) cb(e.a, e.b ? e.b : "");
        break;
    }
    case EV_DONE:  // only a pull ends like this (not started any more)
    case EV_CANCELLED:
        g_id = 0;
        break;
    default:
        LOG("cloud: FAILED %s", e.b ? e.b : "");
        g_id = 0;
        g_onToken = nullptr;
        nativeToast(T("登录失败", "Login failed"));
        break;
    }
}

void cloudPoll() {
    if (!__atomic_load_n(&g_qn, __ATOMIC_ACQUIRE)) return;
    Ev evs[32];
    lock();
    int n = g_qn;
    memcpy(evs, g_q, sizeof(Ev) * n);
    g_qn = 0;
    unlock();
    for (int i = 0; i < n; i++) {
        if (evs[i].id == g_id) handle(evs[i]);  // id 0 = the compliance call's progress, after the login job ended
        free(evs[i].a);
        free(evs[i].b);
    }
}

// The game's own login, without its TapTap SDK (account.cpp): a working sessionToken (the saved one, else TapTap's
// device login), handed to `onToken`. Nothing is downloaded.
bool cloudLogin(void (*onToken)(const char* token, const char* nick)) {
    if (!cloudAvailable()) return false;
    stopJob();
    g_complianceId[0] = 0;
    cmd(0, OP_LANG, langEn() ? "en" : "zh");  // the Java side's messages follow the mod's language
    g_id = ++g_seq;
    g_onToken = onToken;
    if (!cmd(g_id, OP_LOGIN, nullptr)) {
        g_id = 0;
        g_onToken = nullptr;
        return false;
    }
    LOG("cloud: login job %d started", g_id);
    return true;
}
void cloudForget() { cmd(0, OP_LOGOUT, nullptr); }

// After the game's SDK has the injected user (account.cpp): let the bundled TapTap SDK run its real-name flow.
void cloudComplianceStart() {
    if (!g_complianceId[0]) return;
    cmd(0, OP_COMPLIANCE, g_complianceId);
    g_complianceId[0] = 0;
}
