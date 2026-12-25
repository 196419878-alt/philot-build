#include "mod.h"

#if !defined(__APPLE__)
#include "jni_lite.h"
#endif

using namespace il2cpp;
using namespace unity;

namespace {

extern "C" {
struct in_addr { uint32_t s_addr; };
#if defined(__APPLE__)
struct sockaddr { uint8_t sa_len; uint8_t sa_family; char sa_data[14]; };
struct sockaddr_in { uint8_t sin_len; uint8_t sin_family; unsigned short sin_port; struct in_addr sin_addr; char sin_zero[8]; };
struct timeval2 { long tv_sec; int tv_usec; int _pad; };
#else
struct sockaddr { unsigned short sa_family; char sa_data[14]; };
struct sockaddr_in { unsigned short sin_family; unsigned short sin_port; struct in_addr sin_addr; char sin_zero[8]; };
struct timeval2 { long tv_sec; long tv_usec; };
#endif
struct fdset { unsigned long bits[16]; };
struct ifaddrs {
    struct ifaddrs* ifa_next;
    char* ifa_name;
    unsigned int ifa_flags;
    struct sockaddr* ifa_addr;
    struct sockaddr* ifa_netmask;
    struct sockaddr* ifa_ifu;
    void* ifa_data;
};
#if defined(__APPLE__)
struct addrInfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    unsigned int ai_addrlen;
    char* ai_canonname;
    struct sockaddr* ai_addr;
    struct addrInfo* ai_next;
};
#else
struct addrInfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    unsigned int ai_addrlen;
    struct sockaddr* ai_addr;
    char* ai_canonname;
    struct addrInfo* ai_next;
};
#endif
int getifaddrs(struct ifaddrs** out);
void freeifaddrs(struct ifaddrs* list);
int getaddrinfo(const char* node, const char* service, const struct addrInfo* hints, struct addrInfo** res);
void freeaddrinfo(struct addrInfo* res);
int socket(int domain, int type, int protocol);
int bind(int fd, const struct sockaddr* addr, unsigned int len);
int listen(int fd, int backlog);
int accept(int fd, struct sockaddr* addr, unsigned int* len);
int connect(int fd, const struct sockaddr* addr, unsigned int len);
int getsockname(int fd, struct sockaddr* addr, unsigned int* len);
int getsockopt(int fd, int level, int name, void* val, unsigned int* len);
int setsockopt(int fd, int level, int name, const void* val, unsigned int len);
int shutdown(int fd, int how);
ssize_t send(int fd, const void* buf, size_t n, int flags);
ssize_t recv(int fd, void* buf, size_t n, int flags);
ssize_t sendto(int fd, const void* buf, size_t n, int flags, const struct sockaddr* addr, unsigned int len);
ssize_t recvfrom(int fd, void* buf, size_t n, int flags, struct sockaddr* addr, unsigned int* len);
int fcntl(int fd, int cmd, ...);
int select(int nfds, void* readfds, void* writefds, void* exceptfds, void* timeout);
void* memmove(void* d, const void* s, size_t n);
}

#if defined(__APPLE__)
static const int K_AF_INET = 2, K_SOCK_STREAM = 1, K_SOCK_DGRAM = 2;
static const int K_SOL_SOCKET = 0xffff, K_SO_REUSEADDR = 0x0004, K_SO_BROADCAST = 0x0020, K_SO_ERROR = 0x1007;
static const int K_SO_RCVTIMEO = 0x1006, K_SO_SNDTIMEO = 0x1005, K_SO_NOSIGPIPE = 0x1022;
static const int K_O_NONBLOCK = 0x0004, K_F_SETFL = 4;
#else
static const int K_AF_INET = 2, K_SOCK_STREAM = 1, K_SOCK_DGRAM = 2;
static const int K_SOL_SOCKET = 1, K_SO_REUSEADDR = 2, K_SO_BROADCAST = 6, K_SO_ERROR = 4;
static const int K_SO_RCVTIMEO = 20, K_SO_SNDTIMEO = 21;
static const int K_O_NONBLOCK = 0x800, K_F_SETFL = 4;
#endif

static const int kTcpPort = 20616;
static const int kUdpPort = 27184;

enum { OL_CLOSED, OL_MENU, OL_MANUAL, OL_HOSTING, OL_JOINING, OL_LOBBY, OL_PICK, OL_COUNTDOWN, OL_PLAYING, OL_RESULT };

struct OnlineState {
    bool installed = false;
    bool chartsTried = false;
    bool chartsDone = false;
    float chartWait = 0;
    float writeWait = 0;

    int perfect = 0, good = 0, bad = 0, miss = 0;
    int score = 0, notes = 0;
    bool playing = false;
    bool finished = false;
    float acc = 0;
    int resultScore = -1;
    float resultAcc = -1;

    Il2CppClass* GI = nullptr;
    const MethodInfo* getRks = nullptr;
    Il2CppClass* SongBase = nullptr;
    Il2CppClass* Song = nullptr;
    const MethodInfo* allSongs = nullptr;
    int giSong = -1, songId = -1, songName = -1, songComposer = -1, songLevels = -1, songDiff = -1;

    Il2CppClass* TSW = nullptr;
    const MethodInfo* getUser = nullptr;
    const MethodInfo* nickMethod = nullptr;
    int nickField = -1;
    char name[128] = {0};

    char chartId[160] = {0};
    char chartLevel[32] = {0};

    const MethodInfo* checkUnlock = nullptr;
    int unlockedSongs = -1;
    int unlockedCharts = -1;
    int totalSongs = -1;

    bool dataTried = false;
    int dataAttempts = 0;
    bool dataNumeric = false;
    int dataPath[3] = {-1, -1, -1};
    int dataPathLen = 0;
    int dataType = -1;
    const MethodInfo* dataMethod = nullptr;
    const MethodInfo* dataText = nullptr;
    bool dataLogged = false;
};

OnlineState O;

static volatile int g_lock = 0;

static inline void lockNow() {
    while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) {
#if defined(__aarch64__)
        __asm__ __volatile__("yield");
#endif
    }
}
static inline void unlockNow() { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }

static void copyStr(char* dst, int cap, const char* src) {
    if (!dst || cap <= 0) return;
    int i = 0;
    if (src)
        for (; src[i] && i < cap - 1; i++) dst[i] = src[i];
    dst[i] = 0;
}

static bool startsWith(const char* s, const char* p) {
    while (*p) {
        if (*s++ != *p++) return false;
    }
    return true;
}

static bool fieldIsString(Il2CppClass* k, const char* name) {
    FieldInfo* f = k ? il2cpp_class_get_field_from_name(k, name) : nullptr;
    return f && il2cpp_type_get_type(il2cpp_field_get_type(f)) == IL2CPP_TYPE_STRING;
}

static Obj* gameInfo() {
    static FieldInfo* f = nullptr;
    static Il2CppClass* seen = nullptr;
    if (seen != O.GI) {
        seen = O.GI;
        f = O.GI ? il2cpp_class_get_field_from_name(O.GI, "_main") : nullptr;
    }
    Obj* v = nullptr;
    if (f) il2cpp_field_static_get_value(f, &v);
    return v;
}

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

static float readRks() {
    Obj* gi = gameInfo();
    if (!gi || !O.getRks) return -1;
    float v = callm<float>(O.getRks, gi);
    return (v >= 0 && v < 100) ? v : -1;
}

// ---- player Data (the in-game currency; the save calls it "money") ----
enum { PM_TYPE_U4 = 0x09, PM_TYPE_I8 = 0x0a, PM_TYPE_U8 = 0x0b, PM_TYPE_R8 = 0x0d, PM_TYPE_VALUETYPE = 0x11 };

static bool hasSub(const char* s, const char* sub) {
    if (!s || !sub) return false;
    for (; *s; s++) {
        const char* a = s;
        const char* b = sub;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (!*b) return true;
    }
    return false;
}

static bool numType(int t) {
    return t == IL2CPP_TYPE_I4 || t == PM_TYPE_U4 || t == PM_TYPE_I8 || t == PM_TYPE_U8 || t == IL2CPP_TYPE_R4 ||
           t == PM_TYPE_R8;
}

static void numText(const void* p, int t, char* out, int cap) {
    switch (t) {
    case IL2CPP_TYPE_I4:
        snprintf(out, cap, "%d", *(const int32_t*)p);
        break;
    case PM_TYPE_U4:
        snprintf(out, cap, "%u", *(const uint32_t*)p);
        break;
    case PM_TYPE_I8:
        snprintf(out, cap, "%lld", *(const long long*)p);
        break;
    case PM_TYPE_U8:
        snprintf(out, cap, "%llu", (unsigned long long)*(const uint64_t*)p);
        break;
    case IL2CPP_TYPE_R4:
        snprintf(out, cap, "%.2f", *(const float*)p);
        break;
    case PM_TYPE_R8:
        snprintf(out, cap, "%.2f", *(const double*)p);
        break;
    default:
        if (cap > 0) out[0] = 0;
        break;
    }
}

static bool moneyName(const char* n) {
    return n && (strcmp(n, "money") == 0 || strcmp(n, "Money") == 0 || strcmp(n, "currency") == 0 ||
                 strcmp(n, "Currency") == 0 || strcmp(n, "data") == 0 || strcmp(n, "Data") == 0);
}

static bool valueName(const char* n) {
    return n && (strcmp(n, "value") == 0 || strcmp(n, "Value") == 0 || strcmp(n, "amount") == 0 ||
                 strcmp(n, "Amount") == 0 || strcmp(n, "mb") == 0 || strcmp(n, "MB") == 0 ||
                 strcmp(n, "count") == 0 || strcmp(n, "Count") == 0 || moneyName(n));
}

// The value is a Money object: prefer its ToString() (the game's own "x.xx MB" text), else its numeric field.
static bool bindMoney(Obj* v, int prefix, bool hasPrefix, int depth) {
    if (!alive(v) || depth > 2) return false;
    Il2CppClass* k = il2cpp_object_get_class(v);
    if (!k) return false;
    const MethodInfo* ts = findMethod(k, "ToString", 0, IL2CPP_TYPE_STRING);
    if (ts) {
        int n = 0;
        if (hasPrefix) O.dataPath[n++] = prefix;
        O.dataPathLen = n;
        O.dataNumeric = false;
        O.dataText = ts;
        LOG("online: data from %s.ToString", il2cpp_class_get_name(k));
        return true;
    }
    void* it = nullptr;
    FieldInfo* f;
    FieldInfo* pick = nullptr;
    int pickType = -1;
    while ((f = il2cpp_class_get_fields(k, &it))) {
        int t = il2cpp_type_get_type(il2cpp_field_get_type(f));
        if (!numType(t)) continue;
        if (!pick || valueName(il2cpp_field_get_name(f))) {
            pick = f;
            pickType = t;
            if (valueName(il2cpp_field_get_name(f))) break;
        }
    }
    if (!pick) return false;
    int n = 0;
    if (hasPrefix) O.dataPath[n++] = prefix;
    O.dataPath[n++] = (int)il2cpp_field_get_offset(pick);
    O.dataPathLen = n;
    O.dataNumeric = true;
    O.dataType = pickType;
    LOG("online: data from %s.%s", il2cpp_class_get_name(k), il2cpp_field_get_name(pick));
    return true;
}

// A save module holding the Money object (e.g. GameProgressSaveModule.money).
static bool bindModule(Obj* m, int moduleOff) {
    if (!alive(m)) return false;
    Il2CppClass* k = il2cpp_object_get_class(m);
    void* it = nullptr;
    FieldInfo* f;
    while ((f = il2cpp_class_get_fields(k, &it))) {
        const char* n = il2cpp_field_get_name(f);
        if (!moneyName(n)) continue;
        int off = (int)il2cpp_field_get_offset(f);
        int t = il2cpp_type_get_type(il2cpp_field_get_type(f));
        if (numType(t)) {
            O.dataPath[0] = moduleOff;
            O.dataPath[1] = off;
            O.dataPathLen = 2;
            O.dataNumeric = true;
            O.dataType = t;
            LOG("online: data from %s.%s", il2cpp_class_get_name(k), n);
            return true;
        }
        if (t == IL2CPP_TYPE_CLASS) {
            Obj* v = fld<Obj*>(m, off);
            if (bindMoney(v, off, true, 1)) {
                if (O.dataPathLen > 0) {
                    for (int i = O.dataPathLen; i > 0; i--) O.dataPath[i] = O.dataPath[i - 1];
                    O.dataPath[0] = moduleOff;
                    O.dataPathLen++;
                }
                return true;
            }
        }
    }
    return false;
}

static void resolveData() {
    if (O.dataTried || O.dataMethod || O.dataPathLen > 0) return;
    Obj* gi = gameInfo();
    if (!gi || !O.GI) return;  // the game is not loaded yet: try again on the next status write

    void* it = nullptr;
    FieldInfo* f;
    while ((f = il2cpp_class_get_fields(O.GI, &it))) {
        const char* n = il2cpp_field_get_name(f);
        if (!moneyName(n)) continue;
        int off = (int)il2cpp_field_get_offset(f);
        int t = il2cpp_type_get_type(il2cpp_field_get_type(f));
        if (numType(t)) {
            O.dataPath[0] = off;
            O.dataPathLen = 1;
            O.dataNumeric = true;
            O.dataType = t;
            LOG("online: data from GameInformation.%s", n);
            return;
        }
        if (t == IL2CPP_TYPE_CLASS) {
            Obj* v = fld<Obj*>(gi, off);
            if (bindMoney(v, off, true, 0)) return;
        }
    }

    // A field of a save/progress module type holds the same object the shop reads.
    it = nullptr;
    while ((f = il2cpp_class_get_fields(O.GI, &it))) {
        int t = il2cpp_type_get_type(il2cpp_field_get_type(f));
        if (t != IL2CPP_TYPE_CLASS) continue;
        int off = (int)il2cpp_field_get_offset(f);
        Obj* v = fld<Obj*>(gi, off);
        if (!alive(v)) continue;
        const char* cn = il2cpp_class_get_name(il2cpp_object_get_class(v));
        if (!cn || (!hasSub(cn, "Progress") && !hasSub(cn, "Save"))) continue;
        if (bindModule(v, off)) return;
    }

    // Getters such as GameInformation.get_Money().
    static const char* const getters[] = {"get_Money", "get_money", "get_Data", "get_data", "get_Currency",
                                          "get_currency"};
    it = nullptr;
    const MethodInfo* m;
    while ((m = il2cpp_class_get_methods(O.GI, &it))) {
        const char* n = il2cpp_method_get_name(m);
        if (!n) continue;
        bool hit = false;
        for (const char* g : getters)
            if (strcmp(n, g) == 0) hit = true;
        if (!hit || il2cpp_method_get_param_count(m) != 0) continue;
        const Il2CppType* rt = il2cpp_method_get_return_type(m);
        int t = il2cpp_type_get_type(rt);
        if (numType(t)) {
            O.dataMethod = m;
            O.dataPathLen = 0;
            O.dataNumeric = true;
            O.dataType = t;
            LOG("online: data from GameInformation.%s", n);
            return;
        }
        if (t == IL2CPP_TYPE_CLASS) {
            Il2CppClass* rk = il2cpp_class_from_type(rt);
            if (!rk) continue;
            O.dataMethod = m;
            const MethodInfo* ts = findMethod(rk, "ToString", 0, IL2CPP_TYPE_STRING);
            if (ts) {
                O.dataPathLen = 0;
                O.dataNumeric = false;
                O.dataText = ts;
                LOG("online: data from GameInformation.%s (%s.ToString)", n, il2cpp_class_get_name(rk));
                return;
            }
            void* fit = nullptr;
            FieldInfo* ff;
            while ((ff = il2cpp_class_get_fields(rk, &fit))) {
                int ft = il2cpp_type_get_type(il2cpp_field_get_type(ff));
                if (!numType(ft) || !valueName(il2cpp_field_get_name(ff))) continue;
                O.dataPath[0] = -2;  // from the getter's return value
                O.dataPath[1] = (int)il2cpp_field_get_offset(ff);
                O.dataPathLen = 2;
                O.dataNumeric = true;
                O.dataType = ft;
                LOG("online: data from GameInformation.%s (%s.%s)", n, il2cpp_class_get_name(rk),
                    il2cpp_field_get_name(ff));
                return;
            }
        }
    }
    if (!O.dataLogged) {
        O.dataLogged = true;
        LOG("online: player Data field not found yet (left blank)");
    }
    if (++O.dataAttempts >= 30) O.dataTried = true;
}

static void readData(char* out, int cap) {
    if (cap > 0) out[0] = 0;
    resolveData();
    Obj* gi = gameInfo();
    if (!gi) return;
    bool ok = false;
    if (O.dataMethod) {
        Obj* r = invokeObj(O.dataMethod, nullptr, nullptr, &ok);
        if (!ok || !r) return;
        if (O.dataText) {
            Il2CppString* s = (Il2CppString*)invokeObj(O.dataText, r, nullptr, &ok);
            if (ok && s) utf8(s, out, cap);
            return;
        }
        if (O.dataPathLen == 0) {
            if (O.dataNumeric) numText(il2cpp_object_unbox(r), O.dataType, out, cap);
            return;
        }
        if (O.dataPath[0] == -2) {
            if (O.dataNumeric) numText((char*)r + O.dataPath[1], O.dataType, out, cap);
            return;
        }
        return;
    }
    if (O.dataPathLen <= 0) return;
    Obj* obj = gi;
    for (int i = 0; i < O.dataPathLen - 1; i++) {
        obj = fld<Obj*>(obj, O.dataPath[i]);
        if (!alive(obj)) return;
    }
    int last = O.dataPath[O.dataPathLen - 1];
    if (O.dataNumeric) {
        numText((char*)obj + last, O.dataType, out, cap);
    } else if (O.dataText) {
        Obj* v = fld<Obj*>(obj, last);
        if (!alive(v)) return;
        Il2CppString* s = (Il2CppString*)invokeObj(O.dataText, v, nullptr, &ok);
        if (ok && s) utf8(s, out, cap);
    }
}

static void cleanField(char* s) {
    for (; *s; s++) {
        if (*s == '\t' || *s == '\r' || *s == '\n') *s = ' ';
    }
}

