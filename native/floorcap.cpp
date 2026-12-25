// LevelInformation's constructor makes floorPositions (each line's floor now, written by JudgeLineControl.UpdateInfo)
// a float[100]: a chart with more lines (big RPE charts) would throw on line 100 in every note update. Make room
// before the first update of the level.
#include "mod.h"

using namespace il2cpp;
using namespace unity;

static struct {
    int numLI, liLines, liFloors;
    Il2CppClass* single;
} F = {-1, -1, -1, nullptr};

static int listView(Obj* list, Obj*** out) {
    *out = nullptr;
    if (!list) return 0;
    Il2CppClass* k = il2cpp_object_get_class(list);
    static int items = -2, size = -2;
    if (items == -2) {
        items = fieldOffset(k, "_items");
        size = fieldOffset(k, "_size");
    }
    if (items < 0 || size < 0) return 0;
    Il2CppArray* a = fld<Il2CppArray*>(list, items);
    int n = fld<int>(list, size);
    if (!a || n <= 0 || (uintptr_t)n > a->max_length) return 0;
    *out = (Obj**)arrayData(a);
    return n;
}

void floorCapBeforeNotes(Obj* num) {
    if (!alive(num) || F.liFloors < 0) return;
    Obj* li = fld<Obj*>(num, F.numLI);
    if (!alive(li)) return;
    Obj** lines = nullptr;
    int nl = listView(fld<Obj*>(li, F.liLines), &lines);
    Il2CppArray* a = fld<Il2CppArray*>(li, F.liFloors);
    if (!a || (uintptr_t)nl <= a->max_length) return;
    if (!F.single) F.single = findClass("System", "Single");
    Il2CppArray* b = F.single ? newArray(F.single, (uintptr_t)nl) : nullptr;
    if (!b) {
        LOG("floor cap: %d judge lines, the game has room for %d: could not make room", nl, (int)a->max_length);
        return;
    }
    float* src = (float*)((char*)a + sizeof(Il2CppArray));
    float* dst = (float*)((char*)b + sizeof(Il2CppArray));
    for (uintptr_t i = 0; i < a->max_length; i++) dst[i] = src[i];
    fld<Il2CppArray*>(li, F.liFloors) = b;
    LOG("floor cap: %d judge lines, more than the game's %d: room made", nl, (int)a->max_length);
}

bool floorCapInstall() {
    Il2CppClass* NUM = findClass("", "NoteUpdateManager");
    Il2CppClass* LI = findClass("", "LevelInformation");
    if (!NUM || !LI) return false;
    F.numLI = fieldOffset(NUM, "levelInformation");
    F.liLines = fieldOffset(LI, "judgeLineList");
    F.liFloors = fieldOffset(LI, "floorPositions");
    bool ok = F.numLI >= 0 && F.liLines >= 0 && F.liFloors >= 0;
    LOG("floor cap: %s", ok ? "ready" : "OFF (fields missing)");
    return ok;
}
