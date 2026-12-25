// The game's own TapTap account and cloud sync, on the re-signed Android APK.
//
// The game logs in with TDSUser.LoginWithTapTap, which the TapTap SDK refuses for a re-signed package ("signature
// not match"). Everything after the login is the game's own code and only needs TapSDKWrapper.User (a TDSUser):
//   StatsFrameController.Sync -> CloudSaveManager.SyncSave: the manual sync, with the game's own local / cloud
//       comparison popup when both changed
//   AutoSyncControl -> CloudSaveManager.SilenceSyncSave: the sync after every song; it compares the cloud save's
//       ModifiedAt with the last sync time this device recorded and gives up with SaveConflict when the cloud
//       changed elsewhere (no overwrite), exactly as in the official game
// TAKEOVER (g_cfg.tapAssist): accountInstall hooks StatsFrameController.Login (the game's own login button/entry
// point), which on a re-signed APK leads to a TapTap signature error. Instead we run TapTap's official device
// authorization (cloud.cpp / Cloud.java; or the saved sessionToken when it still works), then the game's own SDK
// takes that official token with TDSUser.BecomeWithSessionToken, and the result becomes TapSDKWrapper.User. The SDK
// keeps the user on disk, so the next start is logged in by the game's own TapSDKWrapper.Init (TDSUser.GetCurrent).
// The settings panel's 杂项 -> 登录 and the first-run guide use the very same official login on demand.
// With the switch off the game's own Login is forwarded untouched and only the panel's fallback login is available.
// On an install where the game's own login is usable (iOS with the official bundle ID), accountModLogin() is false
// and the original StatsFrameController.Login is forwarded untouched.
// 登出 (StatsFrameController.Logout) is the game's; our saved token is forgotten too.
// iOS: the game's login works when the app kept its bundle ID (TrollStore, wildcard-profile certificates). Apple-ID
// signing changes it, and TapTap then answers "-101 sdk_not_matched": the fallback login is for that case too
// (cloud_ios.cpp), the rest being the same as on Android.
#include "mod.h"

using namespace il2cpp;
using namespace unity;

static const char* kOfficialId = "games.Pigeon.Phigros";
#if defined(__APPLE__)
const char* iosBundleId();  // cloud_ios.cpp
const char* accountBundleId() { return iosBundleId(); }
// the game's own login works only with the official bundle ID
bool accountModLogin() {
    const char* b = iosBundleId();
    return b[0] && strcmp(b, kOfficialId) != 0;
}
#else
const char* accountBundleId() { return kOfficialId; }
// the re-signed APK: the Login takeover follows the "TapTap辅助登录" switch (default on for NPatch integrated)
bool accountModLogin() { return g_cfg.tapAssist; }
#endif

typedef void (*VoidFn)(Obj*, const MethodInfo*);
static VoidFn orig_SFC_Logout;
static VoidFn orig_SFC_Login;
static const MethodInfo *g_become, *g_loggedIn, *g_setUser, *g_sfcStart;
static Handle g_screen, g_task;  // the account screen whose 登录 was tapped; BecomeWithSessionToken's Task
static char g_nick[96];
static float g_waited = 0;

static bool boolOf(const MethodInfo* m, Obj* self) {
    bool ok = false;
    Obj* r = m ? invokeObj(m, self, nullptr, &ok) : nullptr;
    return ok && r && *(bool*)il2cpp_object_unbox(r);
}
static bool loggedIn() { return boolOf(g_loggedIn, nullptr); }

static void failed(const char* why, bool forget) {
    if (forget) cloudForget();  // the server refused this token: the next 登录 asks for a scan
    LOG("account: login failed: %s", why ? why : "");
    nativeToast(T("登录失败", "Login failed"));
}

static void accountFrame(void*) {
    Obj* task = (Obj*)g_task.get();
    if (!task) return;
    Il2CppClass* k = il2cpp_object_get_class(task);
    g_waited += unscaledDt();
    if (!boolOf(findMethod(k, "get_IsCompleted", 0), task)) {
        if (g_waited > 30) {
            g_task.clear();
            LOG("account: BecomeWithSessionToken did not finish in 30 s");
            failed(T("连接超时", "timed out"), false);
        }
        return;
    }
    g_task.clear();
    bool ok;
    Obj* user = nullptr;
    if (!boolOf(findMethod(k, "get_IsFaulted", 0), task) && !boolOf(findMethod(k, "get_IsCanceled", 0), task))
        user = invokeObj(findMethod(k, "get_Result", 0), task, nullptr, &ok);
    if (!user) {
        LOG("account: BecomeWithSessionToken failed");
        failed(T("云端不认这个凭证", "the server refused the token"), true);
        return;
    }
    void* a[] = {user};
    if (!invokeSafe(g_setUser, nullptr, a) || !loggedIn()) {
        failed(T("设置账号出错", "could not set the account"), false);
        return;
    }
    LOG("account: the game is logged in as %s (its own sync and auto sync work now)", g_nick);
    cloudComplianceStart();  // the injected user is in place: let the bundled TapTap SDK run its real-name flow
    Obj* scr = (Obj*)g_screen.get();
    if (alive(scr) && g_sfcStart) invokeSafe(g_sfcStart, scr);  // the account screen shows the logged-in state
    panelRefresh();  // the panel's 账号 page, if it is open
    nativeToast(T("已登录成功", "Logged in successfully"));
}