static void exportCharts() {
    if (O.chartsDone) return;
    Obj* gi = gameInfo();
    Obj* song = gi && O.giSong >= 0 ? fld<Obj*>(gi, O.giSong) : nullptr;
    if (!song || !O.allSongs || !O.Song) return;
    bool ok = false;
    Obj* list = invokeObj(O.allSongs, song, nullptr, &ok);
    void** songs = nullptr;
    int n = ok ? seq(list, &songs) : 0;
    if (n <= 0) return;

    char path[512];
    snprintf(path, sizeof path, "%s/charts.txt.tmp", modFolderPath());
    int fd = open(path, PM_O_REPLACE, 0660);
    if (fd < 0) {
        LOG("online: cannot write %s", path);
        return;
    }
    int written = 0;
    O.totalSongs = n;
    O.unlockedSongs = 0;
    O.unlockedCharts = 0;
    for (int i = 0; i < n; i++) {
        Obj* s = (Obj*)songs[i];
        if (!s) continue;
        char id[160] = {0}, name[256] = {0}, composer[256] = {0};
        if (O.songId >= 0) utf8(fld<Il2CppString*>(s, O.songId), id, sizeof id);
        if (!id[0]) continue;
        if (O.songName >= 0) utf8(fld<Il2CppString*>(s, O.songName), name, sizeof name);
        if (O.songComposer >= 0) utf8(fld<Il2CppString*>(s, O.songComposer), composer, sizeof composer);
        cleanField(id);
        cleanField(name);
        cleanField(composer);
        if (!name[0]) snprintf(name, sizeof name, "%s", id);

        float* diffs = nullptr;
        int nd = 0;
        Obj* diffObj = O.songDiff >= 0 ? fld<Obj*>(s, O.songDiff) : nullptr;
        if (diffObj && strcmp(il2cpp_class_get_name(il2cpp_object_get_class(diffObj)), "Single[]") == 0) {
            diffs = (float*)arrayData((Il2CppArray*)diffObj);
            nd = (int)((Il2CppArray*)diffObj)->max_length;
        }
        void** levels = nullptr;
        int nl = O.songLevels >= 0 ? seq(fld<Obj*>(s, O.songLevels), &levels) : 0;

        char line[1024];
        int at = snprintf(line, sizeof line, "%s\t%s\t%s\t", id, name, composer);
        int charts = 0;
        for (int l = 0; l < nl && at < (int)sizeof(line) - 48; l++) {
            if (!levels[l]) continue;
            char lv[32] = {0};
            if (utf8((Il2CppString*)levels[l], lv, sizeof lv) <= 0) continue;
            cleanField(lv);
            float k = l < nd ? diffs[l] : 0;
            if (nd && k <= 0) continue;
            at += snprintf(line + at, sizeof(line) - at, "%s%s:%.2f", l ? "|" : "", lv, k);
            charts++;
        }
        at += snprintf(line + at, sizeof(line) - at, "\n");
        write(fd, line, at);
        written++;

        if (O.checkUnlock) {
            Il2CppString* sid = str(id);
            int unlockType = 0;
            Il2CppArray* unlocked = nullptr;
            bool appeared = false;
            Il2CppString* tip = nullptr;
            void* args[5] = {sid, &unlockType, &unlocked, &appeared, &tip};
            bool uok = false;
            invokeObj(O.checkUnlock, gi, args, &uok);
            if (uok && appeared && unlockType == -1) {
                O.unlockedSongs++;
                if (unlocked) {
                    int m = (int)unlocked->max_length;
                    if (m > charts) m = charts;
                    const bool* b = (const bool*)arrayData(unlocked);
                    for (int j = 0; j < m; j++)
                        if (b[j]) O.unlockedCharts++;
                }
            }
            // The managed out-array/string are only read above; the VM owns them.
            unlocked = nullptr;
            tip = nullptr;
        }
    }
    close(fd);
    char finalPath[512];
    snprintf(finalPath, sizeof finalPath, "%s/charts.txt", modFolderPath());
    rename(path, finalPath);
    O.chartsDone = true;
    LOG("online: charts.txt exported (%d songs)", written);
}

static void resolveNick() {
    if (O.nickMethod || O.nickField >= 0) return;
    if (!O.TSW) O.TSW = findClass("", "TapSDKWrapper");
    if (O.TSW && !O.getUser) O.getUser = findMethod(O.TSW, "get_User", 0);
    if (!O.getUser) return;
    bool ok = false;
    Obj* user = invokeObj(O.getUser, nullptr, nullptr, &ok);
    if (!ok || !user || !alive(user)) return;
    Il2CppClass* k = il2cpp_object_get_class(user);
    if (!k) return;
    static Il2CppClass* tried = nullptr;
    if (k == tried) return;
    tried = k;
    static const char* methods[] = {"get_nickName",  "get_NickName",  "get_Nickname", "get_nickname",
                                    "get_DisplayName", "get_displayName", "get_UserName", "get_userName",
                                    "get_Name",     "get_name"};
    for (const char* m : methods) {
        const MethodInfo* f = findMethod(k, m, 0);
        if (f && il2cpp_type_get_type(il2cpp_method_get_return_type(f)) == IL2CPP_TYPE_STRING) {
            O.nickMethod = f;
            LOG("online: nickname from method %s", m);
            return;
        }
    }
    static const char* fields[] = {"nickName", "nickname", "NickName", "Nickname", "displayName",
                                   "DisplayName", "userName", "UserName", "name", "Name"};
    for (const char* f : fields) {
        if (fieldIsString(k, f)) {
            O.nickField = fieldOffset(k, f);
            LOG("online: nickname from field %s", f);
            return;
        }
    }
}

static void readName() {
    O.name[0] = 0;
    resolveNick();
    if (O.getUser) {
        bool ok = false;
        Obj* user = invokeObj(O.getUser, nullptr, nullptr, &ok);
        if (ok && user && alive(user)) {
            Il2CppString* s = nullptr;
            if (O.nickMethod) {
                s = (Il2CppString*)invokeObj(O.nickMethod, user, nullptr, &ok);
            } else if (O.nickField >= 0) {
                s = fld<Il2CppString*>(user, O.nickField);
            }
            if (s) utf8(s, O.name, sizeof O.name);
        }
    }
    if (!O.name[0]) snprintf(O.name, sizeof O.name, "%s", accountNick());
    cleanField(O.name);
}

static float g_statusRks = -1;

static void writeStatus() {
    readName();
    float rks = readRks();
    g_statusRks = rks;
    char rksText[24] = {0};
    if (rks >= 0) {
        int h = (int)(rks * 1000 + 0.5f);
        snprintf(rksText, sizeof rksText, "%d.%03d", h / 1000, h % 1000);
    }
    int accH = (int)(O.acc * 100 + 0.5f);
    if (accH < 0) accH = 0;
    if (accH > 10000) accH = 10000;
    char dataText[64] = {0};
    readData(dataText, sizeof dataText);
    cleanField(dataText);

    char buf[768];
    int n = snprintf(buf, sizeof buf,
                     "name=%s\nrks=%s\ncharts=%d\ndata=%s\nscore=%d\nacc=%d.%02d\nplaying=%d\nfinished=%d\n"
                     "perfect=%d\ngood=%d\nbad=%d\nmiss=%d\nnotes=%d\nchart=%s\nlevel=%s\n",
                     O.name, rksText, O.unlockedSongs, dataText, O.score, accH / 100, accH % 100,
                     O.playing ? 1 : 0, O.finished ? 1 : 0, O.perfect, O.good, O.bad, O.miss, O.notes,
                     O.chartId, O.chartLevel);
    static char last[768];
    static int lastLen = -1;
    if (n == lastLen && n > 0 && memcmp(buf, last, n) == 0) return;

    char path[512];
    snprintf(path, sizeof path, "%s/online_status.txt.tmp", modFolderPath());
    int fd = open(path, PM_O_REPLACE, 0660);
    if (fd < 0) return;
    write(fd, buf, n);
    close(fd);
    char finalPath[512];
    snprintf(finalPath, sizeof finalPath, "%s/online_status.txt", modFolderPath());
    rename(path, finalPath);
    if (n > 0 && n < (int)sizeof last) {
        memcpy(last, buf, n);
        lastLen = n;
    }
}

// ------------------------------------------------------------------ network state

static int g_phase = OL_CLOSED;
static bool g_host = false;
static volatile int g_linkGen = 0;
static volatile int g_linkStop = 1;
static int g_curGen = 0;
static int g_port = kTcpPort;
static char g_myName[128] = {0};
static char g_netName[128] = {0};
static float g_myRks = -1;
static char g_localIp[40] = {0};
static char g_localIps[200] = {0};
static char g_statusMsg[160] = {0};
static char g_ipBuf[96] = {0};

static char g_peerName[128] = {0};
static float g_peerRks = -1;
static int g_peerScore = 0;
static int g_peerAccH = 0;
static bool g_peerFin = false;

// 2..5 players: the host is P1, clients get P2..P5. Every endpoint keeps the same table; the host
// relays each player's action to the others with its slot ("EV\t<slot>\t<line>").

static int g_mySlot = 1;
struct Player {
    bool used;
    char name[48];
    float rks;
    int score;
    int accH;
    bool fin;
    bool ready;
    bool confirm;
};
static Player g_pl[6];
static int g_picker = 1;      // whose turn it is to pick the chart
static bool g_pickDone = false;
static int g_cliFd[6] = {-1, -1, -1, -1, -1, -1};
static bool g_cliReady[6] = {false, false, false, false, false, false};

// last round's ranking: kept on screen until the next round's chart is picked
struct LastRes {
    char name[48];
    int score;
    int accH;
    int slot;
};
static LastRes g_last[6];
static int g_lastCount = 0;
static bool g_resClosed = false;
static int g_resTouch = -1;

static bool g_myFin = false;
static int g_baseScore = 0;
static float g_liveWait = 0;
static float g_hudWait = 0;

// round flow: the chooser picks, both select the chart, both ready -> 3 s countdown -> both start
static bool g_myConfirm = false;
static bool g_peerConfirm = false;
static bool g_pickPending = false;
static bool g_selected = false;
static bool g_readySent = false;
static bool g_peerReady = false;
static bool g_started = false;
static int g_prepTries = 0;
static float g_prepWait = 0;
static int g_startTries = 0;
static float g_startWait = 0;
static float g_countdown = 0;
static int g_countShown = 0;
static char g_pendingId[160] = {0};
static char g_pendingLv[32] = {0};
static char g_boxMsg[120] = {0};
static float g_boxMsgTime = 0;

// the live / result HUD: one small draggable box, handled with raw touches (no EventSystem needed)
static const float kBoxW = 340.f, kBoxH = 194.f;
static Vec2 g_boxPos{0, 0};
static bool g_boxPosInit = false;
static Vec2 g_boxGrab{0, 0};
static int g_boxTouch = -1;
static int g_boxPress = 0;
static bool g_boxMoved = false;
static Vec2 g_boxStart{0, 0};
static bool g_boxBtnEnabled = false;
static bool g_boxBtn2Enabled = false;
static bool g_boxMin = false;
static float g_resultWait = 0;

static const float kMiniW = 160.f, kMiniH = 44.f;
static Vec2 g_miniPos{0, 0};
static bool g_miniPosInit = false;
static Vec2 g_miniGrab{0, 0};
static int g_miniTouch = -1;
static bool g_miniMoved = false;
static Vec2 g_miniStart{0, 0};

struct NetEvent {
    int gen;
    int slot;
    int kind;
    char text[320];
};
enum { EV_LINE = 1, EV_DISC = 2, EV_ERR = 3 };
static NetEvent g_ev[48];
static int g_evHead = 0, g_evTail = 0;

static char g_out[32][224];
static int g_outHead = 0, g_outTail = 0;

struct Room {
    uint32_t ip;
    uint16_t port;
    int tick;
    char name[48];
};
static Room g_rooms[8];
static int g_roomCount = 0;
static int g_roomVer = 0;
static int g_roomSeen = 0;
static volatile int g_discGen = 0;
static bool g_discRunning = false;

static void evPushSlot(int gen, int slot, int kind, const char* text) {
    lockNow();
    int nh = (g_evHead + 1) % 48;
    if (nh != g_evTail) {
        g_ev[g_evHead].gen = gen;
        g_ev[g_evHead].slot = slot;
        g_ev[g_evHead].kind = kind;
        copyStr(g_ev[g_evHead].text, sizeof g_ev[g_evHead].text, text);
        g_evHead = nh;
    }
    unlockNow();
}

static void evPush(int gen, int kind, const char* text) { evPushSlot(gen, 0, kind, text); }

static void netBroadcast(const char* line, int exceptSlot);

static void outPush(const char* line) {
    if (g_host) {  // the host's own actions go to every client straight away
        char b[340];
        snprintf(b, sizeof b, "EV\t1\t%s", line);
        netBroadcast(b, 0);
        return;
    }
    lockNow();
    int nh = (g_outHead + 1) % 32;
    if (nh != g_outTail) {
        copyStr(g_out[g_outHead], sizeof g_out[g_outHead], line);
        g_outHead = nh;
    }
    unlockNow();
}

static bool outPop(char* dst, int cap) {
    bool got = false;
    lockNow();
    if (g_outTail != g_outHead) {
        copyStr(dst, cap, g_out[g_outTail]);
        g_outTail = (g_outTail + 1) % 32;
        got = true;
    }
    unlockNow();
    return got;
}

static void outClear() {
    lockNow();
    g_outTail = g_outHead = 0;
    unlockNow();
}

static void roomsClear() {
    lockNow();
    g_roomCount = 0;
    g_roomVer++;
    unlockNow();
}

static uint16_t htons16(uint16_t v) { return __builtin_bswap16(v); }

