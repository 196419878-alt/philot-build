// The font carried inside the mod (app/src/main/cpp/fonts/cmdysj.ttf.z), embedded with .incbin. The build
// script writes pm_assets.h (PM_FONTS_DIR = that folder's absolute path) into its output folder.
//   cmdysj.ttf.z   the game's own face (zlib-compressed), used for every glyph (Latin, digits and CJK), so
//     the in-game panel matches Phigros. Bold text is synthesised by the renderer (see glyphs.cpp).
#include "mod.h"
#include "pm_assets.h"
#include <stdlib.h>
#include <zlib.h>

#if defined(__APPLE__)
#define PM_ASM_SECT ".section __TEXT,__const\n"
#define PM_ASM_SYM(n) "_" n
#define PM_ASM_HIDE(n) ".private_extern _" n "\n"
#else
#define PM_ASM_SECT ".section .rodata.philot_fonts,\"a\"\n"
#define PM_ASM_SYM(n) n
#define PM_ASM_HIDE(n) ".hidden " n "\n"
#endif
#define PM_EMBED(name, file)                                                                                   \
    __asm__(PM_ASM_SECT ".p2align 4\n" ".globl " PM_ASM_SYM(#name) "\n" PM_ASM_HIDE(#name) PM_ASM_SYM(#name) ":\n" \
            ".incbin \"" PM_FONTS_DIR "/" file "\"\n" ".globl " PM_ASM_SYM(#name "_end") "\n"              \
            PM_ASM_HIDE(#name "_end") PM_ASM_SYM(#name "_end") ":\n" ".byte 0\n" ".text\n");

static const int kFontRawSize = 8470944;
static const int kSplashW = 768;
static const int kSplashH = 480;
static const int kSplashRawSize = kSplashW * kSplashH * 4;

PM_EMBED(pm_font_game_z, "cmdysj.ttf.z")
// Tiny subsets for kaomoji glyphs missing from cmdysj and absent on many phones:
// main: U+227C U+227D U+02D5 U+0F72 U+0F80 U+0ED2 U+09E7; yi: U+A4B0 U+A4B1.
PM_EMBED(pm_font_kao, "kao_main.ttf")
PM_EMBED(pm_font_yi, "kao_yi.ttf")

// splash-style preview thumbnails (raw RGBA32, bottom row first: what Texture2D.SetPixels32 expects); which: 0 = 2.0,
// 1 = 3.0, 2 = 4.0. Stored zlib-compressed so the native library stays small; inflated on first use.
PM_EMBED(pm_splash_2_z, "splash_2.rgba.z")
PM_EMBED(pm_splash_3_z, "splash_3.rgba.z")
PM_EMBED(pm_splash_4_z, "splash_4.rgba.z")

extern "C" {
extern const unsigned char pm_font_game_z[], pm_font_game_z_end[];
extern const unsigned char pm_font_kao[], pm_font_kao_end[], pm_font_yi[], pm_font_yi_end[];
extern const unsigned char pm_splash_2_z[], pm_splash_2_z_end[];
extern const unsigned char pm_splash_3_z[], pm_splash_3_z_end[];
extern const unsigned char pm_splash_4_z[], pm_splash_4_z_end[];
}

static unsigned char* g_fontPixels = nullptr;
static unsigned char* g_splashPixels = nullptr;

static bool inflateAsset(const unsigned char* src, const unsigned char* end, size_t rawSize, unsigned char** out) {
    if (*out) return true;
    unsigned char* d = (unsigned char*)malloc(rawSize);
    if (!d) return false;
    uLongf dl = (uLongf)rawSize;
    int r = uncompress(d, &dl, src, (uLong)(end - src));
    if (r != Z_OK || dl != rawSize) {
        free(d);
        return false;
    }
    *out = d;
    return true;
}

namespace unity {
bool embeddedFont(int which, const unsigned char** data, int* size, const char** name) {
    // Every slot (serif regular/bold, CJK regular/bold) points at the same game face: one blob instead of
    // four copies, and the panel can never fall back to a different-looking font.
    if (which < 0 || which > 3) return false;
    if (!inflateAsset(pm_font_game_z, pm_font_game_z_end, (size_t)kFontRawSize, &g_fontPixels)) {
        LOG("assets: font inflate failed");
        return false;
    }
    *data = g_fontPixels;
    *size = kFontRawSize;
    *name = "cmdysj.ttf";
    return *size > 1000;
}
bool embeddedFallbackFont(int which, const unsigned char** data, int* size) {
    const unsigned char* p = nullptr;
    const unsigned char* e = nullptr;
    if (which == 0) p = pm_font_kao, e = pm_font_kao_end;
    else if (which == 1) p = pm_font_yi, e = pm_font_yi_end;
    else return false;
    *data = p;
    *size = (int)(e - p);
    return *size > 1000;
}
const char* serifFontName() { return "cmdysj"; }

// the splash preview pixels for a style (which: 0 = 2.0, 1 = 3.0, 2 = 4.0). false when out of range.
// *data is RGBA32 (bottom row first), *size its byte count, *w / *h its dimensions.
bool embeddedSplash(int which, const unsigned char** data, int* size, int* w, int* h) {
    const unsigned char* src = nullptr;
    const unsigned char* end = nullptr;
    switch (which) {
    case 0: src = pm_splash_2_z; end = pm_splash_2_z_end; break;
    case 1: src = pm_splash_3_z; end = pm_splash_3_z_end; break;
    case 2: src = pm_splash_4_z; end = pm_splash_4_z_end; break;
    default: return false;
    }
    if (!inflateAsset(src, end, (size_t)kSplashRawSize, &g_splashPixels)) {
        LOG("assets: splash %d inflate failed", which);
        return false;
    }
    *data = g_splashPixels;
    *size = kSplashRawSize;
    *w = kSplashW;
    *h = kSplashH;
    return *size >= *w * *h * 4;
}
}  // namespace unity
