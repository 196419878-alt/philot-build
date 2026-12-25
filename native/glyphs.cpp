// The mod's own text rasterizer. Unity's font system let us down on the iPad (system CJK fonts drew blank /
// partial glyphs, and fonts opened from a file are not dynamic there), so the mod lays out and draws its text
// itself with stb_truetype (public domain), from the fonts it carries (assets.cpp):
//   everything: the game's own face (cmdysj.ttf, a Source Han Sans derivative), Latin/digits and CJK alike,
//     so the panel matches Phigros; bold is synthesised by drawing the glyph twice
// If that face cannot load, it falls back to the system CJK font.
// The result is a white image with coverage in alpha, shown by a RawImage (unity.cpp); the colour is the tint.
#ifndef PM_GLYPHS_TEST
#include "mod.h"
#endif

#define STBTT_ifloor(x) ((int)__builtin_floor(x))
#define STBTT_iceil(x) ((int)__builtin_ceil(x))
#define STBTT_sqrt(x) __builtin_sqrt(x)
#define STBTT_pow(x, y) pm_pow(x, y)
#define STBTT_fmod(x, y) pm_fmod(x, y)
#define STBTT_cos(x) pm_cos(x)
#define STBTT_acos(x) pm_acos(x)
#define STBTT_fabs(x) __builtin_fabs(x)
#define STBTT_malloc(x, u) ((void)(u), malloc(x))
#define STBTT_free(x, u) ((void)(u), free(x))
#define STBTT_assert(x) ((void)0)
#define STBTT_strlen(x) strlen(x)
#define STBTT_memcpy memcpy
#define STBTT_memset memset
// only the SDF functions (unused) need these
static double pm_pow(double, double) { return 0; }
static double pm_fmod(double x, double y) { return y ? x - (double)(long)(x / y) * y : 0; }
static double pm_cos(double) { return 1; }
static double pm_acos(double) { return 0; }
#ifndef NULL
#define NULL nullptr
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wunused-but-set-variable"
#include "third_party/stb_truetype.h"
#pragma clang diagnostic pop

namespace unity {
bool embeddedFont(int which, const unsigned char** data, int* size, const char** name);
bool embeddedFallbackFont(int which, const unsigned char** data, int* size);
const char* serifFontName();  // assets.cpp: which Latin font this build carries
}