static void ipText(uint32_t net, char* out, int cap) {
    unsigned char* b = (unsigned char*)&net;
    snprintf(out, cap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}

static uint32_t ipFromBytes(unsigned a, unsigned b, unsigned c, unsigned d) {
    uint32_t v = 0;
    unsigned char* p = (unsigned char*)&v;
    p[0] = (unsigned char)a;
    p[1] = (unsigned char)b;
    p[2] = (unsigned char)c;
    p[3] = (unsigned char)d;
    return v;
}

static bool ipv4FromText(const char* s, uint32_t* out) {
    int parts[4];
    int np = 0, cur = -1;
    for (const char* p = s;; p++) {
        char ch = *p;
        if (ch >= '0' && ch <= '9') {
            if (cur < 0) cur = 0;
            cur = cur * 10 + (ch - '0');
            if (cur > 255) return false;
        } else if (ch == '.' || ch == 0) {
            if (cur < 0 || np >= 4) return false;
            parts[np++] = cur;
            cur = -1;
            if (!ch) break;
        } else {
            return false;
        }
    }
    if (np != 4) return false;
    *out = ipFromBytes(parts[0], parts[1], parts[2], parts[3]);
    return true;
}

static uint32_t resolveHost(const char* host, uint16_t port) {
    uint32_t ip = 0;
    if (ipv4FromText(host, &ip)) return ip;
    addrInfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = K_AF_INET;
    hints.ai_socktype = K_SOCK_STREAM;
    char service[12];
    snprintf(service, sizeof service, "%u", (unsigned)port);
    addrInfo* res = nullptr;
    int rc = getaddrinfo(host, service, &hints, &res);
    if (rc != 0 || !res) {
        LOG("online: resolve %s failed (%d)", host, rc);
        return 0;
    }
    for (addrInfo* a = res; a; a = a->ai_next) {
        if (!a->ai_addr || a->ai_addr->sa_family != K_AF_INET) continue;
        ip = ((sockaddr_in*)a->ai_addr)->sin_addr.s_addr;
        if (ip) break;
    }
    freeaddrinfo(res);
    if (ip) {
        char t[40];
        ipText(ip, t, sizeof t);
        LOG("online: %s -> %s", host, t);
    }
    return ip;
}

static int toInt(const char* p) {
    int v = 0, sign = 1;
    if (*p == '-') {
        sign = -1;
        p++;
    }
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    return v * sign;
}

static float toFloat(const char* p) {
    int sign = 1;
    if (*p == '-') {
        sign = -1;
        p++;
    }
    double v = 0, frac = 0, mul = 0.1;
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    if (*p == '.') {
        p++;
        while (*p >= '0' && *p <= '9') {
            frac += (*p++ - '0') * mul;
            mul *= 0.1;
        }
    }
    return (float)(sign * (v + frac));
}

static const char* nextField(const char* p, char* out, int cap) {
    int i = 0;
    while (*p && *p != '\t') {
        if (out && i < cap - 1) out[i++] = *p;
        p++;
    }
    if (out && cap > 0) out[i] = 0;
    if (*p == '\t') p++;
    return p;
}

static bool parseAddr(const char* s, char* host, int hostCap, uint16_t* port) {
    if (!s || !host || hostCap < 2) return false;
    configLoad();
    const char* colon = nullptr;
    for (const char* p = s; *p; p++)
        if (*p == ':') colon = p;
    int hlen = colon ? (int)(colon - s) : (int)strlen(s);
    if (hlen <= 0 || hlen >= hostCap) return false;
    for (int i = 0; i < hlen; i++) {
        char ch = s[i];
        bool ok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  ch == '.' || ch == '-';
        if (!ok) return false;
    }
    memcpy(host, s, (size_t)hlen);
    host[hlen] = 0;
    int pv = kTcpPort;
    if (colon) {
        const char* p = colon + 1;
        if (!*p) return false;
        int v = 0;
        for (; *p; p++) {
            if (*p < '0' || *p > '9') return false;
            v = v * 10 + (*p - '0');
            if (v > 65535) return false;
        }
        pv = v;
    }
    *port = (uint16_t)pv;
    return true;
}

static void setTimeouts(int fd) {
    timeval2 tv;
    tv.tv_sec = 0;
    tv.tv_usec = 200000;
    setsockopt(fd, K_SOL_SOCKET, K_SO_RCVTIMEO, &tv, sizeof tv);
    tv.tv_usec = 800000;
    setsockopt(fd, K_SOL_SOCKET, K_SO_SNDTIMEO, &tv, sizeof tv);
}

static int sendFlags() {
#if defined(__APPLE__)
    return 0;
#else
    return 0x4000;
#endif
}

static void noSigpipe(int fd) {
#if defined(__APPLE__)
    int on = 1;
    setsockopt(fd, K_SOL_SOCKET, K_SO_NOSIGPIPE, &on, sizeof on);
#else
    (void)fd;
#endif
}

static bool sendAll(int fd, const char* p, int n) {
    while (n > 0) {
        ssize_t w = send(fd, p, (size_t)n, sendFlags());
        if (w <= 0) return false;
        p += w;
        n -= (int)w;
    }
    return true;
}

static bool sendLine(int fd, const char* line) {
    char buf[320];
    snprintf(buf, sizeof buf, "%s\n", line);
    return sendAll(fd, buf, (int)strlen(buf));
}

static bool flushOut(int fd) {
    char line[224];
    while (outPop(line, sizeof line)) {
        if (!sendLine(fd, line)) return false;
    }
    return true;
}

static void netBroadcast(const char* line, int exceptSlot) {
    int fds[6];
    lockNow();
    for (int s = 1; s <= 5; s++) fds[s] = g_cliReady[s] ? g_cliFd[s] : -1;
    unlockNow();
    for (int s = 1; s <= 5; s++)
        if (s != exceptSlot && fds[s] >= 0) sendLine(fds[s], line);
}

static void rksField(char* out, int cap, float r) {
    out[0] = 0;
    if (r < 0) return;
    int h = (int)(r * 1000 + 0.5f);
    snprintf(out, cap, "%d.%03d", h / 1000, h % 1000);
}

static void recvLoop(int fd, int gen, int slot, bool flush) {
    char acc[1024];
    int al = 0;
    while (gen == g_linkGen && !g_linkStop) {
        if (flush && !flushOut(fd)) break;
        if (al > (int)sizeof(acc) - 260) al = 0;
        ssize_t n = recv(fd, acc + al, (size_t)(sizeof(acc) - 1 - al), 0);
        if (n > 0) {
            al += (int)n;
            acc[al] = 0;
            int start = 0;
            for (int i = 0; i < al; i++) {
                if (acc[i] != '\n') continue;
                int e = i;
                if (e > start && acc[e - 1] == '\r') e--;
                acc[e] = 0;
                if (acc[start]) evPushSlot(gen, slot, EV_LINE, acc + start);
                acc[i] = 0;
                start = i + 1;
            }
            if (start > 0) {
                int rem = al - start;
                if (rem > 0) memmove(acc, acc + start, (size_t)rem);
                al = rem;
                acc[al] = 0;
            }
            continue;
        }
        if (n == 0) {
            if (gen == g_linkGen && !g_linkStop) evPushSlot(gen, slot, EV_DISC, "peer closed");
            return;
        }
    }
}

struct HostArg {
    int gen;
    int fd;
};

struct ClientArg {
    int gen;
    int slot;
    int fd;
};

static void* clientThread(void* p) {
    ClientArg* a = (ClientArg*)p;
    int gen = a->gen, slot = a->slot, fd = a->fd;
    free(a);
    noSigpipe(fd);
    setTimeouts(fd);
    char rk[24], buf[300];
    rksField(rk, sizeof rk, g_myRks);
    snprintf(buf, sizeof buf, "WELCOME\t%d\t%s\t%s", slot, g_netName, rk);
    sendLine(fd, buf);
    // roster snapshot: host + everyone already in the lobby
    char snap[5][180];
    int n = 0;
    lockNow();
    for (int s = 1; s <= 5 && n < 5; s++) {
        if (s == slot) continue;
        if (s != 1 && !g_pl[s].used) continue;
        char r[24];
        rksField(r, sizeof r, s == 1 ? g_myRks : g_pl[s].rks);
        snprintf(snap[n], sizeof snap[n], "JOIN\t%d\t%s\t%s", s, s == 1 ? g_netName : g_pl[s].name, r);
        n++;
    }
    unlockNow();
    for (int i = 0; i < n; i++) sendLine(fd, snap[i]);
    lockNow();
    if (g_cliFd[slot] == fd) g_cliReady[slot] = true;
    unlockNow();
    recvLoop(fd, gen, slot, false);
    lockNow();
    if (g_cliFd[slot] == fd) {
        g_cliFd[slot] = -1;
        g_cliReady[slot] = false;
    }
    unlockNow();
    close(fd);
    return nullptr;
}

static void* hostThread(void* p) {
    HostArg* a = (HostArg*)p;
    int gen = a->gen, srv = a->fd;
    free(a);
    listen(srv, 4);
    fcntl(srv, K_F_SETFL, K_O_NONBLOCK);
    int us = socket(K_AF_INET, K_SOCK_DGRAM, 0);
    if (us >= 0) {
        int on = 1;
        setsockopt(us, K_SOL_SOCKET, K_SO_BROADCAST, &on, sizeof on);
    }
    int tick = 0;
    while (gen == g_linkGen && !g_linkStop) {
        if (us >= 0 && ++tick % 40 == 0) {
            char msg[220];
            snprintf(msg, sizeof msg, "PHILOT1\t%d\t%s", g_port, g_netName);
            sockaddr_in to;
            memset(&to, 0, sizeof to);
#if defined(__APPLE__)
            to.sin_len = sizeof to;
#endif
            to.sin_family = K_AF_INET;
            to.sin_port = htons16((uint16_t)kUdpPort);
            to.sin_addr.s_addr = 0xffffffffu;
            sendto(us, msg, strlen(msg), 0, (sockaddr*)&to, sizeof to);
        }
        sockaddr_in from;
        unsigned int fl = sizeof from;
        int c = accept(srv, (sockaddr*)&from, &fl);
        if (c < 0) {
            usleep(50000);
            continue;
        }
        fcntl(c, K_F_SETFL, 0);
        if (g_phase != OL_HOSTING && g_phase != OL_LOBBY) {
            sendLine(c, "BUSY");
            close(c);
            continue;
        }
        int slot = -1;
        lockNow();
        for (int s = 2; s <= 5; s++) {
            if (g_cliFd[s] < 0) {
                g_cliFd[s] = c;
                g_cliReady[s] = false;
                slot = s;
                break;
            }
        }
        unlockNow();
        if (slot < 0) {
            sendLine(c, "FULL");
            close(c);
            continue;
        }
        ClientArg* ca = (ClientArg*)malloc(sizeof(ClientArg));
        void* th = nullptr;
        if (ca) {
            ca->gen = gen;
            ca->slot = slot;
            ca->fd = c;
            if (pthread_create(&th, nullptr, clientThread, ca) == 0) {
                pthread_detach(th);
                LOG("online: client joined slot P%d", slot);
                continue;
            }
            free(ca);
        }
        lockNow();
        if (g_cliFd[slot] == c) g_cliFd[slot] = -1;
        unlockNow();
        close(c);
    }
    if (us >= 0) close(us);
    close(srv);
    return nullptr;
}

struct JoinArg {
    int gen;
    char host[96];
    uint16_t port;
};

static bool connectTimeout(int fd, uint32_t ip, uint16_t port, int ms, int gen) {
    sockaddr_in a;
    memset(&a, 0, sizeof a);
#if defined(__APPLE__)
    a.sin_len = sizeof a;
#endif
    a.sin_family = K_AF_INET;
    a.sin_port = htons16(port);
    a.sin_addr.s_addr = ip;
    fcntl(fd, K_F_SETFL, K_O_NONBLOCK);
    int r = connect(fd, (sockaddr*)&a, sizeof a);
    if (r == 0) {
        fcntl(fd, K_F_SETFL, 0);
        return true;
    }
    int waited = 0;
    while (waited < ms && gen == g_linkGen && !g_linkStop) {
        fdset wf;
        memset(&wf, 0, sizeof wf);
        wf.bits[fd / (8 * (int)sizeof(unsigned long))] |= 1ul << (fd % (8 * (int)sizeof(unsigned long)));
        timeval2 tv;
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
        int n = select(fd + 1, nullptr, &wf, nullptr, &tv);
        if (n > 0) {
            int err = 0;
            unsigned int len = sizeof err;
            getsockopt(fd, K_SOL_SOCKET, K_SO_ERROR, &err, &len);
            fcntl(fd, K_F_SETFL, 0);
            return err == 0;
        }
        waited += 200;
    }
    fcntl(fd, K_F_SETFL, 0);
    return false;
}

static void* joinThread(void* p) {
    JoinArg* a = (JoinArg*)p;
    int gen = a->gen;
    char host[96];
    copyStr(host, sizeof host, a->host);
    uint16_t port = a->port;
    free(a);
    if (gen != g_linkGen || g_linkStop) return nullptr;
    uint32_t ip = resolveHost(host, port);
    if (!ip) {
        if (gen == g_linkGen && !g_linkStop) evPush(gen, EV_ERR, "resolve");
        return nullptr;
    }
    int fd = socket(K_AF_INET, K_SOCK_STREAM, 0);
    if (fd < 0) {
        if (gen == g_linkGen) evPush(gen, EV_ERR, "socket");
        return nullptr;
    }
    noSigpipe(fd);
    if (!connectTimeout(fd, ip, port, 8000, gen)) {
        close(fd);
        if (gen == g_linkGen && !g_linkStop) evPush(gen, EV_ERR, "connect");
        return nullptr;
    }
    setTimeouts(fd);
    char buf[300];
    char rk[24];
    rksField(rk, sizeof rk, g_myRks);
    snprintf(buf, sizeof buf, "HELLO\t%s\t%s", g_netName, rk);
    sendLine(fd, buf);
    recvLoop(fd, gen, 0, true);
    close(fd);
    return nullptr;
}

static void* discThread(void* p) {
    int gen = (int)(long)p;
    int fd = socket(K_AF_INET, K_SOCK_DGRAM, 0);
    if (fd >= 0) {
        int on = 1;
        setsockopt(fd, K_SOL_SOCKET, K_SO_REUSEADDR, &on, sizeof on);
        sockaddr_in a;
        memset(&a, 0, sizeof a);
#if defined(__APPLE__)
        a.sin_len = sizeof a;
#endif
        a.sin_family = K_AF_INET;
        a.sin_port = htons16((uint16_t)kUdpPort);
        a.sin_addr.s_addr = 0;
        if (bind(fd, (sockaddr*)&a, sizeof a) < 0) {
            close(fd);
            fd = -1;
        }
    }
    if (fd >= 0) setTimeouts(fd);
    int tick = 0;
    while (gen == g_discGen) {
        tick++;
        lockNow();
        int w = 0;
        for (int i = 0; i < g_roomCount; i++) {
            if (tick - g_rooms[i].tick < 16) {
                if (w != i) g_rooms[w] = g_rooms[i];
                w++;
            }
        }
        if (w != g_roomCount) {
            g_roomCount = w;
            g_roomVer++;
        }
        unlockNow();
        if (fd < 0) {
            usleep(200000);
            continue;
        }
        sockaddr_in from;
        unsigned int fl = sizeof from;
        char b[300];
        ssize_t n = recvfrom(fd, b, sizeof b - 1, 0, (sockaddr*)&from, &fl);
        if (n > 0) {
            b[n] = 0;
            if (startsWith(b, "PHILOT1\t")) {
                const char* q = b + 8;
                int pv = toInt(q);
                while (*q && *q != '\t') q++;
                if (*q == '\t') q++;
                if (pv > 0 && pv <= 65535) {
                    lockNow();
                    int idx = -1;
                    for (int i = 0; i < g_roomCount; i++)
                        if (g_rooms[i].ip == from.sin_addr.s_addr && g_rooms[i].port == (uint16_t)pv) idx = i;
                    bool changed = false;
                    if (idx < 0 && g_roomCount < 8) {
                        idx = g_roomCount++;
                        changed = true;
                    }
                    if (idx >= 0) {
                        Room& r = g_rooms[idx];
                        r.ip = from.sin_addr.s_addr;
                        r.port = (uint16_t)pv;
                        r.tick = tick;
                        if (strcmp(r.name, q) != 0) {
                            copyStr(r.name, sizeof r.name, q);
                            changed = true;
                        }
                        if (changed) g_roomVer++;
                    }
                    unlockNow();
                }
            }
        }
    }
    if (fd >= 0) close(fd);
    return nullptr;
}

static void localIpDefault(char* out, int cap) {
    out[0] = 0;
    int s = socket(K_AF_INET, K_SOCK_DGRAM, 0);
    if (s < 0) return;
    sockaddr_in a;
    memset(&a, 0, sizeof a);
#if defined(__APPLE__)
    a.sin_len = sizeof a;
#endif
    a.sin_family = K_AF_INET;
    a.sin_port = htons16(53);
    a.sin_addr.s_addr = ipFromBytes(8, 8, 8, 8);
    if (connect(s, (sockaddr*)&a, sizeof a) == 0) {
        sockaddr_in l;
        unsigned int len = sizeof l;
        if (getsockname(s, (sockaddr*)&l, &len) == 0) ipText(l.sin_addr.s_addr, out, cap);
    }
    close(s);
}

// 0 = tunnel (Tailscale / ZeroTier / WireGuard / tun), 1 = the default-route address, 2 = plain LAN.
static int ipRank(const char* ip, const char* ifname, bool isDefault) {
    int a = 0, b = 0;
    if (ip && ip[0]) {
        for (const char* p = ip; *p && *p != '.'; p++) a = a * 10 + (*p - '0');
        const char* q = ip;
        while (*q && *q != '.') q++;
        if (*q == '.')
            for (q++; *q && *q != '.'; q++) b = b * 10 + (*q - '0');
    }
    if (a == 100 && b >= 64 && b <= 127) return 0;  // Tailscale CGNAT 100.64.0.0/10
    if (ifname && hasSub(ifname, "tun")) return 0;
    if (ifname && hasSub(ifname, "tap")) return 0;
    if (ifname && hasSub(ifname, "wg")) return 0;
    if (ifname && hasSub(ifname, "zt")) return 0;
    if (ifname && hasSub(ifname, "tail")) return 0;
    if (ifname && hasSub(ifname, "vpn")) return 0;
    if (ifname && hasSub(ifname, "ppp")) return 0;
    return isDefault ? 1 : 2;
}

static void ipPush(char list[][40], int* ranks, int& n, int max, const char* ip, int rank) {
    if (!ip || !ip[0]) return;
    if (strcmp(ip, "0.0.0.0") == 0 || strcmp(ip, "127.0.0.1") == 0) return;
    if (ip[0] == '1' && ip[1] == '6' && ip[2] == '9' && ip[3] == '.') return;
    for (int i = 0; i < n; i++)
        if (strcmp(list[i], ip) == 0) {
            if (rank < ranks[i]) ranks[i] = rank;
            return;
        }
    if (n < max) {
        copyStr(list[n], 40, ip);
        ranks[n++] = rank;
    }
}

// every IPv4 of this device (Wi-Fi, hotspot, VPN / ZeroTier / Tailscale tunnels), tunnels first so the address a
// port-forward user needs to share is the one shown big at the top
static void localIps() {
    char list[8][40];
    int ranks[8];
    int n = 0;
    char def[40] = {0};
    localIpDefault(def, sizeof def);
    ipPush(list, ranks, n, 8, def, ipRank(def, "", true));
    struct ifaddrs* head = nullptr;
    if (getifaddrs(&head) == 0) {
        for (struct ifaddrs* a = head; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != K_AF_INET) continue;
            char ip[40];
            ipText(((sockaddr_in*)a->ifa_addr)->sin_addr.s_addr, ip, sizeof ip);
            ipPush(list, ranks, n, 8, ip, ipRank(ip, a->ifa_name, strcmp(ip, def) == 0));
        }
        freeifaddrs(head);
    }
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (ranks[j] < ranks[i]) {
                int r = ranks[i];
                ranks[i] = ranks[j];
                ranks[j] = r;
                char t[40];
                copyStr(t, sizeof t, list[i]);
                copyStr(list[i], sizeof list[i], list[j]);
                copyStr(list[j], sizeof list[j], t);
            }
    g_localIp[0] = 0;
    g_localIps[0] = 0;
    if (n > 0) copyStr(g_localIp, sizeof g_localIp, list[0]);
    int at = 0;
    for (int i = 1; i < n && i < 4 && at < (int)sizeof(g_localIps) - 4; i++)
        at += snprintf(g_localIps + at, sizeof(g_localIps) - at, "%s%s", i > 1 ? ", " : "", list[i]);
    if (g_localIp[0]) LOG("online: local ip %s%s%s", g_localIp, g_localIps[0] ? " / " : "", g_localIps);
}

// ------------------------------------------------------------------ ui

struct UiHandles {
    Handle root, dim, card, box, countBox, mini;
    Handle boxRow1, boxRow2, boxRow3, boxStatus, boxBtn, boxBtnText, boxClose, boxCloseText;
    Handle boxBtn2, boxBtn2Text;
    Handle boxMinBtn, boxMinText, boxMinHit;
    Handle miniBg, miniText;
    Handle count, countSub;
    Handle resCard, resTitle, resClose, resCloseText, resRows[5];
    Handle pickCard, pickTitle, pickSub;
};

static UiHandles U;
static bool g_dirty = false;

static int playerCount() {
    int n = 0;
    for (int s = 1; s <= 5; s++)
        if (g_pl[s].used) n++;
    return n;
}

static int firstOpponent() {
    for (int s = 2; s <= 5; s++)
        if (g_pl[s].used) return s;
    return 0;
}

static void syncPeer() {
    int p = firstOpponent();
    if (!p) {
        g_peerName[0] = 0;
        g_peerRks = -1;
        g_peerScore = 0;
        g_peerAccH = 0;
        g_peerFin = false;
        return;
    }
    copyStr(g_peerName, sizeof g_peerName, g_pl[p].name);
    g_peerRks = g_pl[p].rks;
    g_peerScore = g_pl[p].score;
    g_peerAccH = g_pl[p].accH;
    g_peerFin = g_pl[p].fin;
}

static void resetPeer() {
    for (int s = 1; s <= 5; s++) g_pl[s] = Player{};
    g_lastCount = 0;
    g_picker = 1;
    g_pickDone = false;
    g_mySlot = g_host ? 1 : 0;
    syncPeer();
}

static bool allReady() {
    int n = 0;
    for (int s = 1; s <= 5; s++) {
        if (!g_pl[s].used) continue;
        if (!g_pl[s].ready) return false;
        n++;
    }
    return n >= 2;
}

static bool allFin() {
    int n = 0;
    for (int s = 1; s <= 5; s++) {
        if (!g_pl[s].used) continue;
        if (!g_pl[s].fin) return false;
        n++;
    }
    return n >= 2;
}