// TapTap QR login done: the game's SDK logs in with the sessionToken
static void onToken(const char* token, const char* nick) {
    snprintf(g_nick, sizeof g_nick, "%s", nick ? nick : "");
    void* a[] = {str(token)};
    bool ok;
    Obj* task = invokeObj(g_become, nullptr, a, &ok);
    if (!ok || !task) {
        failed(T("游戏的登录接口出错", "the game's login call failed"), false);
        return;
    }
    g_task.set(task);
    g_waited = 0;
    onEveryFrame(accountFrame);
    LOG("account: TapTap login done (%s), the game's SDK takes the token", g_nick);
}

bool accountLoggedIn() { return g_loggedIn ? loggedIn() : false; }
const char* accountNick() { return g_nick; }  // known after a Philot login in this session ("" otherwise)
// the game's login button: hand it to the official OAuth flow when the switch is on
static void hk_SFC_Login(Obj* self, const MethodInfo* m) {
    if (!accountModLogin()) {
        if (orig_SFC_Login) orig_SFC_Login(self, m);
        return;
    }
    if (loggedIn()) {
        LOG("account: native Login tapped while already signed in; keeping the current user");
        return;
    }
    if (g_task.get()) {
        nativeToast(T("正在完成登录，请稍候…", "Finishing sign-in, please wait…"));
        return;
    }
    g_screen.set(self);
    g_waited = 0;
    if (!cloudLogin(onToken)) {
        g_screen.clear();
        failed(T("无法启动官方 TapTap 登录", "could not start the official TapTap login"), false);
        return;
    }
    LOG("account: game's Login() taken over -> official TapTap authorization");
    nativeToast(T("正在打开 TapTap 官方授权登录…", "Opening official TapTap authorization…"));
}

// the first-run guide's 现在登录: the same login without the account screen
bool accountLoginNow() {
    if (!g_become || !g_setUser || loggedIn()) return false;
#if defined(__APPLE__)
    if (!accountModLogin()) return false;  // the official bundle ID: the game's own login works
#endif
    g_screen.clear();
    return cloudLogin(onToken);
}

static void hk_SFC_Logout(Obj* self, const MethodInfo* m) {
    bool was = loggedIn();
    orig_SFC_Logout(self, m);
    if (was) {
        cloudForget();
        g_nick[0] = 0;
        LOG("account: logged out, the saved TapTap login is forgotten too");
    }
}

bool accountInstall() {
    Il2CppClass* SFC = findClass("", "StatsFrameController");
    Il2CppClass* TDS = findClass("TapTap.Bootstrap", "TDSUser");
    Il2CppClass* TSW = findClass("", "TapSDKWrapper");
    g_become = TDS ? findMethod(TDS, "BecomeWithSessionToken", 1) : nullptr;
    g_loggedIn = TSW ? findMethod(TSW, "get_LoggedIn", 0) : nullptr;
    g_setUser = TSW ? findMethod(TSW, "set_User", 1) : nullptr;
    g_sfcStart = SFC ? findMethod(SFC, "Start", 0) : nullptr;
    const MethodInfo* login = SFC ? findMethod(SFC, "Login", 0) : nullptr;
    const MethodInfo* logout = SFC ? findMethod(SFC, "Logout", 0) : nullptr;
    bool ok = g_become && g_loggedIn && g_setUser;
    // Always hook Login; hk_SFC_Login reads the switch at tap time (configLoad may not have run yet). The original is
    // kept for the switch off / platforms where the game's own login works. The logout hook forgets our saved token.
    bool hookedLogin = false;
    if (ok && login) {
        orig_SFC_Login = (VoidFn)hookMethod(login, (void*)hk_SFC_Login);
        hookedLogin = orig_SFC_Login != nullptr;
    }
    if (ok && logout) orig_SFC_Logout = (VoidFn)hookMethod(logout, (void*)hk_SFC_Logout);
    LOG("account: official TapTap login %s (bundle ID %s; native Login takeover %s)", ok ? "ready" : "OFF",
        accountBundleId(), hookedLogin ? "ON" : "unavailable");
    return ok && hookedLogin;
}