namespace glyphs {

enum { F_SERIF_R, F_SERIF_B, F_CJK_R, F_CJK_B, F_FALLBACK, F_SYMBOL, F_CJK2, F_GEN0, F_GEN_MAX = 12,
       F_N = F_GEN0 + F_GEN_MAX };
static stbtt_fontinfo g_f[F_N];
static float g_ascent[F_N], g_descent[F_N], g_gap[F_N];  // per em
static int g_state = 0;
static bool g_cjkBoldSynth = false;   // the CJK face has no bold: draw the regular one twice
static bool g_haveFb = false;         // system fallback face for symbols missing from the game face
static bool g_haveSym = false;        // extra system symbol face (check marks, arrows, ...)
static bool g_haveCjk2 = false;       // extra system CJK face for characters the primary fallback lacks
static int g_symState = 0, g_cjk2State = 0;
static bool g_genHave[F_GEN_MAX];
static const char* g_genPath[F_GEN_MAX];
static int g_genN = 0;
static int g_genMiss[64], g_genMissN = 0;

// Android's system fonts (the same face the rest of the phone uses); empty on iOS
static const char* const kSysRegular[] = {
        // fonts picked in the system's font settings (MIUI / HyperOS keep these outside /system).
        // Theme-store fonts are usually MiuiEx-* or Roboto-* in this directory.
        "/data/system/theme/fonts/MiuiEx-Regular.ttf", "/data/system/theme/fonts/MiuiEx-Medium.ttf",
        "/data/system/theme/fonts/MiuiExVF.ttf",       "/data/system/theme/fonts/MiuiEx-VF.ttf",
        "/data/system/theme/fonts/MiuiVF.ttf",         "/data/system/theme/fonts/MiLanProVF.ttf",
        "/data/system/theme/fonts/MiSansVF.ttf",       "/data/system/theme/fonts/MiSans-Regular.ttf",
        "/data/system/theme/fonts/MiSansTCVF.ttf",     "/data/system/theme/fonts/Roboto-Regular.ttf",
        "/data/system/theme/fonts/NotoSansCJK-Regular.ttc",
        "/data/system/theme/fonts/NotoSansSC-Regular.otf",
        // updatable fonts (Android 12+)
        "/data/fonts/files/MiSansVF.ttf",              "/data/fonts/files/Roboto-Regular.ttf",
        "/data/fonts/files/NotoSansCJK-Regular.ttc",
        "/system/fonts/MiSansVF.ttf",              "/system/fonts/MiSans-Regular.ttf",
        "/system/fonts/MiSans-Medium.ttf",         "/system/fonts/MiSansTCVF.ttf",
        "/system/product/fonts/MiSansTCVF.ttf",    "/system/fonts/Miui-Regular.ttf",
        "/system/fonts/MiLanProV2.ttf",            "/system/fonts/MiLanProVF.ttf",
        "/system/fonts/HarmonyOS_Sans_SC_Regular.ttf",
        "/system/fonts/OplusSans3-Regular.ttf",    "/system/fonts/OPlusSans3-Regular.ttf",
        "/system/fonts/OPPOSans-Regular.ttf",      "/system/fonts/SamsungOneUI-Regular.ttf",
        "/system/fonts/NotoSansCJK-Regular.ttc",   "/system/fonts/NotoSansCJKSC-Regular.otf",
        "/system/fonts/NotoSansSC-Regular.otf",    "/system/fonts/SourceHanSansSC-Regular.otf",
        "/system/fonts/DroidSansFallbackFull.ttf", "/system/fonts/DroidSansFallback.ttf",
};

// Extra fallback faces, loaded only when the primary fallback is missing a character.
static const char* const kSysSymbols[] = {
        "/system/fonts/NotoSansSymbols-Regular-Subsetted.ttf",
        "/system/fonts/NotoSansSymbols-Regular-Subsetted2.ttf",
        "/system/fonts/NotoSansSymbols-Regular.ttf",
        "/system/fonts/NotoSansSymbols2-Regular.ttf",
        "/system/fonts/NotoSansMath-Regular.ttf",
        "/data/fonts/files/NotoSansSymbols-Regular-Subsetted.ttf",
};
static const char* const kSysCjkExtra[] = {
        "/system/fonts/NotoSansCJK-Regular.ttc",     "/system/fonts/NotoSansCJKSC-Regular.otf",
        "/system/fonts/NotoSansSC-Regular.otf",      "/system/fonts/SourceHanSansSC-Regular.otf",
        "/system/fonts/DroidSansFallbackFull.ttf",   "/system/fonts/DroidSansFallback.ttf",
};
// Script / IPA fallbacks, loaded only for characters the faces above lack. Android keeps these under
// /system/fonts; the order puts the likely script first so only one extra font is read for a kaomoji.
static const char* const kSysScripts[] = {
        "/system/fonts/NotoSansTelugu-Regular.ttf",   "/system/fonts/NotoSansTeluguUI-Regular.ttf",
        "/data/fonts/files/NotoSansTelugu-Regular.ttf",
        "/system/fonts/NotoSansMalayalam-Regular.ttf", "/system/fonts/NotoSansMalayalamUI-Regular.ttf",
        "/data/fonts/files/NotoSansMalayalam-Regular.ttf",
        "/system/fonts/NotoSansThai-Regular.ttf",     "/system/fonts/NotoSansThaiUI-Regular.ttf",
        "/data/fonts/files/NotoSansThai-Regular.ttf",
        "/system/fonts/NotoSansYi-Regular.ttf",       "/data/fonts/files/NotoSansYi-Regular.ttf",
        "/system/fonts/NotoSansLisu-Regular.ttf",
        "/system/fonts/NotoSansTibetan-Regular.ttf",  "/system/fonts/NotoSerifTibetan-Regular.ttf",
        "/data/fonts/files/NotoSansTibetan-Regular.ttf", "/data/fonts/files/NotoSerifTibetan-Regular.ttf",
        "/system/fonts/NotoSansLao-Regular.ttf",      "/system/fonts/NotoSansLaoUI-Regular.ttf",
        "/data/fonts/files/NotoSansLao-Regular.ttf",
        "/system/fonts/NotoSansBengali-Regular.ttf",  "/system/fonts/NotoSansBengaliUI-Regular.ttf",
        "/system/fonts/NotoSansDevanagari-Regular.ttf", "/system/fonts/NotoSansDevanagariUI-Regular.ttf",
        "/system/fonts/NotoSansTamil-Regular.ttf",    "/system/fonts/NotoSansKannada-Regular.ttf",
        "/system/fonts/NotoSansGujarati-Regular.ttf", "/system/fonts/NotoSansGurmukhi-Regular.ttf",
        "/system/fonts/NotoSansOriya-Regular.ttf",    "/system/fonts/NotoSansSinhala-Regular.ttf",
        "/system/fonts/NotoSansMyanmar-Regular.ttf",  "/system/fonts/NotoSansKhmer-Regular.ttf",
        "/system/fonts/NotoSansArabic-Regular.ttf",   "/system/fonts/NotoSansHebrew-Regular.ttf",
        "/system/fonts/NotoSansArmenian-Regular.ttf", "/system/fonts/NotoSansGeorgian-Regular.ttf",
        "/system/fonts/NotoSansEthiopic-Regular.ttf",
        "/system/fonts/NotoSansMath-Regular.ttf",     "/data/fonts/files/NotoSansMath-Regular.ttf",
        "/system/fonts/NotoSansSymbols-Regular.ttf",  "/system/fonts/NotoSansSymbols2-Regular.ttf",
        "/system/fonts/NotoSansSymbols-Regular-Subsetted.ttf",
        "/system/fonts/NotoSansSymbols-Regular-Subsetted2.ttf",
        "/system/fonts/NotoSansModifierLetters-Regular.ttf",
        "/system/fonts/NotoSans-Regular.ttf",         "/data/fonts/files/NotoSans-Regular.ttf",
        "/system/fonts/Roboto-Regular.ttf",           "/data/fonts/files/Roboto-Regular.ttf",
        "/system/fonts/DroidSans.ttf",                "/system/fonts/NotoSansCJK-Regular.ttc",
        "/system/fonts/DroidSansFallbackFull.ttf",    "/system/fonts/DroidSansFallback.ttf",
};
static const char* const kSysBold[] = {
        "/data/system/theme/fonts/MiuiEx-Bold.ttf",    "/data/system/theme/fonts/MiuiEx-Medium.ttf",
        "/data/system/theme/fonts/MiuiExVF.ttf",       "/data/system/theme/fonts/MiuiEx-VF.ttf",
        "/data/system/theme/fonts/MiuiVF.ttf",         "/data/system/theme/fonts/MiLanProVF.ttf",
        "/data/system/theme/fonts/MiSansVF.ttf",       "/data/system/theme/fonts/MiSans-Bold.ttf",
        "/data/system/theme/fonts/MiSansTCVF.ttf",     "/data/system/theme/fonts/Roboto-Bold.ttf",
        "/data/system/theme/fonts/NotoSansCJK-Bold.ttc",
        "/data/system/theme/fonts/NotoSansSC-Bold.otf",
        "/data/fonts/files/MiSansVF.ttf",              "/data/fonts/files/Roboto-Bold.ttf",
        "/data/fonts/files/NotoSansCJK-Bold.ttc",
        "/system/fonts/MiSansVF.ttf",              "/system/fonts/MiSans-Bold.ttf",
        "/system/fonts/MiSans-Semibold.ttf",       "/system/fonts/MiSansTCVF.ttf",
        "/system/product/fonts/MiSansTCVF.ttf",    "/system/fonts/Miui-Bold.ttf",
        "/system/fonts/MiLanProV2.ttf",            "/system/fonts/MiLanProVF.ttf",
        "/system/fonts/HarmonyOS_Sans_SC_Bold.ttf",
        "/system/fonts/OplusSans3-Bold.ttf",       "/system/fonts/OPlusSans3-Bold.ttf",
        "/system/fonts/OPPOSans-Bold.ttf",         "/system/fonts/SamsungOneUI-Bold.ttf",
        "/system/fonts/NotoSansCJK-Bold.ttc",      "/system/fonts/NotoSansCJKSC-Bold.otf",
        "/system/fonts/NotoSansSC-Bold.otf",       "/system/fonts/SourceHanSansSC-Bold.otf",
};

static unsigned char* readFileMin(const char* path, int* outSize, long minSize) {
    int fd = open(path, 0);
    if (fd < 0) return nullptr;
    long sz = lseek(fd, 0, 2);
    if (sz < minSize || sz > 128L * 1024 * 1024) {
        close(fd);
        return nullptr;
    }
    lseek(fd, 0, 0);
    unsigned char* d = (unsigned char*)malloc((size_t)sz);
    if (!d) {
        close(fd);
        return nullptr;
    }
    long got = 0;
    while (got < sz) {
        ssize_t r = read(fd, d + got, (size_t)(sz - got));
        if (r <= 0) break;
        got += r;
    }
    close(fd);
    if (got != sz) {
        free(d);
        return nullptr;
    }
    *outSize = (int)sz;
    return d;
}

static unsigned char* readFile(const char* path, int* outSize) {
    return readFileMin(path, outSize, 1025);
}

static const char* findIn(const char* b, const char* e, const char* needle) {
    size_t n = strlen(needle);
    for (const char* p = b; p + n <= e; p++)
        if (memcmp(p, needle, n) == 0) return p;
    return nullptr;
}

static void trimCopy(const char* b, const char* e, char* out, int cap) {
    while (b < e && (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n')) b++;
    while (e > b && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    int n = (int)(e - b);
    if (n >= cap) n = cap - 1;
    if (n < 0) n = 0;
    memcpy(out, b, (size_t)n);
    out[n] = 0;
}

// MIUI / HyperOS theme fonts live in /data/system/theme/fonts with arbitrary file names, listed by
// that folder's own fonts.xml. Read the family (Chinese first, then the default sans) and pick the
// 400/700 weight so the panel uses the exact font the rest of the phone is showing.
static bool themeFontLookup(bool chinese, int weight, char* out, int cap) {
    int size = 0;
    unsigned char* raw = readFileMin("/data/system/theme/fonts/fonts.xml", &size, 64);
    if (!raw) return false;
    const char* data = (const char*)raw;
    const char* end = data + size;
    bool found = false;
    for (const char* p = data; p && p < end;) {
        p = findIn(p, end, "<family");
        if (!p) break;
        const char* tagEnd = findIn(p, end, ">");
        const char* blockEnd = findIn(p, end, "</family>");
        if (!tagEnd || !blockEnd) break;
        char tag[256];
        trimCopy(p, tagEnd, tag, sizeof tag);
        bool isZh = findIn(tag, tag + strlen(tag), "lang=\"zh") != nullptr;
        bool isSans = findIn(tag, tag + strlen(tag), "name=\"sans-serif\"") != nullptr;
        bool use = chinese ? isZh : (isSans && !isZh);
        if (use) {
            const char* first = nullptr, *firstEnd = nullptr;
            const char* q = tagEnd;
            while (q < blockEnd) {
                q = findIn(q, blockEnd, "<font");
                if (!q) break;
                const char* fe = findIn(q, blockEnd, ">");
                const char* fend = fe ? findIn(fe, blockEnd, "</font>") : nullptr;
                if (!fe || !fend) break;
                char ftag[256];
                trimCopy(q, fe, ftag, sizeof ftag);
                const char* want = weight >= 700 ? "weight=\"700\"" : "weight=\"400\"";
                if (findIn(ftag, ftag + strlen(ftag), want)) {
                    first = fe + 1, firstEnd = fend;
                    break;
                }
                if (!first) first = fe + 1, firstEnd = fend;
                q = fend + 7;
            }
            if (first) {
                char name[256];
                trimCopy(first, firstEnd, name, sizeof name);
                if (name[0] == '/') snprintf(out, cap, "%s", name);
                else snprintf(out, cap, "/data/system/theme/fonts/%s", name);
                found = name[0] != 0;
            }
            if (found) break;
        }
        p = blockEnd + 9;
    }
    free(raw);
    return found;
}

// first candidate that parses and actually has CJK glyphs (a Latin-only system font would break Chinese)
static unsigned char* loadFace(const char* const* paths, int n, const char** name, int* size) {
    for (int i = 0; i < n; i++) {
        int sz = 0;
        unsigned char* d = readFile(paths[i], &sz);
        if (!d) continue;
        stbtt_fontinfo probe;
        if (stbtt_InitFont(&probe, d, stbtt_GetFontOffsetForIndex(d, 0)) &&
            stbtt_FindGlyphIndex(&probe, 0x4E00)) {
            *name = paths[i];
            *size = sz;
            return d;
        }
        free(d);
    }
    return nullptr;
}

static bool setupFace(int face, unsigned char* d, int n) {
    if (!d || n <= 0 || !stbtt_InitFont(&g_f[face], d, stbtt_GetFontOffsetForIndex(d, 0))) return false;
    int a, de, g;
    stbtt_GetFontVMetrics(&g_f[face], &a, &de, &g);
    float em = stbtt_ScaleForMappingEmToPixels(&g_f[face], 1.f);
    g_ascent[face] = a * em;
    g_descent[face] = de * em;
    g_gap[face] = g * em;
    return true;
}

// Loaded on demand: a symbol face for dingbats / arrows the CJK fallback lacks.
static void ensureSymbolFace() {
    if (g_symState) return;
    g_symState = 1;
    for (const char* path : kSysSymbols) {
        int sz = 0;
        unsigned char* d = readFile(path, &sz);
        if (!d) continue;
        stbtt_fontinfo probe;
        bool ok = stbtt_InitFont(&probe, d, stbtt_GetFontOffsetForIndex(d, 0)) &&
                  (stbtt_FindGlyphIndex(&probe, 0x266A) || stbtt_FindGlyphIndex(&probe, 0x2713) ||
                   stbtt_FindGlyphIndex(&probe, 0x2605) || stbtt_FindGlyphIndex(&probe, 0x2192));
        if (ok && setupFace(F_SYMBOL, d, sz)) {
            g_haveSym = true;
            LOG("glyphs: symbol fallback %s", path);
            return;
        }
        free(d);
    }
}

// Loaded on demand: a second system CJK face when the theme fallback is missing a rare character.
static void ensureCjk2Face(int cp) {
    if (g_cjk2State) return;
    g_cjk2State = 1;
    for (const char* path : kSysCjkExtra) {
        int sz = 0;
        unsigned char* d = readFile(path, &sz);
        if (!d) continue;
        stbtt_fontinfo probe;
        if (stbtt_InitFont(&probe, d, stbtt_GetFontOffsetForIndex(d, 0)) && stbtt_FindGlyphIndex(&probe, cp) &&
            setupFace(F_CJK2, d, sz)) {
            g_haveCjk2 = true;
            LOG("glyphs: extra CJK fallback %s", path);
            return;
        }
        free(d);
    }
}

// Loaded on demand: a script / IPA face when all fixed faces above are missing the character.
static void ensureGenFace(int cp) {
    for (int i = 0; i < g_genMissN; i++)
        if (g_genMiss[i] == cp) return;
    if (g_genN >= F_GEN_MAX) return;
    for (const char* path : kSysScripts) {
        bool loaded = false;
        for (int i = 0; i < g_genN; i++)
            if (g_genPath[i] == path) {
                loaded = true;
                break;
            }
        if (loaded) continue;
        int sz = 0;
        unsigned char* d = readFile(path, &sz);
        if (!d) continue;
        stbtt_fontinfo probe;
        if (stbtt_InitFont(&probe, d, stbtt_GetFontOffsetForIndex(d, 0)) &&
            stbtt_FindGlyphIndex(&probe, cp)) {
            int slot = g_genN;
            if (setupFace(F_GEN0 + slot, d, sz)) {
                g_genHave[slot] = true;
                g_genPath[slot] = path;
                g_genN++;
                LOG("glyphs: script fallback %s", path);
                return;
            }
        }
        free(d);
    }
    if (g_genMissN < 64) g_genMiss[g_genMissN++] = cp;
}

bool ready() {
    if (g_state) return g_state > 0;
    g_state = -1;
    // 1) the game's own face, carried inside the module: use it for every slot so Latin, digits and
    //    CJK all look exactly like Phigros. Bold is synthesised (the file has one weight).
    {
        bool ok = true;
        for (int i = 0; i < F_FALLBACK && ok; i++) {
            const unsigned char* d = nullptr;
            int n = 0;
            const char* name = nullptr;
            ok = unity::embeddedFont(i, &d, &n, &name) && d && n > 1000 &&
                 stbtt_InitFont(&g_f[i], d, stbtt_GetFontOffsetForIndex(d, 0)) != 0;
        }
        if (ok) {
            g_cjkBoldSynth = true;
            for (int i = 0; i < F_FALLBACK; i++) {
                int a, de, g;
                stbtt_GetFontVMetrics(&g_f[i], &a, &de, &g);
                float em = stbtt_ScaleForMappingEmToPixels(&g_f[i], 1.f);
                g_ascent[i] = a * em;
                g_descent[i] = de * em;
                g_gap[i] = g * em;
            }
            // Tiny embedded subsets for kaomoji glyphs that many phones lack entirely.
            for (int k = 0; k < 2 && g_genN < F_GEN_MAX; k++) {
                const unsigned char* fd = nullptr;
                int fn = 0;
                if (unity::embeddedFallbackFont(k, &fd, &fn) && fd &&
                    setupFace(F_GEN0 + g_genN, (unsigned char*)fd, fn)) {
                    g_genHave[g_genN] = true;
                    g_genPath[g_genN] = k == 0 ? "embedded:kao" : "embedded:yi";
                    g_genN++;
                    LOG("glyphs: embedded kaomoji fallback %d", k);
                }
            }
            // Symbols / kaomoji missing from the game face (it is a subset of Source Han Sans) fall back to the
            // phone's own CJK font, the same one Unity uses for missing glyphs in a chart.
            char fbPath[320] = {0};
            const char* fbName = nullptr;
            int fbSize = 0;
            unsigned char* fb = nullptr;
            if (themeFontLookup(true, 400, fbPath, (int)sizeof(fbPath)) ||
                themeFontLookup(false, 400, fbPath, (int)sizeof(fbPath))) {
                const char* one[1] = {fbPath};
                fb = loadFace(one, 1, &fbName, &fbSize);
            }
            if (!fb)
                fb = loadFace(kSysRegular, (int)(sizeof(kSysRegular) / sizeof(kSysRegular[0])), &fbName, &fbSize);
            if (fb && stbtt_InitFont(&g_f[F_FALLBACK], fb, stbtt_GetFontOffsetForIndex(fb, 0))) {
                g_haveFb = true;
                int a, de, g;
                stbtt_GetFontVMetrics(&g_f[F_FALLBACK], &a, &de, &g);
                float em = stbtt_ScaleForMappingEmToPixels(&g_f[F_FALLBACK], 1.f);
                g_ascent[F_FALLBACK] = a * em;
                g_descent[F_FALLBACK] = de * em;
                g_gap[F_FALLBACK] = g * em;
            } else if (fb) {
                free(fb);
            }
            g_state = 1;
            LOG("glyphs: own text rendering on (%s%s)", unity::serifFontName(),
                g_haveFb ? " + system symbol fallback" : "");
            return true;
        }
    }
    // 2) fallback: the system CJK face (older builds / missing asset)
    char themeRegPath[320] = {0};
    bool themeReg = themeFontLookup(true, 400, themeRegPath, (int)sizeof(themeRegPath)) ||
                    themeFontLookup(false, 400, themeRegPath, (int)sizeof(themeRegPath));
    const char* sysRegName = nullptr;
    int sysRegSize = 0;
    unsigned char* sysReg = nullptr;
    bool themeRegLoaded = false;
    if (themeReg) {
        const char* one[1] = {themeRegPath};
        sysReg = loadFace(one, 1, &sysRegName, &sysRegSize);
        themeRegLoaded = sysReg != nullptr;
    }
    if (!sysReg)
        sysReg = loadFace(kSysRegular, (int)(sizeof(kSysRegular) / sizeof(kSysRegular[0])), &sysRegName,
                          &sysRegSize);
    const char* sysBoldName = nullptr;
    int sysBoldSize = 0;
    unsigned char* sysBold = nullptr;
    if (themeRegLoaded) {
        char themeBoldPath[320] = {0};
        bool themeBold = themeFontLookup(true, 700, themeBoldPath, (int)sizeof(themeBoldPath)) ||
                         themeFontLookup(false, 700, themeBoldPath, (int)sizeof(themeBoldPath));
        if (themeBold && strcmp(themeBoldPath, themeRegPath) != 0) {
            const char* one[1] = {themeBoldPath};
            sysBold = loadFace(one, 1, &sysBoldName, &sysBoldSize);
        }
        if (!sysBold) {
            sysBold = sysReg;
            sysBoldSize = sysRegSize;
            sysBoldName = sysRegName;
        }
    } else {
        sysBold = loadFace(kSysBold, (int)(sizeof(kSysBold) / sizeof(kSysBold[0])), &sysBoldName, &sysBoldSize);
    }
    for (int i = 0; i <= F_FALLBACK; i++) {
        const unsigned char* d = nullptr;
        int n = 0;
        if (i == F_FALLBACK) {
            if (!sysReg) {
                LOG("glyphs: font %d did not load", i);
                return false;
            }
            d = sysReg, n = sysRegSize;
            g_haveFb = true;
        } else if (i == F_CJK_R && sysReg) {
            d = sysReg, n = sysRegSize;
        } else if (i == F_CJK_B && sysBold) {
            d = sysBold, n = sysBoldSize;
            if (sysRegName && strcmp(sysBoldName, sysRegName) == 0) g_cjkBoldSynth = true;
        } else if (i == F_CJK_B && sysReg) {
            d = sysReg, n = sysRegSize;
            g_cjkBoldSynth = true;
        } else {
            const char* name;
            if (!unity::embeddedFont(i, &d, &n, &name)) {
                LOG("glyphs: font %d did not load", i);
                return false;
            }
        }
        if (!d || !stbtt_InitFont(&g_f[i], d, stbtt_GetFontOffsetForIndex(d, 0))) {
            LOG("glyphs: font %d did not load", i);
            return false;
        }
        int a, de, g;
        stbtt_GetFontVMetrics(&g_f[i], &a, &de, &g);
        float em = stbtt_ScaleForMappingEmToPixels(&g_f[i], 1.f);
        g_ascent[i] = a * em;
        g_descent[i] = de * em;
        g_gap[i] = g * em;
    }
    g_state = 1;
    if (sysReg)
        LOG("glyphs: own text rendering on (system %s + %s fallback)", sysRegName, unity::serifFontName());
    else
        LOG("glyphs: own text rendering on (Noto Sans SC + %s fallback)", unity::serifFontName());
    return true;
}

static int decode(const char*& p) {
    const unsigned char* s = (const unsigned char*)p;
    int c = s[0], n = 1;
    if (c < 0x80) {
    } else if ((c & 0xE0) == 0xC0 && s[1]) c = ((c & 0x1F) << 6) | (s[1] & 0x3F), n = 2;
    else if ((c & 0xF0) == 0xE0 && s[1] && s[2]) c = ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F), n = 3;
    else if ((c & 0xF8) == 0xF0 && s[1] && s[2] && s[3])
        c = ((c & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F), n = 4;
    else c = 0xFFFD;
    p += n;
    return c;
}

struct G {
    int cp, face, glyph;
    bool synth;     // drawn twice (bold wanted, the face has none)
    float x, adv;   // position on its line, advance (px)
};

// the face for a character: the game's own face for Latin, digits and CJK alike, with a system face for the
// symbols / kaomoji it lacks
static bool isCjkExtra(int cp) {
    return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFF00 && cp <= 0xFFEF) || (cp >= 0x20000 && cp <= 0x2FFFF);
}

static bool isCombining(int cp) {
    return (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
           (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
           (cp >= 0xFE20 && cp <= 0xFE2F) ||
           (cp >= 0x0F18 && cp <= 0x0F19) || cp == 0x0F35 || cp == 0x0F37 || cp == 0x0F39 ||
           (cp >= 0x0F71 && cp <= 0x0F7E) || (cp >= 0x0F80 && cp <= 0x0F84) ||
           cp == 0x0F86 || cp == 0x0F87 || (cp >= 0x0F8D && cp <= 0x0F97) ||
           (cp >= 0x0F99 && cp <= 0x0FBC) || cp == 0x0FC6;
}

static void pick(int cp, bool bold, G* g) {
    int face = F_CJK_R;
    int gi = stbtt_FindGlyphIndex(&g_f[face], cp);
    if (!gi && g_haveFb) {
        int fg = stbtt_FindGlyphIndex(&g_f[F_FALLBACK], cp);
        if (fg) {
            gi = fg;
            face = F_FALLBACK;
        }
    }
    if (!gi && isCjkExtra(cp)) {
        ensureCjk2Face(cp);
        if (g_haveCjk2) {
            int fg = stbtt_FindGlyphIndex(&g_f[F_CJK2], cp);
            if (fg) {
                gi = fg;
                face = F_CJK2;
            }
        }
    }
    if (!gi) {
        ensureSymbolFace();
        if (g_haveSym) {
            int fg = stbtt_FindGlyphIndex(&g_f[F_SYMBOL], cp);
            if (fg) {
                gi = fg;
                face = F_SYMBOL;
            }
        }
    }
    for (int k = 0; !gi && k < g_genN; k++) {
        if (!g_genHave[k]) continue;
        int fg = stbtt_FindGlyphIndex(&g_f[F_GEN0 + k], cp);
        if (fg) {
            gi = fg;
            face = F_GEN0 + k;
        }
    }
    if (!gi) {
        ensureGenFace(cp);
        for (int k = 0; !gi && k < g_genN; k++) {
            if (!g_genHave[k]) continue;
            int fg = stbtt_FindGlyphIndex(&g_f[F_GEN0 + k], cp);
            if (fg) {
                gi = fg;
                face = F_GEN0 + k;
            }
        }
    }
    g->face = face;
    g->glyph = gi;
    g->synth = bold;
}

static bool isCjk(int cp) { return cp >= 0x2E80; }
// no line starts with these (Chinese / Japanese closing punctuation)
static bool noStart(int cp) {
    static const int k[] = {0x3001, 0x3002, 0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF01, 0xFF1F, 0xFF09, 0x300D, 0x300F,
                            0x3011, 0x2026, 0x00B7, 0x30FC, ')', ',', '.', '!', '?', ':', ';'};
    for (int v : k)
        if (cp == v) return true;
    return false;
}

struct Layout {
    G* g = nullptr;
    int n = 0;
    int lineStart[64], lineEnd[64], lines = 0;
    float lineW[64];
    float asc = 0, desc = 0, lineH = 0;
    ~Layout() { free(g); }
};

static float scaleOf(int face, float px) { return stbtt_ScaleForMappingEmToPixels(&g_f[face], px); }

static bool layout(const char* s, float px, bool bold, float wrap, Layout* L) {
    int cap = (int)strlen(s) + 1;
    L->g = (G*)malloc(sizeof(G) * cap);
    if (!L->g) return false;
    // shared line box: the larger of the two families
    float asc = g_ascent[F_SERIF_R] > g_ascent[F_CJK_R] ? g_ascent[F_SERIF_R] : g_ascent[F_CJK_R];
    float desc = g_descent[F_SERIF_R] < g_descent[F_CJK_R] ? g_descent[F_SERIF_R] : g_descent[F_CJK_R];
    L->asc = asc * px;
    L->desc = -desc * px;
    L->lineH = (asc - desc) * px * 1.05f;
    for (const char* p = s; *p;) {
        G& g = L->g[L->n];
        g.cp = decode(p);
        if (g.cp == '\r') continue;
        if (g.cp == '\n') {
            g.face = -1, g.adv = 0;
            L->n++;
            continue;
        }
        pick(g.cp, bold, &g);
        int adv, lsb;
        stbtt_GetGlyphHMetrics(&g_f[g.face], g.glyph, &adv, &lsb);
        g.adv = adv * scaleOf(g.face, px);
        if (isCombining(g.cp)) {
            g.adv = 0;  // combining marks sit on the previous glyph
        } else {
            if (g.synth) g.adv += px / 24;
            if (L->n > 0 && L->g[L->n - 1].face == g.face)
                L->g[L->n - 1].adv +=
                    stbtt_GetGlyphKernAdvance(&g_f[g.face], L->g[L->n - 1].glyph, g.glyph) *
                    scaleOf(g.face, px);
        }
        L->n++;
    }
    // lines: explicit breaks, and (wrap > 0) the last allowed break before the width runs out
    int i = 0;
    while (i <= L->n && L->lines < 64) {
        int start = i, lastBreak = -1;
        float x = 0;
        while (i < L->n && L->g[i].face >= 0) {
            G& g = L->g[i];
            if (wrap > 0 && i > start && x + g.adv > wrap && !(g.cp == ' ')) {
                int b = -1;
                if (lastBreak > start) b = lastBreak;
                else if ((isCjk(g.cp) || isCjk(L->g[i - 1].cp)) && !noStart(g.cp)) b = i;
                if (b < 0 && i - 1 > start) b = i;  // one long word: cut it
                if (b > start) {
                    i = b;
                    break;
                }
            }
            if (g.cp == ' ') lastBreak = i + 1;
            else if (i + 1 < L->n && (isCjk(g.cp) || isCjk(L->g[i + 1].cp)) && !noStart(L->g[i + 1].cp))
                lastBreak = i + 1;
            g.x = x;
            x += g.adv;
            i++;
        }
        int end = i;
        while (end > start && L->g[end - 1].cp == ' ') end--;  // trailing spaces don't count
        float w = 0;
        for (int k = start; k < end; k++) {
            L->g[k].x = w;
            w += L->g[k].adv;
        }
        L->lineStart[L->lines] = start;
        L->lineEnd[L->lines] = end;
        L->lineW[L->lines] = w;
        L->lines++;
        if (i < L->n && L->g[i].face < 0) i++;  // past the '\n'
        else if (i >= L->n) break;
        while (i < L->n && L->g[i].cp == ' ' && wrap > 0) i++;  // a wrapped line doesn't start with spaces
    }
    return true;
}

float measure(const char* s, float px, bool bold, float wrap, float* height) {
    if (!ready() || !s) return 0;
    Layout L;
    if (!layout(s, px, bold, wrap, &L)) return 0;
    float w = 0;
    for (int i = 0; i < L.lines; i++)
        if (L.lineW[i] > w) w = L.lineW[i];
    if (height) *height = L.lines ? L.lineH * (L.lines - 1) + L.asc + L.desc : 0;
    return w;
}

// draws `s` at `px` into a new RGBA image (white, coverage in alpha, top row first) with `pad` px around it.
// align: 0 left, 1 centre, 2 right (each line in the widest one). Free *rgba with free().
bool render(const char* s, float px, bool bold, float wrap, int align, int pad, unsigned char** rgba, int* w, int* h,
            float* textW, float* textH) {
    *rgba = nullptr;
    if (!ready() || !s || px < 1) return false;
    Layout L;
    if (!layout(s, px, bold, wrap, &L)) return false;
    float maxW = 0;
    for (int i = 0; i < L.lines; i++)
        if (L.lineW[i] > maxW) maxW = L.lineW[i];
    float th = L.lines ? L.lineH * (L.lines - 1) + L.asc + L.desc : px;
    *textW = maxW;
    *textH = th;
    int W = (int)__builtin_ceil(maxW) + 2 * pad + 2, H = (int)__builtin_ceil(th) + 2 * pad + 2;
    if (W < 4) W = 4;
    if (W > 4096) W = 4096;
    if (H > 4096) H = 4096;
    unsigned char* a = (unsigned char*)calloc((size_t)W * H, 1);
    if (!a) return false;
    unsigned char* tmp = nullptr;
    int tmpCap = 0;
    for (int ln = 0; ln < L.lines; ln++) {
        float x0 = pad + 1 + (align == 1 ? (maxW - L.lineW[ln]) / 2 : align == 2 ? maxW - L.lineW[ln] : 0);
        float base = pad + 1 + L.asc + ln * L.lineH;
        for (int k = L.lineStart[ln]; k < L.lineEnd[ln]; k++) {
            G& g = L.g[k];
            if (g.cp == ' ' || g.face < 0) continue;
            float sc = scaleOf(g.face, px);
            float gx = x0 + g.x;
            int ix = (int)__builtin_floor(gx);
            float sub = gx - ix;
            int bx0, by0, bx1, by1;
            stbtt_GetGlyphBitmapBoxSubpixel(&g_f[g.face], g.glyph, sc, sc, sub, 0, &bx0, &by0, &bx1, &by1);
            int gw = bx1 - bx0, gh = by1 - by0;
            if (gw <= 0 || gh <= 0) continue;
            if (gw * gh > tmpCap) {
                free(tmp);
                tmpCap = gw * gh;
                tmp = (unsigned char*)malloc(tmpCap);
                if (!tmp) break;
            }
            stbtt_MakeGlyphBitmapSubpixel(&g_f[g.face], tmp, gw, gh, gw, sc, sc, sub, 0, g.glyph);
            int by = (int)__builtin_floor(base) + by0;
            int passes = g.synth ? 2 : 1, off = (int)(px / 24) > 1 ? (int)(px / 24) : 1;
            for (int p = 0; p < passes; p++) {
                int bxs = ix + bx0 + p * off;
                for (int y = 0; y < gh; y++) {
                    int yy = by + y;
                    if (yy < 0 || yy >= H) continue;
                    unsigned char* row = a + (size_t)yy * W;
                    const unsigned char* src = tmp + y * gw;
                    for (int x = 0; x < gw; x++) {
                        int xx = bxs + x;
                        if (xx < 0 || xx >= W) continue;
                        int v = row[xx] + src[x];
                        row[xx] = v > 255 ? 255 : (unsigned char)v;
                    }
                }
            }
        }
    }
    free(tmp);
    unsigned char* out = (unsigned char*)malloc((size_t)W * H * 4);
    if (!out) {
        free(a);
        return false;
    }
    for (int i = 0; i < W * H; i++) {
        out[i * 4] = out[i * 4 + 1] = out[i * 4 + 2] = 255;
        out[i * 4 + 3] = a[i];
    }
    free(a);
    *rgba = out;
    *w = W;
    *h = H;
    return true;
}

}  // namespace glyphs