static bool allConfirm() {
    int n = 0;
    for (int s = 1; s <= 5; s++) {
        if (!g_pl[s].used) continue;
        if (!g_pl[s].confirm) return false;
        n++;
    }
    return n >= 2;
}

static int nextPicker(int from) {
    for (int k = 1; k <= 5; k++) {
        int s = (from - 1 + k) % 5 + 1;
        if (g_pl[s].used) return s;
    }
    return 1;
}

static void captureResults() {
    g_lastCount = 0;
    for (int s = 1; s <= 5; s++) {
        if (!g_pl[s].used) continue;
        LastRes& r = g_last[g_lastCount++];
        r.slot = s;
        copyStr(r.name, sizeof r.name, g_pl[s].name);
        r.score = g_pl[s].score;
        r.accH = g_pl[s].accH;
    }
    for (int i = 1; i < g_lastCount; i++) {
        LastRes v = g_last[i];
        int j = i - 1;
        while (j >= 0 && (g_last[j].score < v.score || (g_last[j].score == v.score && g_last[j].accH < v.accH))) {
            g_last[j + 1] = g_last[j];
            j--;
        }
        g_last[j + 1] = v;
    }
}

static void resetMatch() {
    g_myFin = false;
    g_baseScore = O.score;
    g_liveWait = 0;
    g_hudWait = 0;
    for (int s = 1; s <= 5; s++) {
        g_pl[s].score = 0;
        g_pl[s].accH = 0;
        g_pl[s].fin = false;
        g_pl[s].ready = false;
        g_pl[s].confirm = false;
    }
    g_myConfirm = false;
    g_peerConfirm = false;
    g_pickPending = false;
    g_pickDone = false;
    g_selected = false;
    g_readySent = false;
    g_peerReady = false;
    g_started = false;
    g_prepTries = 0;
    g_prepWait = 0;
    g_startTries = 0;
    g_startWait = 0;
    g_countdown = 0;
    g_countShown = 0;
    g_pendingId[0] = 0;
    g_pendingLv[0] = 0;
    g_boxMsg[0] = 0;
    g_boxMsgTime = 0;
    g_resultWait = 0;
    O.finished = false;
    O.playing = false;
    syncPeer();
}

static void setBoxMsg(const char* msg) {
    copyStr(g_boxMsg, sizeof g_boxMsg, msg ? msg : "");
    g_boxMsgTime = 2.5f;
}

static void setStatus(const char* msg) { copyStr(g_statusMsg, sizeof g_statusMsg, msg); }

static void clientsClear() {
    lockNow();
    for (int i = 1; i <= 5; i++) {
        g_cliFd[i] = -1;
        g_cliReady[i] = false;
    }
    unlockNow();
}

static void linkCancel() {
    g_linkStop = 1;
    g_linkGen++;
    g_curGen = 0;
    outClear();
    clientsClear();
}

static int linkBegin() {
    outClear();
    clientsClear();
    g_linkStop = 0;
    int gen = ++g_linkGen;
    g_curGen = gen;
    return gen;
}

static void discStop() {
    g_discGen++;
    g_discRunning = false;
    roomsClear();
}

static void discStart() {
    if (g_discRunning) return;
    g_discRunning = true;
    int gen = ++g_discGen;
    void* th = nullptr;
    if (pthread_create(&th, nullptr, discThread, (void*)(long)gen) == 0) pthread_detach(th);
}

static void snapshotMe() {
    readName();
    copyStr(g_myName, sizeof g_myName, O.name);
    g_myRks = readRks();
    copyStr(g_netName, sizeof g_netName, g_myName);
}

static void onlineBackToMenu();

static void onlineHost() {
    snapshotMe();
    configLoad();
    int port = kTcpPort;
    int fd = socket(K_AF_INET, K_SOCK_STREAM, 0);
    if (fd < 0) {
        setStatus(T("无法创建房间", "Could not open a room"));
        g_dirty = true;
        return;
    }
    int on = 1;
    setsockopt(fd, K_SOL_SOCKET, K_SO_REUSEADDR, &on, sizeof on);
    sockaddr_in a;
    memset(&a, 0, sizeof a);
#if defined(__APPLE__)
    a.sin_len = sizeof a;
#endif
    a.sin_family = K_AF_INET;
    a.sin_port = htons16((uint16_t)port);
    a.sin_addr.s_addr = 0;
    if (bind(fd, (sockaddr*)&a, sizeof a) != 0) {
        close(fd);
        char b[96];
        snprintf(b, sizeof b, T("端口 %d 被占用，请稍后再试", "Port %d is busy, try again later"), port);
        setStatus(b);
        g_dirty = true;
        return;
    }
    listen(fd, 4);
    discStop();
    g_host = true;
    resetPeer();
    g_mySlot = 1;
    g_pl[1].used = true;
    copyStr(g_pl[1].name, sizeof g_pl[1].name, g_myName[0] ? g_myName : "Host");
    g_pl[1].rks = g_myRks;
    syncPeer();
    g_port = port;
    g_statusMsg[0] = 0;
    localIps();
    int gen = linkBegin();
    HostArg* ha = (HostArg*)malloc(sizeof(HostArg));
    if (!ha) {
        close(fd);
        setStatus(T("内存不足", "Out of memory"));
        g_dirty = true;
        return;
    }
    ha->gen = gen;
    ha->fd = fd;
    g_phase = OL_HOSTING;
    void* th = nullptr;
    if (pthread_create(&th, nullptr, hostThread, ha) != 0) {
        free(ha);
        close(fd);
        linkCancel();
        setStatus(T("无法创建房间", "Could not open a room"));
        g_dirty = true;
        return;
    }
    pthread_detach(th);
    g_phase = OL_HOSTING;
    g_dirty = true;
    LOG("online: hosting on %s:%d as %s", g_localIp, port, g_myName);
}

static void onlineJoin(const char* host, uint16_t port, const char* shown) {
    snapshotMe();
    discStop();
    g_host = false;
    resetPeer();
    g_mySlot = 0;
    g_port = port;
    g_statusMsg[0] = 0;
    copyStr(g_ipBuf, sizeof g_ipBuf, shown ? shown : "");
    int gen = linkBegin();
    JoinArg* a = (JoinArg*)malloc(sizeof(JoinArg));
    if (!a) {
        setStatus(T("内存不足", "Out of memory"));
        g_phase = OL_MENU;
        g_dirty = true;
        return;
    }
    a->gen = gen;
    copyStr(a->host, sizeof a->host, host ? host : "");
    a->port = port;
    void* th = nullptr;
    if (pthread_create(&th, nullptr, joinThread, a) != 0) {
        free(a);
        linkCancel();
        setStatus(T("无法连接", "Could not connect"));
        g_phase = OL_MENU;
        g_dirty = true;
        return;
    }
    pthread_detach(th);
    g_phase = OL_JOINING;
    g_dirty = true;
    LOG("online: joining %s:%d", shown ? shown : "", (int)port);
}

static void imeClose();

static void onlineBackToMenu() {
    imeClose();
    linkCancel();
    discStart();
    g_host = false;
    resetPeer();
    resetMatch();
    g_phase = OL_MENU;
    g_dirty = true;
}

static void onlineCloseUi() {
    imeClose();
    linkCancel();
    discStop();
    g_host = false;
    resetPeer();
    resetMatch();
    g_phase = OL_CLOSED;
    g_boxTouch = -1;
    g_boxPress = 0;
    g_boxMoved = false;
    g_dirty = true;
}

static int levelIndexOf(Obj* song, const char* lv) {
    if (!song) return -1;
    int fLevels = O.songLevels >= 0 ? O.songLevels : fieldOffset(il2cpp_object_get_class(song), "levels");
    void** levels = nullptr;
    int n = fLevels >= 0 ? seq(fld<Obj*>(song, fLevels), &levels) : 0;
    for (int i = 0; i < n; i++) {
        char s[32] = {0};
        if (levels[i] && utf8((Il2CppString*)levels[i], s, sizeof s) > 0 && strcmp(s, lv) == 0) return i;
    }
    if (strcmp(lv, "EZ") == 0) return 0;
    if (strcmp(lv, "HD") == 0) return 1;
    if (strcmp(lv, "IN") == 0) return 2;
    if (strcmp(lv, "AT") == 0) return 3;
    return -1;
}

// read the song / difficulty currently selected in SongSelector
static bool readSelection(char* id, int idCap, char* lv, int lvCap) {
    id[0] = lv[0] = 0;
    Il2CppClass* SS = findClass("", "SongSelector");
    Il2CppClass* Item = findClass("", "SongSelectorItem");
    Il2CppClass* Song = findClass("", "SongsItem");
    if (!SS || !Item || !Song) return false;
    Obj* ss = findObjectOfType(SS);
    if (!alive(ss)) return false;
    const MethodInfo* items = findMethod(SS, "get_SongItems", 0);
    int fSong = fieldOffset(SS, "nowSong");
    int fLevel = fieldOffset(SS, "nowLevel");
    int fInfo = fieldOffset(Item, "songInfo");
    int fId = fieldOffset(Song, "songsId");
    if (!items || fSong < 0 || fLevel < 0 || fInfo < 0 || fId < 0) return false;
    Obj* list = callm<Obj*>(items, ss);
    void** e = nullptr;
    int n = list ? seq(list, &e) : 0;
    int idx = fld<int>(ss, fSong);
    int lidx = fld<int>(ss, fLevel);
    if (idx < 0 || idx >= n || !e[idx]) return false;
    Obj* info = fld<Obj*>(e[idx], fInfo);
    if (!info) return false;
    utf8(fld<Il2CppString*>(info, fId), id, idCap);
    void** levels = nullptr;
    int nl = O.songLevels >= 0 ? seq(fld<Obj*>(info, O.songLevels), &levels) : 0;
    if (lidx < 0 || lidx >= nl || !levels[lidx]) return false;
    utf8((Il2CppString*)levels[lidx], lv, lvCap);
    cleanField(id);
    cleanField(lv);
    return id[0] && lv[0];
}

static bool onlineChapterName(const char* s) {
    if (!s || strlen(s) < 7) return false;
    for (const char* p = s; p[6]; p++)
        if ((p[0] == 'c' || p[0] == 'C') && p[1] == 'h' && p[2] == 'a' && p[3] == 'p' && p[4] == 't' &&
            p[5] == 'e' && p[6] == 'r')
            return true;
    return false;
}

// Locate a per-song chapter-ish field. The all-charts collection spans many chapters while a normal
// chapter view only contains one, which lets us tell them apart without relying on UI text.
static int onlineChapterField(Il2CppClass* Song, int* typeOut) {
    if (!Song) return -1;
    for (Il2CppClass* c = Song; c; c = il2cpp_class_get_parent(c)) {
        void* it = nullptr;
        while (FieldInfo* f = il2cpp_class_get_fields(c, &it)) {
            if (il2cpp_field_get_flags(f) & 0x10) continue;  // static
            const char* fn = il2cpp_field_get_name(f);
            if (!onlineChapterName(fn)) continue;
            int tt = il2cpp_type_get_type(il2cpp_field_get_type(f));
            if (tt == IL2CPP_TYPE_I4 || tt == IL2CPP_TYPE_STRING) {
                *typeOut = tt;
                return (int)il2cpp_field_get_offset(f);
            }
        }
    }
    return -1;
}

static void onlineChapterKey(Obj* info, int off, int tt, char* out, int cap) {
    out[0] = 0;
    if (tt == IL2CPP_TYPE_I4) snprintf(out, cap, "%d", fld<int>(info, off));
    else if (tt == IL2CPP_TYPE_STRING) utf8(fld<Il2CppString*>(info, off), out, cap);
}

// The online entry only belongs in the "全部谱面" (all charts) collection. Use per-song chapter data when
// present: all charts mixes chapters, while a chapter folder holds one. Fall back to comparing the list
// size with the full song table. Until the full list is known, keep the entry visible.
static bool onlineEntryAllowedImpl() {
    if (O.totalSongs <= 0) return true;
    Il2CppClass* SS = findClass("", "SongSelector");
    if (!SS) return true;
    Obj* ss = findObjectOfType(SS);
    if (!alive(ss)) return true;
    const MethodInfo* items = findMethod(SS, "get_SongItems", 0);
    Obj* list = items ? callm<Obj*>(items, ss) : nullptr;
    if (!list) return true;
    void** e = nullptr;
    int n = seq(list, &e);
    Il2CppClass* Item = findClass("", "SongSelectorItem");
    Il2CppClass* Song = findClass("", "SongsItem");
    int fInfo = Item ? fieldOffset(Item, "songInfo") : -1;
    int cType = 0;
    int cOff = Song ? onlineChapterField(Song, &cType) : -1;
    bool mixed = false;
    char first[48] = {0}, cur[48];
    if (fInfo >= 0 && cOff >= 0) {
        for (int i = 0; i < n; i++) {
            if (!e[i]) continue;
            Obj* info = fld<Obj*>(e[i], fInfo);
            if (!info) continue;
            onlineChapterKey(info, cOff, cType, cur, sizeof cur);
            if (!cur[0]) continue;
            if (!first[0]) copyStr(first, sizeof first, cur);
            else if (strcmp(first, cur) != 0) {
                mixed = true;
                break;
            }
        }
    }
    bool chapterKnown = cOff >= 0 && first[0] && strcmp(first, "0") != 0 && strcmp(first, "-1") != 0;
    // The all-charts folder can leave out hidden / retired entries, so `totalSongs` (the full table) is often
    // larger than the selector's list. A chapter folder is a small slice, while all charts is at least half.
    bool allowed = n >= O.totalSongs || (long long)n * 2 >= (long long)O.totalSongs;
    static int logged = -2;
    if (n != logged) {
        logged = n;
        LOG("online: song list %d / all %d, chapters %s (entry %s)", n, O.totalSongs,
            chapterKnown ? (mixed ? "mixed" : "single") : "unknown", allowed ? "shown" : "hidden");
    }
    return allowed;
}

// select a song / difficulty in SongSelector without starting it
static bool selectChartById(const char* id, const char* lv) {
    Il2CppClass* SS = findClass("", "SongSelector");
    Il2CppClass* Item = findClass("", "SongSelectorItem");
    Il2CppClass* Song = findClass("", "SongsItem");
    if (!SS || !Item || !Song) return false;
    Obj* ss = findObjectOfType(SS);
    if (!alive(ss)) return false;
    const MethodInfo* items = findMethod(SS, "get_SongItems", 0);
    int fSong = fieldOffset(SS, "nowSong");
    int fLevel = fieldOffset(SS, "nowLevel");
    int fValue = fieldOffset(SS, "nowSongSelectorValue");
    int fInfo = fieldOffset(Item, "songInfo");
    int fId = fieldOffset(Song, "songsId");
    if (!items || fSong < 0 || fLevel < 0 || fInfo < 0 || fId < 0) return false;
    Obj* list = callm<Obj*>(items, ss);
    void** e = nullptr;
    int n = list ? seq(list, &e) : 0;
    int idx = -1;
    Obj* song = nullptr;
    for (int i = 0; i < n; i++) {
        Obj* info = e[i] ? fld<Obj*>(e[i], fInfo) : nullptr;
        if (!info) continue;
        char sid[160] = {0};
        utf8(fld<Il2CppString*>(info, fId), sid, sizeof sid);
        if (sid[0] && strcmp(sid, id) == 0) {
            idx = i;
            song = info;
            break;
        }
    }
    if (idx < 0) return false;
    int lidx = levelIndexOf(song, lv);
    if (lidx < 0) return false;
    fld<int>(ss, fSong) = idx;
    fld<int>(ss, fLevel) = lidx;
    if (fValue >= 0) {
        FieldInfo* vf = il2cpp_class_get_field_from_name(SS, "nowSongSelectorValue");
        if (vf && il2cpp_type_get_type(il2cpp_field_get_type(vf)) == IL2CPP_TYPE_R4)
            fld<float>(ss, fValue) = (float)idx;
    }
    const MethodInfo* setText = findMethod(SS, "SetText", 0);
    if (setText) invokeSafe(setText, ss);
    return true;
}

// press SongSelector's own play button (the chart that selectChartById chose)
static bool pressStart() {
    Il2CppClass* SS = findClass("", "SongSelector");
    Obj* ss = SS ? findObjectOfType(SS) : nullptr;
    if (!alive(ss)) return false;
    int fSong = fieldOffset(SS, "nowSong");
    int idx = fSong >= 0 ? fld<int>(ss, fSong) : 0;
    const MethodInfo* m = findMethod(SS, "NormalStart", 0);
    const char* how = "NormalStart()";
    bool ok = m && invokeSafe(m, ss);
    if (!ok && (m = findMethod(SS, "GameStart", 0))) {
        how = "GameStart()";
        ok = invokeSafe(m, ss);
    }
    if (!ok && (m = findMethod(SS, "GameStart", 1, IL2CPP_TYPE_I4))) {
        how = "GameStart(index)";
        int a = idx;
        void* args[] = {&a};
        ok = invokeSafe(m, ss, args);
    }
    LOG("online: start (song %d) via %s: %s", idx, how, ok ? "ok" : "FAILED");
    return ok;
}

static bool myTurn() { return g_picker == g_mySlot; }

static void hostCount();
static void hostNext();

static void startPickRound(int picker) {
    resetMatch();
    g_picker = picker;
    g_pickDone = false;
    if (g_phase == OL_LOBBY) g_boxMin = false;
    g_phase = OL_PICK;
    g_resClosed = false;
    g_resTouch = -1;
    g_dirty = true;
    LOG("online: pick round (P%d picks, %d players)", g_picker, playerCount());
}

static void startCountdown() {
    if (g_phase != OL_PICK) return;
    g_countdown = 5.0f;
    g_countShown = 5;
    g_phase = OL_COUNTDOWN;
    g_dirty = true;
    LOG("online: countdown 5");
}

static void prepTick(float dt) {
    if (g_phase != OL_PICK || !g_pickPending || g_selected) return;
    g_prepWait += dt;
    if (g_prepWait < 0.25f) return;
    g_prepWait = 0;
    if (selectChartById(g_pendingId, g_pendingLv)) {
        g_selected = true;
        g_prepTries = 0;
        g_dirty = true;
        LOG("online: selected %s %s, waiting for ready", g_pendingId, g_pendingLv);
        return;
    }
    if (++g_prepTries == 1 || g_prepTries % 20 == 0)
        LOG("online: cannot select %s %s yet (%d)", g_pendingId, g_pendingLv, g_prepTries);
    if (g_prepTries == 8) setBoxMsg(T("请先回到选曲界面并选择这首歌", "Return to song select first"));
    if (g_prepTries >= 80) {
        setBoxMsg(T("无法选择这首歌，请检查是否已解锁", "Could not select this song"));
        g_pickPending = false;
    }
}

