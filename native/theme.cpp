// The accent colour extracted from the app's background image, shared through PhilotMod/accent.txt.
#include "mod.h"

#include <stdio.h>

int themeAccent(bool dark) {
    char path[512];
    snprintf(path, sizeof path, "%s/accent.txt", modFolderPath());
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    char buf[64] = {0};
    fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    unsigned light = 0, darkColor = 0;
    if (sscanf(buf, "%x %x", &light, &darkColor) < 1) return 0;
    unsigned c = dark ? darkColor : light;
    if (!c) c = dark ? light : darkColor;
    return (int)(c & 0xFFFFFFu);
}

int themeMix(int a, int b, float t) {
    if (t <= 0) return a;
    if (t >= 1) return b;
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    int r = (int)(ar + (br - ar) * t + 0.5f);
    int g = (int)(ag + (bg - ag) * t + 0.5f);
    int bl = (int)(ab + (bb - ab) * t + 0.5f);
    return (r << 16) | (g << 8) | bl;
}