static void countdownTick(float dt) {
    g_countdown -= dt;
    int n = (int)(g_countdown + 0.999f);
    if (n < 1) n = 1;
    if (n != g_countShown) {
        g_countShown = n;
        Obj* t = (Obj*)U.count.get();
        if (alive(t)) {
            char b[8];
            snprintf(b, sizeof b, "%d", n);
            setText(t, b);
        }
    }
    if (g_countdown <= 0) {
        g_phase = OL_PLAYING;
        resetMatch();
        g_startWait = 0.3f;
        g_dirty = true;
        LOG("online: go");
    }
}

static void startTick(float dt) {
    if (g_started) return;
    g_startWait += dt;
    if (g_startWait < 0.25f) return;
    g_startWait = 0;
    if (pressStart()) {
        g_started = true;
        LOG("online: chart start ok");
        return;
    }
    if (++g_startTries >= 20) {
        g_started = true;
        setBoxMsg(T("无法开始歌曲，请重新选择", "Could not start the song"));
        LOG("online: chart start FAILED");
    }
}

static void applyAction(int slot, const char* line) {
    if (slot < 1 || slot > 5 || !line || !line[0]) return;
    if (startsWith(line, "PICK\t")) {
        if (g_phase != OL_PICK || slot != g_picker || g_pickDone) return;
        char id[160] = {0}, lv[32] = {0};
        const char* p = line + 5;
        p = nextField(p, id, sizeof id);
        nextField(p, lv, sizeof lv);
        if (!id[0] || !lv[0]) return;
        copyStr(g_pendingId, sizeof g_pendingId, id);
        copyStr(g_pendingLv, sizeof g_pendingLv, lv);
        copyStr(O.chartId, sizeof O.chartId, id);
        copyStr(O.chartLevel, sizeof O.chartLevel, lv);
        g_lastCount = 0;  // the previous ranking is cleared once the new chart is picked
        g_pickDone = true;
        g_pickPending = true;
        g_selected = false;
        g_readySent = false;
        g_prepWait = 0.3f;
        g_prepTries = 0;
        for (int s = 1; s <= 5; s++) g_pl[s].ready = false;
        g_dirty = true;
        LOG("online: P%d picked %s %s", slot, id, lv);
        return;
    }
    if (strcmp(line, "READY") == 0) {
        if (g_phase != OL_PICK || !g_pickDone) return;
        g_pl[slot].ready = true;
        if (slot == g_mySlot) g_readySent = true;
        g_dirty = true;
        if (g_host && allReady()) hostCount();
        return;
    }
    if (startsWith(line, "LIVE\t")) {
        if (g_pl[slot].fin) return;
        char f[24];
        const char* p = line + 5;
        p = nextField(p, f, sizeof f);
        g_pl[slot].score = toInt(f);
        p = nextField(p, f, sizeof f);
        g_pl[slot].accH = toInt(f);
        p = nextField(p, f, sizeof f);
        if (toInt(f) != 0) g_pl[slot].fin = true;
        if (slot != g_mySlot) syncPeer();
        return;
    }
    if (startsWith(line, "DONE\t")) {
        char f[24];
        const char* p = line + 5;
        p = nextField(p, f, sizeof f);
        g_pl[slot].score = toInt(f);
        p = nextField(p, f, sizeof f);
        g_pl[slot].accH = toInt(f);
        g_pl[slot].fin = true;
        if (slot == g_mySlot) g_myFin = true;
        syncPeer();
        g_dirty = true;
        LOG("online: P%d done %d (%.2f)", slot, g_pl[slot].score, g_pl[slot].accH / 100.f);
        return;
    }
    if (strcmp(line, "CONFIRM") == 0) {
        if (g_phase != OL_RESULT || !allFin()) return;
        g_pl[slot].confirm = true;
        if (slot == g_mySlot) g_myConfirm = true;
        g_dirty = true;
        if (g_host && allConfirm()) hostNext();
        return;
    }
    if (strcmp(line, "REPICK") == 0) {
        // someone lacks the picked song: restart the round so the picker can choose again
        if (!g_host || g_phase != OL_PICK || !g_pickDone) return;
        char b[32];
        snprintf(b, sizeof b, "REPICK\t%d", g_picker);
        netBroadcast(b, 0);
        startPickRound(g_picker);
        LOG("online: P%d rejected the chart, P%d picks again", slot, g_picker);
        return;
    }
}

// Send one of our own actions: apply it here, then either relay it (host) or queue it for the host.
static void sendAction(const char* line) {
    if (g_mySlot < 1) return;
    if (g_host) {
        char b[340];
        snprintf(b, sizeof b, "EV\t1\t%s", line);
        netBroadcast(b, 0);
    } else {
        outPush(line);
    }
    applyAction(g_mySlot, line);
}

static void finishMe() {
    if (g_myFin) return;
    int accH = (int)(O.acc * 100 + 0.5f);
    if (accH < 0) accH = 0;
    if (accH > 10000) accH = 10000;
    char b[64];
    snprintf(b, sizeof b, "DONE\t%d\t%d", O.score, accH);
    sendAction(b);
    g_phase = OL_RESULT;
    g_resClosed = false;
    g_resTouch = -1;
    g_myConfirm = false;
    g_resultWait = 0;
    g_dirty = true;
    LOG("online: finished %d (%.2f)", O.score, O.acc);
}

static void hostCount() {
    if (!g_host) return;
    if (g_phase != OL_PICK || !g_pickDone) return;
    netBroadcast("COUNT", 0);
    startCountdown();
}

static void hostNext() {
    if (!g_host) return;
    captureResults();
    int p = nextPicker(g_picker);
    char b[32];
    snprintf(b, sizeof b, "NEXT\t%d", p);
    netBroadcast(b, 0);
    startPickRound(p);
    LOG("online: next round, P%d picks", p);
}

static void relayAction(int slot, const char* line) {
    char b[360];
    snprintf(b, sizeof b, "EV\t%d\t%s", slot, line);
    netBroadcast(b, slot);
}

static void hostHello(int slot, const char* line) {
    const char* p = line + 6;
    char nm[64] = {0}, rk[24] = {0};
    p = nextField(p, nm, sizeof nm);
    nextField(p, rk, sizeof rk);
    lockNow();
    Player& pl = g_pl[slot];
    pl.used = true;
    copyStr(pl.name, sizeof pl.name, nm[0] ? nm : "Player");
    pl.rks = rk[0] ? toFloat(rk) : -1;
    char j[160];
    char r[24];
    rksField(r, sizeof r, pl.rks);
    snprintf(j, sizeof j, "JOIN\t%d\t%s\t%s", slot, pl.name, r);
    unlockNow();
    netBroadcast(j, 0);
    syncPeer();
    if (g_phase == OL_HOSTING) g_phase = OL_LOBBY;
    g_dirty = true;
    LOG("online: P%d hello %s", slot, g_pl[slot].name);
}

static void hostSlotLeft(int slot) {
    if (slot < 1 || slot > 5) return;
    g_pl[slot].used = false;
    char b[24];
    snprintf(b, sizeof b, "LEFT\t%d", slot);
    netBroadcast(b, 0);
    if (playerCount() < 2 && g_phase != OL_HOSTING && g_phase != OL_LOBBY) {
        netBroadcast("LOBBY", 0);
        resetMatch();
        g_phase = OL_HOSTING;
        setStatus(T("所有玩家已离开，等待新玩家", "All players left - waiting for new players"));
    } else if (g_phase == OL_PICK && g_picker == slot && !g_pickDone) {
        hostNext();
    }
    syncPeer();
    g_dirty = true;
    LOG("online: P%d left", slot);
}

static void hostStart() {
    if (!g_host) return;
    g_lastCount = 0;
    int p = g_pl[1].used ? 1 : nextPicker(0);
    char b[32];
    snprintf(b, sizeof b, "START\t%d", p);
    netBroadcast(b, 0);
    startPickRound(p);
    LOG("online: match start, P%d picks", p);
}

static void onLine(const char* line) {
    if (startsWith(line, "WELCOME\t")) {
        const char* p = line + 8;
        char f[24];
        p = nextField(p, f, sizeof f);
        int slot = toInt(f);
        if (slot < 1 || slot > 5) slot = 2;
        g_mySlot = slot;
        char nm[64] = {0}, rk[24] = {0};
        p = nextField(p, nm, sizeof nm);
        nextField(p, rk, sizeof rk);
        g_pl[1].used = true;
        copyStr(g_pl[1].name, sizeof g_pl[1].name, nm[0] ? nm : "Host");
        g_pl[1].rks = rk[0] ? toFloat(rk) : -1;
        g_pl[slot].used = true;
        copyStr(g_pl[slot].name, sizeof g_pl[slot].name, g_netName);
        g_pl[slot].rks = g_myRks;
        if (g_phase == OL_JOINING || g_phase == OL_HOSTING) g_phase = OL_LOBBY;
        syncPeer();
        g_dirty = true;
        LOG("online: welcome, I am P%d (host %s)", slot, g_pl[1].name);
        return;
    }
    if (startsWith(line, "JOIN\t")) {
        const char* p = line + 5;
        char f[24];
        p = nextField(p, f, sizeof f);
        int slot = toInt(f);
        char nm[64] = {0}, rk[24] = {0};
        p = nextField(p, nm, sizeof nm);
        nextField(p, rk, sizeof rk);
        if (slot < 1 || slot > 5) return;
        g_pl[slot].used = true;
        copyStr(g_pl[slot].name, sizeof g_pl[slot].name, nm[0] ? nm : "Player");
        g_pl[slot].rks = rk[0] ? toFloat(rk) : -1;
        if (slot == g_mySlot && nm[0]) copyStr(g_netName, sizeof g_netName, nm);
        if (g_phase == OL_JOINING) g_phase = OL_LOBBY;
        syncPeer();
        g_dirty = true;
        LOG("online: P%d joined (%s)", slot, g_pl[slot].name);
        return;
    }
    if (startsWith(line, "LEFT\t")) {
        int slot = toInt(line + 5);
        if (slot < 1 || slot > 5) return;
        if (slot == 1) {
            setStatus(T("房主离开了房间", "The host left the room"));
            onlineBackToMenu();
            return;
        }
        g_pl[slot].used = false;
        syncPeer();
        g_dirty = true;
        return;
    }
    if (startsWith(line, "START\t") || startsWith(line, "NEXT\t")) {
        int p = toInt(line + (line[0] == 'S' ? 6 : 5));
        if (p < 1 || p > 5) p = 1;
        if (line[0] == 'N')
            captureResults();
        else
            g_lastCount = 0;
        startPickRound(p);
        return;
    }
    if (strcmp(line, "COUNT") == 0) {
        startCountdown();
        return;
    }
    if (startsWith(line, "REPICK\t")) {
        int p = toInt(line + 7);
        if (p < 1 || p > 5) p = 1;
        startPickRound(p);
        return;
    }
    if (startsWith(line, "EV\t")) {
        const char* p = line + 3;
        char f[8];
        p = nextField(p, f, sizeof f);
        int slot = toInt(f);
        if (slot >= 1 && slot <= 5) applyAction(slot, p);
        return;
    }
    if (strcmp(line, "LOBBY") == 0) {
        resetMatch();
        g_phase = OL_LOBBY;
        g_dirty = true;
        return;
    }
    if (strcmp(line, "FULL") == 0) {
        setStatus(T("房间已满（最多 5 人）", "The room is full (5 players max)"));
        onlineBackToMenu();
        return;
    }
    if (strcmp(line, "BUSY") == 0) {
        setStatus(T("房主正在对局中，请稍后再试", "The host is in a match, try again later"));
        onlineBackToMenu();
        return;
    }
    if (strcmp(line, "BYE") == 0) {
        setStatus(T("房主离开了房间", "The host left the room"));
        onlineBackToMenu();
    }
}

static void drainEvents() {
    for (;;) {
        NetEvent e;
        bool got = false;
        lockNow();
        if (g_evTail != g_evHead) {
            e = g_ev[g_evTail];
            g_evTail = (g_evTail + 1) % 48;
            got = true;
        }
        unlockNow();
        if (!got) break;
        if (e.gen != g_curGen || g_curGen == 0) continue;
        if (e.kind == EV_LINE) {
            if (g_host && e.slot > 0) {
                if (startsWith(e.text, "HELLO\t"))
                    hostHello(e.slot, e.text);
                else {
                    relayAction(e.slot, e.text);
                    applyAction(e.slot, e.text);
                }
            } else {
                onLine(e.text);
            }
        } else if (e.kind == EV_DISC) {
            if (e.slot > 0) {
                if (g_host) hostSlotLeft(e.slot);
            } else if (g_phase == OL_JOINING || g_phase == OL_LOBBY || g_phase == OL_PICK ||
                       g_phase == OL_COUNTDOWN || g_phase == OL_PLAYING || g_phase == OL_RESULT) {
                setStatus(T("与房主的连接已断开", "Disconnected from the host"));
                onlineBackToMenu();
            }
        } else if (e.kind == EV_ERR) {
            if (g_phase == OL_JOINING) {
                if (strcmp(e.text, "resolve") == 0)
                    setStatus(T("域名解析失败，请检查地址", "Could not resolve the host name"));
                else
                    setStatus(T("连接失败/超时，请检查地址、端口和内网穿透映射",
                                "Connection failed/timed out: check address, port and port forwarding"));
                onlineBackToMenu();
            }
        }
    }
}

static Obj* mkCard(Obj* root, float W, float H) {
    UiColors C = philotUiColors();
    Obj* card = newUI("onlineCard", root);
    place(card, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{W, H});
    image(card, "border", SPR_ROUND, rgb(C.line), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{W + 4, H + 4}, 26);
    image(card, "bg", SPR_ROUND, rgb(C.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{W, H}, 24, true);
    U.card.set(card);
    return card;
}

static Obj* mkText(Obj* p, const char* s, int size, int col, int align, bool bold, float x, float y, float w, float h) {
    return text(p, s, size, rgb(col), align, bold, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{x, y}, Vec2{w, h});
}

static Obj* mkButton(Obj* p, const char* label, float x, float y, float w, float h, bool primary, NativeCallback cb,
                     void* user) {
    UiColors C = philotUiColors();
    int base = primary ? C.accent : C.segBg;
    Obj* b = image(p, "btn", SPR_ROUND, rgb(base), Vec2{0.5f, 0.5f}, Vec2{x, y}, Vec2{w, h}, h * 0.5f, true);
    text(rt(b), label, (int)(h * 0.36f + 0.5f), rgb(primary ? C.onAccent : C.text), MiddleCenter, true,
         Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{w - 24, h});
    if (cb) onClick(gameObject(b), b, cb, user);
    return b;
}

// ------------------------------------------------------------------ clipboard / system keyboard

static Handle g_manualText;
static void updateManualText();

#if !defined(__APPLE__)
static bool clipboardRead(char* out, int cap) {
    out[0] = 0;
    J j;
    if (!jniEnv(j)) return false;
    if (j.pushFrame(32) != 0) {
        j.exc();
        return false;
    }
    bool ok = false;
    JObj act = jniActivity(j);
    if (act) {
        JObj ctx = j.findClass("android/content/Context");
        JObj getSvc = ctx ? j.method(ctx, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;") : nullptr;
        JObj cm = nullptr;
        if (getSvc && !j.exc()) {
            JValue a[1];
            a[0].l = j.newString("clipboard");
            cm = j.callObj(act, getSvc, a);
        }
        JObj cmCls = j.findClass("android/content/ClipboardManager");
        JObj getClip = cmCls ? j.method(cmCls, "getPrimaryClip", "()Landroid/content/ClipData;") : nullptr;
        JObj clip = (cm && getClip && !j.exc()) ? j.callObj(cm, getClip, nullptr) : nullptr;
        JObj clipCls = j.findClass("android/content/ClipData");
        JObj getCount = clipCls ? j.method(clipCls, "getItemCount", "()I") : nullptr;
        int count = (clip && getCount && !j.exc()) ? j.callInt(clip, getCount, nullptr) : 0;
        if (count > 0) {
            JObj getItem = j.method(clipCls, "getItemAt", "(I)Landroid/content/ClipData$Item;");
            JValue ia[1];
            ia[0].i = 0;
            JObj item = (getItem && !j.exc()) ? j.callObj(clip, getItem, ia) : nullptr;
            JObj itemCls = j.findClass("android/content/ClipData$Item");
            JObj coerce =
                itemCls ? j.method(itemCls, "coerceToText", "(Landroid/content/Context;)Ljava/lang/CharSequence;")
                        : nullptr;
            JObj cs = nullptr;
            if (item && coerce && !j.exc()) {
                JValue ca[1];
                ca[0].l = act;
                cs = j.callObj(item, coerce, ca);
            }
            if (cs && !j.exc()) {
                JObj objCls = j.findClass("java/lang/Object");
                JObj toString = objCls ? j.method(objCls, "toString", "()Ljava/lang/String;") : nullptr;
                JObj s = toString ? j.callObj(cs, toString, nullptr) : nullptr;
                const char* p = s ? j.chars(s) : nullptr;
                if (p) {
                    copyStr(out, cap, p);
                    ok = out[0] != 0;
                }
                j.release(s, p);
            }
        }
    }
    if (j.exc()) LOG("online: clipboard read failed");
    j.popFrame();
    return ok;
}

static bool clipboardWrite(const char* text) {
    if (!text || !*text) return false;
    J j;
    if (!jniEnv(j)) return false;
    if (j.pushFrame(24) != 0) {
        j.exc();
        return false;
    }
    bool ok = false;
    JObj act = jniActivity(j);
    if (act) {
        JObj ctx = j.findClass("android/content/Context");
        JObj getSvc = ctx ? j.method(ctx, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;") : nullptr;
        JObj clipCls = j.findClass("android/content/ClipData");
        JObj newPlain =
            clipCls ? j.staticMethod(clipCls, "newPlainText",
                                     "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;")
                    : nullptr;
        if (getSvc && newPlain && !j.exc()) {
            JValue a[1];
            a[0].l = j.newString("clipboard");
            JObj cm = j.callObj(act, getSvc, a);
            JValue b[2];
            b[0].l = j.newString("Philot");
            b[1].l = j.newString(text);
            JObj clip = j.callStaticObj(clipCls, newPlain, b);
            JObj cmCls = j.findClass("android/content/ClipboardManager");
            JObj setClip = cmCls ? j.method(cmCls, "setPrimaryClip", "(Landroid/content/ClipData;)V") : nullptr;
            if (cm && clip && setClip && !j.exc()) {
                JValue c[1];
                c[0].l = clip;
                j.callVoid(cm, setClip, c);
                ok = !j.exc();
            }
        }
    }
    if (j.exc()) LOG("online: clipboard write failed");
    j.popFrame();
    return ok;
}
#else
static bool clipboardRead(char* out, int cap) {
    out[0] = 0;
    typedef void* ObjId;
    typedef void* SEL;
    auto getClass = (ObjId(*)(const char*))dlsym(PM_RTLD_DEFAULT, "objc_getClass");
    auto selReg = (SEL(*)(const char*))dlsym(PM_RTLD_DEFAULT, "sel_registerName");
    void* sendFn = dlsym(PM_RTLD_DEFAULT, "objc_msgSend");
    if (!getClass || !selReg || !sendFn) return false;
    ObjId cls = getClass("UIPasteboard");
    if (!cls) return false;
    ObjId pb = ((ObjId(*)(ObjId, SEL))sendFn)(cls, selReg("generalPasteboard"));
    if (!pb) return false;
    ObjId ns = ((ObjId(*)(ObjId, SEL))sendFn)(pb, selReg("string"));
    if (!ns) return false;
    const char* p = ((const char*(*)(ObjId, SEL))sendFn)(ns, selReg("UTF8String"));
    if (!p || !*p) return false;
    copyStr(out, cap, p);
    return out[0] != 0;
}
static bool clipboardWrite(const char* text) {
    if (!text || !*text) return false;
    typedef void* ObjId;
    typedef void* SEL;
    auto getClass = (ObjId(*)(const char*))dlsym(PM_RTLD_DEFAULT, "objc_getClass");
    auto selReg = (SEL(*)(const char*))dlsym(PM_RTLD_DEFAULT, "sel_registerName");
    void* sendFn = dlsym(PM_RTLD_DEFAULT, "objc_msgSend");
    if (!getClass || !selReg || !sendFn) return false;
    ObjId pbCls = getClass("UIPasteboard");
    ObjId strCls = getClass("NSString");
    if (!pbCls || !strCls) return false;
    ObjId pb = ((ObjId(*)(ObjId, SEL))sendFn)(pbCls, selReg("generalPasteboard"));
    ObjId ns = ((ObjId(*)(ObjId, SEL, const char*))sendFn)(strCls, selReg("stringWithUTF8String:"), text);
    if (!pb || !ns) return false;
    ((void(*)(ObjId, SEL, ObjId))sendFn)(pb, selReg("setString:"), ns);
    return true;
}
#endif

static Il2CppClass* g_tskClass = nullptr;
static const MethodInfo* g_tskOpen = nullptr;
static const MethodInfo* g_tskGetText = nullptr;
static const MethodInfo* g_tskGetStatus = nullptr;
static const MethodInfo* g_tskGetActive = nullptr;
static const MethodInfo* g_tskSetActive = nullptr;
static int g_tskOpenArgc = 0;
static Handle g_ime;

static bool imeOpen() {
    if (g_ime.get()) return true;
    if (!g_tskClass) {
        g_tskClass = findClass("UnityEngine", "TouchScreenKeyboard");
        if (g_tskClass) {
            g_tskGetText = findMethod(g_tskClass, "get_text", 0);
            g_tskGetStatus = findMethod(g_tskClass, "get_status", 0);
            g_tskGetActive = findMethod(g_tskClass, "get_active", 0);
            g_tskSetActive = findMethod(g_tskClass, "set_active", 1, IL2CPP_TYPE_BOOLEAN);
            for (int argc = 8; argc >= 5; argc--) {
                const MethodInfo* m = findMethod(g_tskClass, "Open", argc, IL2CPP_TYPE_STRING);
                if (m) {
                    g_tskOpen = m;
                    g_tskOpenArgc = argc;
                    break;
                }
            }
        }
    }
    if (!g_tskClass || !g_tskOpen) {
        LOG("online: system keyboard unavailable");
        return false;
    }
    Il2CppString* s = str(g_ipBuf);
    int type = 0;
    bool no = false, yes = true;
    int limit = 95;
    const char* hint = T("IP:端口 或 域名:端口", "IP:port or host:port");
    void* a[8] = {s, &type, &no, &no, &no, &yes, str(hint), &limit};
    bool ok = false;
    Obj* kb = invokeObj(g_tskOpen, nullptr, a, &ok);
    if (!ok || !kb) {
        LOG("online: keyboard open failed");
        return false;
    }
    g_ime.set(kb);
    LOG("online: keyboard open (%d args)", g_tskOpenArgc);
    return true;
}

static void imeClose() {
    Obj* kb = (Obj*)g_ime.get();
    if (kb && g_tskSetActive) {
        bool no = false;
        void* a[1] = {&no};
        invokeSafe(g_tskSetActive, kb, a);
    }
    g_ime.clear();
}

static void imeTick() {
    Obj* kb = (Obj*)g_ime.get();
    if (!kb || !g_tskGetText) return;
    bool ok = false;
    Il2CppString* s = (Il2CppString*)invokeObj(g_tskGetText, kb, nullptr, &ok);
    char buf[96];
    buf[0] = 0;
    if (ok && s) utf8(s, buf, sizeof buf);
    if (strcmp(buf, g_ipBuf) != 0) {
        copyStr(g_ipBuf, (int)sizeof g_ipBuf, buf);
        updateManualText();
    }
    bool closed = false;
    if (g_tskGetStatus) {
        Obj* st = invokeObj(g_tskGetStatus, kb, nullptr, &ok);
        if (ok && st) closed = *(int*)il2cpp_object_unbox(st) != 0;
    } else if (g_tskGetActive) {
        Obj* ac = invokeObj(g_tskGetActive, kb, nullptr, &ok);
        if (ok && ac) closed = !*(bool*)il2cpp_object_unbox(ac);
    }
    if (closed) {
        g_ime.clear();
        g_dirty = true;
        LOG("online: keyboard closed");
    }
}

static void onManualEdit(void*) {
    imeOpen();
}

static void onManualPaste(void*) {
    char buf[96];
    if (clipboardRead(buf, sizeof buf)) {
        copyStr(g_ipBuf, sizeof g_ipBuf, buf);
        updateManualText();
        if (g_ime.get()) {
            imeClose();
            imeOpen();
        }
        setStatus("");
    } else {
        setStatus(T("剪贴板为空或无法读取", "Clipboard is empty or unavailable"));
        g_dirty = true;
    }
}

static void onManualClear(void*) {
    g_ipBuf[0] = 0;
    updateManualText();
    if (g_ime.get()) {
        imeClose();
        imeOpen();
    }
}

static void onHostCopy(void*) {
    char addr[80];
    snprintf(addr, sizeof addr, "%s:%d", g_localIp[0] ? g_localIp : "", g_port);
    if (clipboardWrite(addr)) {
        setStatus(T("地址已复制", "Address copied"));
        nativeToast(T("地址已复制", "Address copied"));
    } else {
        setStatus(T("复制失败", "Copy failed"));
    }
    g_dirty = true;
}

static void onBackdrop(void*) {
    if (g_phase == OL_MENU || g_phase == OL_MANUAL) onlineCloseUi();
}
static void onMenuCreate(void*) { onlineHost(); }
static void onMenuManual(void*) {
    g_ipBuf[0] = 0;
    g_phase = OL_MANUAL;
    g_dirty = true;
}
static void onCancelWait(void*) {
    setStatus("");
    onlineBackToMenu();
}
static void onLobbyStart(void*) {
    if (!g_host) return;
    if (playerCount() < 2) {
        setStatus(T("至少需要 2 名玩家", "At least 2 players are needed"));
        g_dirty = true;
        return;
    }
    setStatus("");
    hostStart();
}
static void onLobbyLeave(void*) {
    setStatus("");
    onlineBackToMenu();
}

static void onRoomPick(void* user) {
    int idx = (int)(long)user - 1;
    uint32_t ip = 0;
    uint16_t port = 0;
    char nm[48] = {0};
    lockNow();
    if (idx >= 0 && idx < g_roomCount) {
        ip = g_rooms[idx].ip;
        port = g_rooms[idx].port;
        copyStr(nm, sizeof nm, g_rooms[idx].name);
    }
    unlockNow();
    if (!ip) return;
    char shown[72];
    char ipb[40];
    ipText(ip, ipb, sizeof ipb);
    snprintf(shown, sizeof shown, "%s:%d", ipb, (int)port);
    onlineJoin(ipb, port, shown);
}

static void onManualBack(void*) {
    imeClose();
    g_phase = OL_MENU;
    g_dirty = true;
}
static void onManualConnect(void*) {
    imeClose();
    char host[96] = {0};
    uint16_t port = 0;
    if (!parseAddr(g_ipBuf, host, sizeof host, &port)) {
        setStatus(T("地址格式不正确，例如 192.168.1.5:20616 或 abc.frp.com:12345",
                    "Bad address, e.g. 192.168.1.5:20616 or host:12345"));
        g_dirty = true;
        return;
    }
    setStatus("");
    onlineJoin(host, port, g_ipBuf);
}

static void buildMenu(Obj* card, float W, float H) {
    UiColors C = philotUiColors();
    float top = H / 2;
    mkText(card, T("联机模式", "Online"), 40, C.text, MiddleCenter, true, 0, top - 56, W - 80, 52);
    char me[220];
    if (g_myName[0]) {
        if (g_myRks >= 0)
            snprintf(me, sizeof me, "%s   RKS %.3f", g_myName, g_myRks);
        else
            snprintf(me, sizeof me, "%s", g_myName);
    } else {
        snprintf(me, sizeof me, "%s", T("未登录", "Not signed in"));
    }
    mkText(card, me, 24, C.muted, MiddleCenter, false, 0, top - 102, W - 100, 30);
    mkButton(card, T("创建房间", "Create room"), 0, top - 160, W - 130, 64, true, onMenuCreate, nullptr);
    mkText(card, T("附近的房间", "Nearby rooms"), 26, C.text, MiddleLeft, true, 0, top - 212, W - 130, 30);
    static Room snap[3];
    int nr = 0;
    lockNow();
    nr = g_roomCount < 3 ? g_roomCount : 3;
    for (int i = 0; i < nr; i++) snap[i] = g_rooms[i];
    unlockNow();
    static char labels[3][128];
    if (nr > 0) {
        for (int i = 0; i < nr; i++) {
            char ipb[40];
            ipText(snap[i].ip, ipb, sizeof ipb);
            if (snap[i].name[0])
                snprintf(labels[i], sizeof labels[i], "%s   %s:%d", snap[i].name, ipb, (int)snap[i].port);
            else
                snprintf(labels[i], sizeof labels[i], "%s:%d", ipb, (int)snap[i].port);
            mkButton(card, labels[i], 0, top - 260 - i * 64, W - 130, 56, false, onRoomPick, (void*)(long)(i + 1));
        }
    }
    if (nr == 0) {
        mkText(card, T("正在搜索同一 Wi-Fi 下的房间…（外网请用下方手动输入）",
                      "Looking for rooms on this Wi-Fi... (use manual entry for WAN)"),
               20, C.muted, MiddleCenter, false, 0, top - 260, W - 130, 56);
    }
    mkButton(card, T("加入房间", "Join room"), 0, top - 260 - 3 * 64, W - 130, 56, false, onMenuManual, nullptr);
    if (g_statusMsg[0])
        mkText(card, g_statusMsg, 20, C.muted, MiddleCenter, false, 0, -top + 80, W - 100, 30);
    mkButton(card, T("返回", "Back"), 0, -top + 30, 150, 44, false, onBackdrop, nullptr);
}

static void buildManual(Obj* card, float W, float H) {
    UiColors C = philotUiColors();
    float top = H / 2;
    mkText(card, T("加入房间", "Join room"), 36, C.text, MiddleCenter, true, 0, top - 46, W - 80, 46);
    Obj* addrBg = image(card, "addr", SPR_ROUND, rgb(C.segBg), Vec2{0.5f, 0.5f}, Vec2{-60, top - 110},
                        Vec2{500, 64}, 18, true);
    onClick(gameObject(addrBg), addrBg, onManualEdit, nullptr);
    const char* shown = g_ipBuf[0] ? g_ipBuf : T("点击这里输入 IP:端口", "Tap to enter IP:port");
    Obj* at = text(rt(addrBg), shown, 24, rgb(g_ipBuf[0] ? C.text : C.muted), MiddleCenter, false,
                   Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{460, 40});
    g_manualText.set(at);
    mkButton(card, T("粘贴", "Paste"), 255, top - 96, 100, 44, false, onManualPaste, nullptr);
    mkButton(card, T("清空", "Clear"), 255, top - 148, 100, 44, false, onManualClear, nullptr);
    mkText(card, T("使用系统输入法输入；长按可粘贴", "Uses the system keyboard; long-press to paste"),
           16, C.muted, MiddleCenter, false, -60, top - 158, 500, 22);
    mkButton(card, T("连接", "Connect"), 0, -top + 96, W - 220, 64, true, onManualConnect, nullptr);
    mkButton(card, T("返回", "Back"), 0, -top + 28, 140, 42, false, onManualBack, nullptr);
    if (g_statusMsg[0])
        mkText(card, g_statusMsg, 18, C.muted, MiddleCenter, false, 0, -top + 150, W - 60, 26);
}

static void buildHosting(Obj* card, float W, float H) {
    UiColors C = philotUiColors();
    float top = H / 2;
    mkText(card, T("联机模式", "Online"), 36, C.text, MiddleCenter, true, 0, top - 50, W - 80, 46);
    mkText(card, T("房间已创建", "Room created"), 24, C.muted, MiddleCenter, false, 0, top - 98, W - 100, 30);
    char addr[80];
    snprintf(addr, sizeof addr, "%s:%d", g_localIp[0] ? g_localIp : "?.?.?.?", g_port);
    mkText(card, addr, 34, C.accent, MiddleCenter, true, 0, top - 150, W - 100, 44);
    mkButton(card, T("复制地址", "Copy address"), 0, top - 204, 240, 52, true, onHostCopy, nullptr);
    char other[260];
    other[0] = 0;
    if (g_localIps[0])
        snprintf(other, sizeof other, "%s%s", T("其他地址: ", "Other: "), g_localIps);
    if (other[0]) mkText(card, other, 16, C.muted, MiddleCenter, false, 0, top - 250, W - 70, 24);
    mkText(card, T("把地址告诉对手；内网穿透请让对手填映射后的公网地址:端口",
                   "Tell your opponent; for port forwarding use the public address:port"),
           17, C.muted, MiddleCenter, false, 0, top - 286, W - 70, 26);
    mkText(card, T("等待对手加入…", "Waiting for an opponent..."), 22, C.text, MiddleCenter, false, 0,
           top - 340, W - 100, 32);
    mkButton(card, T("取消", "Cancel"), 0, -top + 80, 220, 60, false, onCancelWait, nullptr);
    if (g_statusMsg[0])
        mkText(card, g_statusMsg, 18, C.muted, MiddleCenter, false, 0, -top + 28, W - 100, 26);
}

static void buildJoining(Obj* card, float W, float H) {
    UiColors C = philotUiColors();
    float top = H / 2;
    mkText(card, T("联机模式", "Online"), 38, C.text, MiddleCenter, true, 0, top - 54, W - 80, 50);
    mkText(card, T("正在连接…", "Connecting..."), 28, C.text, MiddleCenter, false, 0, top - 130, W - 100, 38);
    mkText(card, g_ipBuf[0] ? g_ipBuf : "", 24, C.muted, MiddleCenter, false, 0, top - 180, W - 100, 34);
    mkButton(card, T("取消", "Cancel"), 0, -top + 70, 240, 64, false, onCancelWait, nullptr);
}

static void buildLobby(Obj* card, float W, float H) {
    UiColors C = philotUiColors();
    float top = H / 2;
    mkText(card, T("对战房间", "Match room"), 38, C.text, MiddleCenter, true, 0, top - 52, W - 80, 50);
    char cnt[80];
    snprintf(cnt, sizeof cnt, T("玩家 %d / 5", "Players %d / 5"), playerCount());
    mkText(card, cnt, 22, C.muted, MiddleCenter, false, 0, top - 94, W - 100, 28);
    float y = top - 140;
    for (int s = 1; s <= 5; s++) {
        if (!g_pl[s].used) continue;
        char line[220];
        const char* tag = s == 1 ? T("房主", "Host") : "";
        char rk[24];
        if (g_pl[s].rks >= 0)
            snprintf(rk, sizeof rk, "RKS %.2f", g_pl[s].rks);
        else
            snprintf(rk, sizeof rk, "RKS --");
        snprintf(line, sizeof line, "P%d  %s%s%s   %s", s, g_pl[s].name[0] ? g_pl[s].name : "?",
                 tag[0] ? "  " : "", tag, rk);
        mkText(card, line, 24, s == g_mySlot ? C.accent : C.text, MiddleCenter, s == g_mySlot, 0, y, W - 90, 32);
        y -= 42;
    }
    if (playerCount() < 2)
        mkText(card, T("等待其他玩家加入…（房主 + 最多 4 人）", "Waiting for players... (host + up to 4)"), 19,
               C.muted, MiddleCenter, false, 0, y - 4, W - 90, 28);
    mkText(card, T("每轮由一名玩家选曲，之后所有人手动确认；倒计时 5 秒后开始",
                   "One player picks each round; everyone confirms, then a 5 s countdown"),
           17, C.muted, MiddleCenter, false, 0, top - 350, W - 80, 40);
    if (g_host) {
        mkButton(card, T("开始对战", "Start match"), 0, -top + 118, W - 200, 70, true, onLobbyStart, nullptr);
    } else {
        mkText(card, T("等待房主开始…", "Waiting for the host..."), 24, C.muted, MiddleCenter, false, 0,
               -top + 118, W - 100, 40);
    }
    mkButton(card, T("离开房间", "Leave room"), 0, -top + 42, 180, 48, false, onLobbyLeave, nullptr);
    if (g_statusMsg[0])
        mkText(card, g_statusMsg, 18, C.muted, MiddleCenter, false, 0, -top + 8, W - 100, 24);
}

static void boxClamp() {
    float H = canvasH();
    Vec2 ss = screenSize();
    float W = ss.y > 0 ? H * ss.x / ss.y : H * 0.5625f;
    float mx = W / 2 - kBoxW / 2, my = H / 2 - kBoxH / 2;
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (g_boxPos.x > mx) g_boxPos.x = mx;
    if (g_boxPos.x < -mx) g_boxPos.x = -mx;
    if (g_boxPos.y > my) g_boxPos.y = my;
    if (g_boxPos.y < -my) g_boxPos.y = -my;
}

static void boxApplyPos() {
    Obj* box = (Obj*)U.box.get();
    if (alive(box)) setPos(rt(box), g_boxPos);
}

static bool inRect(float px, float py, float x0, float x1, float y0, float y1) {
    return px >= x0 && px <= x1 && py >= y0 && py <= y1;
}

static void updateManualText() {
    Obj* t = (Obj*)g_manualText.get();
    if (!alive(t)) return;
    UiColors C = philotUiColors();
    if (g_ipBuf[0]) {
        setText(t, g_ipBuf);
        setColor(t, rgb(C.text));
    } else {
        setText(t, T("点击这里输入 IP:端口", "Tap to enter IP:port"));
        setColor(t, rgb(C.muted));
    }
}

static void updateCountText() {
    Obj* t = (Obj*)U.count.get();
    if (!alive(t)) return;
    char b[8];
    if (g_countShown > 0)
        snprintf(b, sizeof b, "%d", g_countShown);
    else
        snprintf(b, sizeof b, "%s", T("开始", "GO"));
    setText(t, b);
}

static void scoreText(char* out, size_t cap, int score) {
    if (score >= 1000000)
        snprintf(out, cap, "%.1fM", score / 1000000.0);
    else if (score >= 1000)
        snprintf(out, cap, "%.1fk", score / 1000.0);
    else
        snprintf(out, cap, "%d", score);
}

static void playerLine(char* out, size_t cap, int s, bool me) {
    int score = me ? O.score : g_pl[s].score;
    int accH = me ? (int)(O.acc * 100 + 0.5f) : g_pl[s].accH;
    if (accH < 0) accH = 0;
    if (accH > 10000) accH = 10000;
    snprintf(out, cap, "P%d %s%s  %d  %.2f%%", s, g_pl[s].name[0] ? g_pl[s].name : "?",
             me ? T("（你）", " (you)") : "", score, accH / 100.f);
}

static void playerShort(char* out, size_t cap, int s) {
    char sc[20];
    scoreText(sc, sizeof sc, g_pl[s].score);
    snprintf(out, cap, "P%d %s %s %.1f%%", s, g_pl[s].name[0] ? g_pl[s].name : "?", sc, g_pl[s].accH / 100.f);
}

static void boxUpdate() {
    UiColors C = philotUiColors();
    Obj* r1 = (Obj*)U.boxRow1.get();
    Obj* r2 = (Obj*)U.boxRow2.get();
    Obj* r3 = (Obj*)U.boxRow3.get();
    Obj* st = (Obj*)U.boxStatus.get();
    Obj* bt = (Obj*)U.boxBtnText.get();
    Obj* bi = (Obj*)U.boxBtn.get();
    Obj* bt2 = (Obj*)U.boxBtn2Text.get();
    Obj* bi2 = (Obj*)U.boxBtn2.get();
    if (!alive(r1) || !alive(r2) || !alive(r3) || !alive(st) || !alive(bt) || !alive(bi)) return;

    char l1[200] = {0}, l2[200] = {0}, l3[200] = {0}, s[180] = {0};
    bool btnOn = false;
    const char* btn = "";
    int btnBg = C.segBg, btnFg = C.muted;

    if (g_mySlot >= 1) playerLine(l1, sizeof l1, g_mySlot, true);
    int oi = 0;
    for (int p = 1; p <= 5; p++) {
        if (!g_pl[p].used || p == g_mySlot) continue;
        char tmp[120];
        playerShort(tmp, sizeof tmp, p);
        if (oi == 0)
            snprintf(l2, sizeof l2, "%s", tmp);
        else if (oi == 1)
            snprintf(l2 + strlen(l2), sizeof l2 - strlen(l2), "%s%s", l2[0] ? "   " : "", tmp);
        else if (oi == 2)
            snprintf(l3, sizeof l3, "%s", tmp);
        else
            snprintf(l3 + strlen(l3), sizeof l3 - strlen(l3), "%s%s", l3[0] ? "   " : "", tmp);
        oi++;
    }

    bool myT = myTurn();
    if (g_phase == OL_PICK) {
        if (!g_pickDone) {
            if (myT) {
                snprintf(s, sizeof s, "%s", T("轮到你选曲：选好后点下方按钮", "Your turn: pick a song, then tap below"));
                btn = T("选这首", "Pick this");
                btnOn = true;
                btnBg = C.accent;
                btnFg = C.onAccent;
            } else {
                char nm[64];
                snprintf(nm, sizeof nm, "P%d", g_picker);
                snprintf(s, sizeof s, T("等待 %s 选曲…", "Waiting for %s to pick..."), nm);
                btn = T("等待选曲", "Waiting");
            }
        } else if (!g_selected) {
            snprintf(s, sizeof s, "%s", T("正在进入选定的谱面…", "Entering the chosen chart..."));
            btn = T("准备中", "Preparing");
        } else if (!g_readySent) {
            snprintf(s, sizeof s, T("已选：%s，确认后点准备", "Chosen: %s - tap Ready"), g_pendingId);
            btn = T("准备", "Ready");
            btnOn = true;
            btnBg = C.accent;
            btnFg = C.onAccent;
        } else {
            snprintf(s, sizeof s, "%s", T("已准备，等待其他玩家…", "Ready, waiting for the others..."));
            btn = T("已准备", "Ready");
        }
    } else if (g_phase == OL_COUNTDOWN) {
        snprintf(s, sizeof s, "%s", T("准备开始", "Get ready"));
        btn = T("准备", "Ready");
    } else if (g_phase == OL_PLAYING) {
        int fin = 0, used = 0;
        for (int p = 1; p <= 5; p++) {
            if (!g_pl[p].used) continue;
            used++;
            if (g_pl[p].fin || (p == g_mySlot && g_myFin)) fin++;
        }
        if (g_myFin)
            snprintf(s, sizeof s, T("已完成，等待其他玩家 %d/%d", "Finished, waiting %d/%d"), fin, used);
        else
            snprintf(s, sizeof s, T("对战中 %d/%d 已完成", "Playing, %d/%d finished"), fin, used);
        btn = T("结束", "Finish");
        btnOn = !g_myFin;
        btnBg = C.segBg;
        btnFg = C.text;
    } else if (g_phase == OL_RESULT) {
        if (!allFin()) {
            snprintf(s, sizeof s, "%s", T("等待其他玩家完成…", "Waiting for the others..."));
            btn = T("等待中", "Waiting");
        } else if (!g_myConfirm) {
            snprintf(s, sizeof s, "%s", T("本轮结束，确认后进入下一轮", "Round over - confirm to continue"));
            btn = T("确认", "Confirm");
            btnOn = true;
            btnBg = C.accent;
            btnFg = C.onAccent;
        } else {
            snprintf(s, sizeof s, "%s", T("已确认，等待其他玩家…", "Confirmed, waiting for the others..."));
            btn = T("已确认", "Confirmed");
        }
    }
    if (g_boxMsgTime > 0 && g_boxMsg[0]) snprintf(s, sizeof s, "%s", g_boxMsg);

    // 不准备: offered once a chart is picked but before this player readies, so anyone who lacks
    // the song can reject it and send everyone back to song select.
    bool altOn = g_phase == OL_PICK && g_pickDone && !g_readySent;
    if (alive(bi)) {
        if (altOn) {
            setSize(rt(bi), Vec2{150, 32});
            setPos(rt(bi), Vec2{78, -64});
        } else {
            setSize(rt(bi), Vec2{kBoxW - 32, 32});
            setPos(rt(bi), Vec2{0, -64});
        }
    }
    if (alive(bt)) {
        if (altOn) {
            setSize(rt(bt), Vec2{146, 28});
            setPos(rt(bt), Vec2{78, -64});
        } else {
            setSize(rt(bt), Vec2{kBoxW - 48, 28});
            setPos(rt(bt), Vec2{0, -64});
        }
    }
    if (alive(bi2)) {
        setActive(gameObject(bi2), altOn);
        if (altOn) setColor(bi2, rgb(C.segBg));
    }
    if (alive(bt2)) {
        setActive(gameObject(bt2), altOn);
        if (altOn) {
            setText(bt2, T("不准备", "Not ready"));
            setColor(bt2, rgb(C.text));
        }
    }

    setText(r1, l1);
    setColor(r1, rgb(C.accent));
    setText(r2, l2);
    setColor(r2, rgb(C.text));
    setText(r3, l3);
    setColor(r3, rgb(C.text));
    setText(st, s);
    setText(bt, btn);
    setColor(bi, rgb(btnBg));
    setColor(bt, rgb(btnFg));
    g_boxBtnEnabled = btnOn;
    g_boxBtn2Enabled = altOn;
}

static void resUpdate() {
    UiColors C = philotUiColors();
    Obj* card = (Obj*)U.resCard.get();
    Obj* title = (Obj*)U.resTitle.get();
    if (!alive(card) || !alive(title)) return;
    bool result = g_phase == OL_RESULT;
    if (result) captureResults();
    bool show = !g_resClosed && (result || (g_phase == OL_PICK && g_lastCount > 0));
    setActive(gameObject(card), show);
    setActive(gameObject((Obj*)U.resClose.get()), show);
    setActive(gameObject((Obj*)U.resCloseText.get()), show);
    if (!show) return;
    setText(title, result ? T("本轮排名", "This round") : T("上轮排名", "Last round"));
    for (int i = 0; i < 5; i++) {
        Obj* row = (Obj*)U.resRows[i].get();
        if (!alive(row)) continue;
        if (i < g_lastCount) {
            char line[200];
            snprintf(line, sizeof line, "%d. P%d %s   %d   %.2f%%", i + 1, g_last[i].slot,
                     g_last[i].name[0] ? g_last[i].name : "?", g_last[i].score, g_last[i].accH / 100.f);
            setText(row, line);
            setColor(row, rgb(i == 0 ? C.accent : (g_last[i].slot == g_mySlot ? C.text : C.muted)));
        } else {
            setText(row, "");
        }
    }
}

static void pickUpdate() {
    Obj* card = (Obj*)U.pickCard.get();
    if (!alive(card)) return;
    bool show = g_phase == OL_PICK && g_pickDone && g_selected && !g_readySent;
    setActive(gameObject(card), show);
    if (!show) return;
    char title[80], sub[240];
    snprintf(title, sizeof title, T("P%d 选择了谱面", "P%d picked a chart"), g_picker);
    snprintf(sub, sizeof sub, "%s   [%s]", g_pendingId, g_pendingLv);
    if (alive((Obj*)U.pickTitle.get())) setText((Obj*)U.pickTitle.get(), title);
    if (alive((Obj*)U.pickSub.get())) setText((Obj*)U.pickSub.get(), sub);
}

static void boxAction() {
    if (g_phase == OL_PICK) {
        if (!g_pickDone) {
            if (g_mySlot != g_picker) return;
            char id[160] = {0}, lv[32] = {0};
            if (!readSelection(id, sizeof id, lv, sizeof lv)) {
                setBoxMsg(T("请先在选曲界面选择一首歌", "Pick a song in song select first"));
                return;
            }
            char b[224];
            snprintf(b, sizeof b, "PICK\t%s\t%s", id, lv);
            sendAction(b);
            LOG("online: picked %s %s", id, lv);
        } else if (g_selected && !g_readySent) {
            sendAction("READY");
        }
    } else if (g_phase == OL_PLAYING) {
        if (!g_myFin) finishMe();
    } else if (g_phase == OL_RESULT) {
        if (allFin() && !g_myConfirm) sendAction("CONFIRM");
    }
}

// 不准备: reject the picked chart and send everyone back to song select so a song
// everyone owns can be chosen. The host restarts the round on the same picker.
static void boxAltAction() {
    if (g_phase != OL_PICK || !g_pickDone || g_readySent) return;
    sendAction("REPICK");
}

// the box is drawn without EventSystem: read raw touches to drag it and tap its two buttons
static void boxTouchTick() {
    Obj* box = (Obj*)U.box.get();
    if (!alive(box)) return;
    float bx0, bx1, by0, by1;
    if (!screenBounds(rt(box), &bx0, &bx1, &by0, &by1)) return;
    float cx0 = 0, cx1 = 0, cy0 = 0, cy1 = 0;
    bool hasClose = screenBounds(rt((Obj*)U.boxClose.get()), &cx0, &cx1, &cy0, &cy1);
    float mx0 = 0, mx1 = 0, my0 = 0, my1 = 0;
    bool hasMin = screenBounds(rt((Obj*)U.boxMinHit.get()), &mx0, &mx1, &my0, &my1);
    float px0 = 0, px1 = 0, py0 = 0, py1 = 0;
    bool hasBtn = g_boxBtnEnabled && screenBounds(rt((Obj*)U.boxBtn.get()), &px0, &px1, &py0, &py1);
    float qx0 = 0, qx1 = 0, qy0 = 0, qy1 = 0;
    bool hasBtn2 = g_boxBtn2Enabled && screenBounds(rt((Obj*)U.boxBtn2.get()), &qx0, &qx1, &qy0, &qy1);
    TouchInfo t[8];
    int n = touches(t, 8);
    for (int i = 0; i < n; i++) {
        int ph = t[i].phase;
        if (ph == 0) {
            if (g_boxTouch >= 0) continue;
            float px = t[i].pos.x, py = t[i].pos.y;
            if (hasClose && inRect(px, py, cx0, cx1, cy0, cy1)) {
                g_boxTouch = t[i].id;
                g_boxPress = 3;
                g_boxMoved = false;
                g_boxStart = t[i].pos;
            } else if (hasMin && inRect(px, py, mx0, mx1, my0, my1)) {
                g_boxTouch = t[i].id;
                g_boxPress = 4;
                g_boxMoved = false;
                g_boxStart = t[i].pos;
            } else if (hasBtn2 && inRect(px, py, qx0, qx1, qy0, qy1)) {
                g_boxTouch = t[i].id;
                g_boxPress = 5;
                g_boxMoved = false;
                g_boxStart = t[i].pos;
            } else if (hasBtn && inRect(px, py, px0, px1, py0, py1)) {
                g_boxTouch = t[i].id;
                g_boxPress = 2;
                g_boxMoved = false;
                g_boxStart = t[i].pos;
            } else if (inRect(px, py, bx0, bx1, by0, by1)) {
                g_boxTouch = t[i].id;
                g_boxPress = 1;
                g_boxMoved = false;
                g_boxStart = t[i].pos;
                Vec2 sc = screenToCanvas(t[i].pos);
                g_boxGrab = Vec2{sc.x - g_boxPos.x, sc.y - g_boxPos.y};
            }
            continue;
        }
        if (t[i].id != g_boxTouch) continue;
        if (ph == 1 || ph == 2) {
            if (g_boxPress == 1 && ph == 1) {
                float dx = t[i].pos.x - g_boxStart.x, dy = t[i].pos.y - g_boxStart.y;
                if (!g_boxMoved && dx * dx + dy * dy > 196.f) g_boxMoved = true;
                if (g_boxMoved) {
                    Vec2 sc = screenToCanvas(t[i].pos);
                    g_boxPos = Vec2{sc.x - g_boxGrab.x, sc.y - g_boxGrab.y};
                    boxClamp();
                    boxApplyPos();
                }
            }
        } else if (ph == 3 || ph == 4) {
            if (ph == 3 && !g_boxMoved) {
                if (g_boxPress == 2)
                    boxAction();
                else if (g_boxPress == 5)
                    boxAltAction();
                else if (g_boxPress == 3)
                    onlineCloseUi();
                else if (g_boxPress == 4) {
                    g_miniPos = g_boxPos;
                    g_miniPosInit = true;
                    g_boxMin = true;
                    g_dirty = true;
                }
            }
            g_boxTouch = -1;
            g_boxPress = 0;
            g_boxMoved = false;
        }
    }
}

static void resTouchTick() {
    if (g_resClosed) {
        g_resTouch = -1;
        return;
    }
    bool show = g_phase == OL_RESULT || (g_phase == OL_PICK && g_lastCount > 0);
    Obj* btn = (Obj*)U.resClose.get();
    if (!show || !alive(btn)) {
        g_resTouch = -1;
        return;
    }
    float x0, x1, y0, y1;
    if (!screenBounds(rt(btn), &x0, &x1, &y0, &y1)) return;
    TouchInfo t[8];
    int n = touches(t, 8);
    for (int i = 0; i < n; i++) {
        int ph = t[i].phase;
        if (ph == 0) {
            if (g_resTouch < 0 && inRect(t[i].pos.x, t[i].pos.y, x0, x1, y0, y1)) g_resTouch = t[i].id;
            continue;
        }
        if (t[i].id != g_resTouch) continue;
        if (ph == 3 || ph == 4) {
            if (ph == 3) g_resClosed = true;
            g_resTouch = -1;
        }
    }
}

static void miniClamp() {
    float H = canvasH();
    Vec2 ss = screenSize();
    float W = ss.y > 0 ? H * ss.x / ss.y : H * 0.5625f;
    float mx = W / 2 - kMiniW / 2, my = H / 2 - kMiniH / 2;
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (g_miniPos.x > mx) g_miniPos.x = mx;
    if (g_miniPos.x < -mx) g_miniPos.x = -mx;
    if (g_miniPos.y > my) g_miniPos.y = my;
    if (g_miniPos.y < -my) g_miniPos.y = -my;
}

static void miniApplyPos() {
    Obj* mini = (Obj*)U.mini.get();
    if (alive(mini)) setPos(rt(mini), g_miniPos);
}

static void miniUpdate() {
    Obj* t = (Obj*)U.miniText.get();
    if (!alive(t)) return;
    char b[96];
    const char* tag = g_phase == OL_RESULT ? T("结算", "Result")
                      : g_phase == OL_PICK ? T("选曲", "Pick")
                                           : T("对战", "Match");
    snprintf(b, sizeof b, "%s  %d  %dP", tag, O.score, playerCount());
    setText(t, b);
}

static void miniTouchTick() {
    Obj* mini = (Obj*)U.mini.get();
    if (!alive(mini)) return;
    float bx0, bx1, by0, by1;
    if (!screenBounds(rt(mini), &bx0, &bx1, &by0, &by1)) return;
    TouchInfo t[8];
    int n = touches(t, 8);
    for (int i = 0; i < n; i++) {
        int ph = t[i].phase;
        if (ph == 0) {
            if (g_miniTouch >= 0) continue;
            float px = t[i].pos.x, py = t[i].pos.y;
            if (!inRect(px, py, bx0, bx1, by0, by1)) continue;
            g_miniTouch = t[i].id;
            g_miniMoved = false;
            g_miniStart = t[i].pos;
            Vec2 sc = screenToCanvas(t[i].pos);
            g_miniGrab = Vec2{sc.x - g_miniPos.x, sc.y - g_miniPos.y};
            continue;
        }
        if (t[i].id != g_miniTouch) continue;
        if (ph == 1 || ph == 2) {
            float dx = t[i].pos.x - g_miniStart.x, dy = t[i].pos.y - g_miniStart.y;
            if (!g_miniMoved && dx * dx + dy * dy > 196.f) g_miniMoved = true;
            if (g_miniMoved) {
                Vec2 sc = screenToCanvas(t[i].pos);
                g_miniPos = Vec2{sc.x - g_miniGrab.x, sc.y - g_miniGrab.y};
                miniClamp();
                miniApplyPos();
            }
        } else if (ph == 3 || ph == 4) {
            if (ph == 3 && !g_miniMoved) {
                g_boxPos = g_miniPos;
                boxClamp();
                g_boxMin = false;
                g_dirty = true;
            }
            g_miniTouch = -1;
            g_miniMoved = false;
        }
    }
}

static void uiCreate() {
    U = UiHandles{};
    Obj* root = overlayCanvas("PhilotOnline", 31500);
    U.root.set(root);
    UiColors C = philotUiColors();
    Obj* dim = image(root, "dim", SPR_SOLID, Color{0.02f, 0.03f, 0.05f, 0.55f}, Vec2{0.5f, 0.5f}, Vec2{0, 0},
                     Vec2{100, 100}, 0, true);
    stretch(rt(dim), -20);
    onClick(gameObject(dim), nullptr, onBackdrop, nullptr);
    U.dim.set(dim);

    if (!g_boxPosInit) {
        float H = canvasH();
        g_boxPos = Vec2{0, H / 2 - kBoxH / 2 - 20};
        g_boxPosInit = true;
    }
    boxClamp();

    Obj* box = newUI("onlineBox", root);
    place(box, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, g_boxPos, Vec2{kBoxW, kBoxH});
    image(box, "border", SPR_ROUND, rgb(C.line), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{kBoxW + 4, kBoxH + 4}, 22);
    image(box, "bg", SPR_ROUND, rgb(C.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{kBoxW, kBoxH}, 20, false);
    U.boxRow1.set(mkText(box, "", 15, C.text, MiddleCenter, true, 0, 62, 290, 22));
    U.boxRow2.set(mkText(box, "", 14, C.text, MiddleCenter, true, 0, 38, 310, 20));
    U.boxRow3.set(mkText(box, "", 14, C.text, MiddleCenter, true, 0, 16, 310, 20));
    U.boxStatus.set(mkText(box, "", 15, C.muted, MiddleCenter, false, 0, -22, 310, 20));
    Obj* close = image(box, "close", SPR_ROUND, rgb(C.segBg), Vec2{0.5f, 0.5f}, Vec2{150, 80}, Vec2{34, 34}, 17, true);
    U.boxClose.set(close);
    U.boxCloseText.set(mkText(box, "x", 20, C.text, MiddleCenter, true, 150, 81, 34, 30));
    Obj* minBtn = image(box, "boxMin", SPR_ROUND, rgb(C.segBg), Vec2{0.5f, 0.5f}, Vec2{104, 80}, Vec2{34, 34}, 17, true);
    U.boxMinBtn.set(minBtn);
    U.boxMinText.set(mkText(box, "-", 26, C.text, MiddleCenter, true, 104, 81, 34, 30));
    Obj* minHit = image(box, "boxMinHit", SPR_ROUND, Color{0, 0, 0, 0}, Vec2{0.5f, 0.5f}, Vec2{104, 80},
                        Vec2{56, 56}, 18, false);
    U.boxMinHit.set(minHit);
    Obj* btn = image(box, "boxBtn", SPR_ROUND, rgb(C.segBg), Vec2{0.5f, 0.5f}, Vec2{0, -64},
                     Vec2{kBoxW - 32, 32}, 16, false);
    U.boxBtn.set(btn);
    U.boxBtnText.set(mkText(box, "", 17, C.text, MiddleCenter, true, 0, -64, kBoxW - 48, 28));
    Obj* btn2 = image(box, "boxBtn2", SPR_ROUND, rgb(C.segBg), Vec2{0.5f, 0.5f}, Vec2{-78, -64},
                      Vec2{150, 32}, 16, false);
    U.boxBtn2.set(btn2);
    Obj* btn2Text = mkText(box, "", 17, C.text, MiddleCenter, true, -78, -64, 146, 28);
    U.boxBtn2Text.set(btn2Text);
    setActive(gameObject(btn2), false);
    setActive(gameObject(btn2Text), false);
    U.box.set(box);

    if (!g_miniPosInit) {
        float H = canvasH();
        g_miniPos = Vec2{0, H / 2 - kMiniH / 2 - 20};
        g_miniPosInit = true;
    }
    miniClamp();
    Obj* mini = newUI("onlineMini", root);
    place(mini, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, g_miniPos, Vec2{kMiniW, kMiniH});
    image(mini, "border", SPR_ROUND, rgb(C.line), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{kMiniW + 4, kMiniH + 4}, 24);
    Obj* miniBg = image(mini, "bg", SPR_ROUND, rgb(C.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{kMiniW, kMiniH}, 22,
                        false);
    U.miniBg.set(miniBg);
    U.miniText.set(mkText(mini, "", 14, C.text, MiddleCenter, true, 0, 0, kMiniW - 16, kMiniH - 8));
    U.mini.set(mini);

    Obj* countBox = newUI("onlineCount", root);
    place(countBox, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{220, 120});
    image(countBox, "bg", SPR_ROUND, rgb(C.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{220, 120}, 24, false);
    U.count.set(mkText(countBox, "5", 92, C.accent, MiddleCenter, true, 0, 8, 200, 96));
    U.countSub.set(mkText(countBox, T("准备开始", "Get ready"), 20, C.muted, MiddleCenter, false, 0, -40, 200, 26));
    U.countBox.set(countBox);

    Obj* res = newUI("onlineRank", root);
    place(res, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{520, 282});
    image(res, "border", SPR_ROUND, rgb(C.line), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{524, 286}, 24);
    image(res, "bg", SPR_ROUND, rgb(C.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{520, 282}, 22);
    U.resTitle.set(mkText(res, "", 20, C.text, MiddleCenter, true, -12, 112, 420, 28));
    U.resClose.set(image(res, "resClose", SPR_ROUND, rgb(C.segBg), Vec2{0.5f, 0.5f}, Vec2{232, 112},
                        Vec2{34, 34}, 17, true));
    U.resCloseText.set(mkText(res, "x", 20, C.text, MiddleCenter, true, 232, 113, 34, 30));
    for (int i = 0; i < 5; i++)
        U.resRows[i].set(mkText(res, "", 15, C.text, MiddleLeft, i == 0, 0, 78 - i * 36, 484, 30));
    setActive(gameObject(res), false);
    U.resCard.set(res);

    Obj* pick = newUI("onlinePick", root);
    place(pick, Vec2{0.5f, 0.5f}, Vec2{0.5f, 0.5f}, Vec2{0, -28}, Vec2{420, 180});
    image(pick, "border", SPR_ROUND, rgb(C.line), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{424, 184}, 26);
    image(pick, "bg", SPR_ROUND, rgb(C.card), Vec2{0.5f, 0.5f}, Vec2{0, 0}, Vec2{420, 180}, 24);
    U.pickTitle.set(mkText(pick, "", 21, C.text, MiddleCenter, true, 0, 52, 390, 30));
    U.pickSub.set(mkText(pick, "", 18, C.muted, MiddleCenter, false, 0, 6, 390, 26));
    mkText(pick, T("点「准备」开始；没有这首歌就点「不准备」重新选曲", "Tap Ready to start; tap Not ready if you lack the song"), 15, C.muted,
           MiddleCenter, false, 0, -46, 390, 22);
    setActive(gameObject(pick), false);
    U.pickCard.set(pick);

    g_boxTouch = -1;
    g_boxPress = 0;
    g_boxMoved = false;
    g_miniTouch = -1;
    g_miniMoved = false;
}

static void uiDestroy() {
    Obj* root = (Obj*)U.root.get();
    if (alive(root)) destroy(gameObject(root));
    U = UiHandles{};
    g_dirty = false;
}

static void uiRebuild() {
    g_dirty = false;
    if (g_phase == OL_CLOSED) return;
    Obj* root = (Obj*)U.root.get();
    if (!alive(root)) {
        U = UiHandles{};
        uiCreate();
        root = (Obj*)U.root.get();
    }
    if (!alive(root)) return;

    bool menu = g_phase == OL_MENU || g_phase == OL_MANUAL || g_phase == OL_HOSTING ||
                g_phase == OL_JOINING || g_phase == OL_LOBBY;
    bool boxPhase = g_phase == OL_PICK || g_phase == OL_COUNTDOWN || g_phase == OL_PLAYING ||
                    g_phase == OL_RESULT;
    bool dimOn = menu || g_phase == OL_COUNTDOWN || (g_phase == OL_PICK && g_readySent);

    Obj* dim = (Obj*)U.dim.get();
    if (alive(dim)) setActive(gameObject(dim), dimOn);

    Obj* box = (Obj*)U.box.get();
    if (alive(box)) {
        setActive(gameObject(box), boxPhase && !g_boxMin);
        if (boxPhase && !g_boxMin) {
            boxClamp();
            boxApplyPos();
            boxUpdate();
        }
    }

    Obj* mini = (Obj*)U.mini.get();
    if (alive(mini)) {
        setActive(gameObject(mini), boxPhase && g_boxMin);
        if (boxPhase && g_boxMin) {
            miniClamp();
            miniApplyPos();
            miniUpdate();
        }
    }

    Obj* countBox = (Obj*)U.countBox.get();
    if (alive(countBox)) setActive(gameObject(countBox), g_phase == OL_COUNTDOWN);
    if (g_phase == OL_COUNTDOWN) updateCountText();
    resUpdate();
    pickUpdate();

    if (alive((Obj*)U.card.get())) destroy(gameObject((Obj*)U.card.get()));
    U.card.clear();
    if (!menu) return;

    float W = 720, H = 620;
    if (g_phase == OL_MANUAL)
        H = 430;
    else if (g_phase == OL_HOSTING)
        H = 620;
    else if (g_phase == OL_JOINING)
        H = 440;
    else if (g_phase == OL_LOBBY)
        H = 560;
    Obj* card = mkCard(root, W, H);
    switch (g_phase) {
        case OL_MENU: buildMenu(card, W, H); break;
        case OL_MANUAL: buildManual(card, W, H); break;
        case OL_HOSTING: buildHosting(card, W, H); break;
        case OL_JOINING: buildJoining(card, W, H); break;
        case OL_LOBBY: buildLobby(card, W, H); break;
        default: break;
    }
}

static void playTick(float dt) {
    if (!g_started) startTick(dt);
    if (g_phase != OL_PLAYING) return;
    if (!g_myFin && O.finished) finishMe();
    if (g_phase != OL_PLAYING) return;
    g_liveWait += dt;
    if (g_liveWait >= 0.4f) {
        g_liveWait = 0;
        int accH = (int)(O.acc * 100 + 0.5f);
        if (accH < 0) accH = 0;
        if (accH > 10000) accH = 10000;
        char b[64];
        snprintf(b, sizeof b, "LIVE\t%d\t%d\t0", O.score, accH);
        sendAction(b);
    }
    g_hudWait += dt;
    if (g_hudWait >= 0.1f) {
        g_hudWait = 0;
        boxUpdate();
    }
}

static void onlineFrame(void*);

}  // namespace

bool onlineEntryAllowed() { return onlineEntryAllowedImpl(); }

void onlineOpen() {
    if (g_phase != OL_CLOSED) return;
    imeClose();
    configLoad();
    snapshotMe();
    g_statusMsg[0] = 0;
    g_ipBuf[0] = 0;
    g_host = false;
    resetPeer();
    resetMatch();
    g_boxPosInit = false;
    g_boxTouch = -1;
    g_boxPress = 0;
    g_boxMoved = false;
    g_boxMin = false;
    g_miniPosInit = false;
    g_miniTouch = -1;
    g_miniMoved = false;
    g_phase = OL_MENU;
    discStart();
    g_dirty = true;
}

void onlineOnScore(int perfect, int good, int bad, int miss, int score, int notes) {
    if (!O.installed) return;
    O.perfect = perfect;
    O.good = good;
    O.bad = bad;
    O.miss = miss;
    O.score = score;
    O.notes = notes;
    int judged = perfect + good + bad + miss;
    O.playing = judged > 0 || score > 0;
    if (!O.playing && score == 0) O.finished = false;
    O.acc = notes > 0 ? 100.0f * (perfect + 0.65f * good) / notes : 0.f;
    if (O.acc < 0) O.acc = 0;
    if (O.acc > 100) O.acc = 100;
}

void onlineResultStart() {
    if (!O.installed) return;
    O.playing = false;
    O.finished = true;
    O.resultScore = O.score;
    O.resultAcc = O.acc;
}

void onlineSetChart(const char* id, const char* level) {
    snprintf(O.chartId, sizeof O.chartId, "%s", id ? id : "");
    snprintf(O.chartLevel, sizeof O.chartLevel, "%s", level ? level : "");
}

namespace {

static void onlineFrame(void*) {
    if (!O.installed) return;
    float dt = unscaledDt();
    if (dt < 0 || dt > 1.f) dt = 0.016f;
    O.chartWait += dt;
    O.writeWait += dt;
    if (!O.chartsDone && O.chartWait > 1.5f) {
        O.chartWait = 0;
        O.chartsTried = true;
        exportCharts();
    }
    if (O.writeWait >= 0.4f) {
        O.writeWait = 0;
        writeStatus();
        if (strcmp(O.name, g_myName) != 0) {
            copyStr(g_myName, sizeof g_myName, O.name);
            copyStr(g_netName, sizeof g_netName, g_myName);
            if (g_phase == OL_MENU || g_phase == OL_HOSTING || g_phase == OL_LOBBY) g_dirty = true;
        }
        g_myRks = g_statusRks;
        if (g_mySlot >= 1) {
            copyStr(g_pl[g_mySlot].name, sizeof g_pl[g_mySlot].name, g_myName);
            g_pl[g_mySlot].rks = g_myRks;
            syncPeer();
        }
    }
    drainEvents();
    if (g_phase == OL_MENU && g_roomVer != g_roomSeen) {
        g_roomSeen = g_roomVer;
        g_dirty = true;
    }
    if (g_boxMsgTime > 0) {
        g_boxMsgTime -= dt;
        if (g_boxMsgTime < 0) g_boxMsgTime = 0;
    }
    if (g_phase == OL_PICK)
        prepTick(dt);
    else if (g_phase == OL_COUNTDOWN)
        countdownTick(dt);
    else if (g_phase == OL_PLAYING)
        playTick(dt);
    else if (g_phase == OL_MANUAL)
        imeTick();

    if (g_phase == OL_CLOSED) {
        if (U.root.h) uiDestroy();
        return;
    }
    Obj* root = (Obj*)U.root.get();
    if (!alive(root)) {
        U = UiHandles{};
        uiCreate();
        root = (Obj*)U.root.get();
        g_dirty = true;
    }
    (void)root;
    if (g_dirty) uiRebuild();
    bool boxPhase = g_phase == OL_PICK || g_phase == OL_COUNTDOWN || g_phase == OL_PLAYING ||
                    g_phase == OL_RESULT;
    if (boxPhase) {
        g_hudWait += dt;
        if (g_hudWait >= 0.1f) {
            g_hudWait = 0;
            boxUpdate();
            resUpdate();
            pickUpdate();
            if (g_boxMin) miniUpdate();
        }
        resTouchTick();
        if (g_boxMin)
            miniTouchTick();
        else
            boxTouchTick();
    } else {
        g_hudWait = 0;
    }
}

}  // namespace

bool onlineInstall() {
    O.GI = findClass("", "GameInformation");
    O.SongBase = findClass("", "SongBase");
    O.Song = findClass("", "SongsItem");
    O.getRks = O.GI ? findMethod(O.GI, "get_RankingScore", 0) : nullptr;
    O.checkUnlock = O.GI ? findMethod(O.GI, "CheckSongUnlock", 5) : nullptr;
    O.giSong = O.GI ? fieldOffset(O.GI, "song") : -1;
    if (O.SongBase) {
        O.allSongs = findMethod(O.SongBase, "get_AllSongsBypassLimitedAndOthers", 0);
        if (!O.allSongs) O.allSongs = findMethod(O.SongBase, "get_AllSongs", 0);
    }
    if (O.Song) {
        O.songId = fieldIsString(O.Song, "songsId") ? fieldOffset(O.Song, "songsId") : -1;
        O.songName = fieldIsString(O.Song, "songsName") ? fieldOffset(O.Song, "songsName") : -1;
        O.songComposer = fieldIsString(O.Song, "composer") ? fieldOffset(O.Song, "composer") : -1;
        O.songLevels = fieldOffset(O.Song, "levels");
        O.songDiff = fieldOffset(O.Song, "difficulty");
    }
    O.installed = true;
    onEveryFrame(onlineFrame);
    LOG("online: bridge %s (rks %s, unlock %s, charts %s)", O.GI ? "on" : "off", O.getRks ? "on" : "off",
        O.checkUnlock ? "on" : "off", O.allSongs && O.Song ? "on" : "off");
    return true;
}
