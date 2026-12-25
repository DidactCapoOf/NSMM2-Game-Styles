// rueda_pagina.c v3 (2026-12-25): the Ice Flower and the Mini Mushroom in the Items ring, NSMB Wii style.
//
// Why v2 never did anything (three causes, notas/rueda.md §8):
//   1. Wrong category. The ring's part index is the palette index (table main+0x2cd5e00: 16 Coin ... 19 SuperKinoko,
//      20 FireFlower, 33 Dossun, 34 ChoroPoo), not EditDB's order: Items is category 2 (10 parts), category 4 is enemies.
//   2. GetModuleHandle("estilos.dll") finds nothing: the host loads copies named "<n>_estilos.dll" -> never "Wii".
//   3. Shaking / holding the part never reaches main+0xea5e60: its variant count (vtable +0x5e0, main+0xed06b0 flower,
//      main+0xef4360 mushroom) is 1 outside the SMB1 style, so the game offers no variant.
//
// v3: no second page. The ring holds 12 parts and Items uses 10: slots 11 and 12 become the Ice Flower and the Mini
// Mushroom. The number of parts per category comes from the pointer table main+0x2991d30; for the ring's own code the
// Items entry points to a constant 12 of the game's data (0x2319c08) instead of its 10 (0x23d85ec), and the other
// readers (touch parts menu, search) get the 10 back at their entry. Choosing a slot is the lookup main+0x1922b20 with
// LR main+0x18e1584. The parts are the game's own Fire Flower / Super Mushroom; when the last one taken from the ring
// was slot 11 / 12, the new part is created (main+0xea61e0, descriptor +0x20 type, +0x38 flags) with bit 0x4, which is
// saved with the course and read by hielo.dll / mini.dll.
//
// Icons: the two slots ask for the icons of palette parts 120 and 127 (Sledge Bro, parachute: never in a ring), whose
// pixels are ours only while the ring is open (objetos3.bin).
//
// mods-code\rueda.ini: enabled=1, icons=1, always=0 (1 = also without the Wii style), debug=1 (each lookup too)
// Log: mods-code\rueda_pagina.log, always (400 lines at most, only on events).
#include <stdarg.h>
#include "objetos3.h"

#define UI_UPDATE G(0x18eae20)    // the editor UI's update (every frame)
#define RING_ENTER G(0x18e0990)   // State::cSelectParts
#define RING_UPDATE G(0x18e0c40)
#define RING_EXIT G(0x18e1620)
#define RING_OPEN G(0x18e4960)
#define RING_NEXT G(0x18e5a80)
#define RING_PREV G(0x18e5600)
#define RING_ICON G(0x18e5f20)    // (editor, icon, category, slot)
#define LIST_FN G(0x1922b20)      // (category, slot) -> u32 *palette index
#define LR_CHOSEN G(0x18e1584)
#define ICON_TEX G(0x17bdbc0)     // (FRES, u32 *part, style, attribute) -> texture
#define LR_RING_ICON G(0x19135e8)
#define CREATE_PART G(0xea61e0)   // (part manager, descriptor)
#define ATTR_FN G(0xea5e60)
#define SECTORS_FN G(0x1923720)    // (selector, u32 *count, ...): the stick's sectors, built for the category just chosen
#define COUNT_PTR G(0x2991d40)    // (table main+0x2991d30, entry 2)
#define COUNT_10 G(0x23d85ec)
#define COUNT_12 G(0x2319c08)
#define ED_CATEGORY 0x16a8
#define CAT_ITEMS 2
static const uint64_t OTHERS[] = {G(0x1922cd0), G(0x19230e0), G(0x1923300), G(0x18f6e20), G(0x18e3700)};
static const uint32_t ITEMS[10] = {16, 17, 18, 19, 20, 23, 105, 21, 22, 47};
static uint32_t slot_part[2] = {20, 19};              // slot 11 FireFlower, slot 12 SuperKinoko
static const int COURSE_TYPE[2] = {34, 20};
static uint32_t icon_part[2] = {120, 127};
static const char *ICON_NAME[2] = {"WU_Lyt_P_MegaBros_00", "WU_Lyt_P_parachute_00"};
static const char *WHAT[2] = {"Ice Flower", "Mini Mushroom"};

static int on = 1, icons = 1, always, debug, ready;
static int armed[2];
static int icon_slot = -1;
static uint64_t icon_px[2];
static int ring_open;
static FILE *lg;
static int nlog;
static void LOG(const char *f, ...) {
    if (!lg || nlog >= 400) return;
    nlog++;
    va_list a;
    va_start(a, f);
    vfprintf(lg, f, a);
    va_end(a);
    fflush(lg);
}
static int active(void) { return ready && on && (always || o3_wii()); }
static void set_count(int extra) {
    if (!ready) return;
    uint64_t want = extra ? COUNT_12 : COUNT_10;
    if (LD64(COUNT_PTR) != want) ST64(COUNT_PTR, want);
}
static void icons_put(int show) {
    for (int k = 0; k < 2; k++) {
        const O3Ent *e = icon_px[k] ? o3_ent(ICON_NAME[k]) : NULL;
        if (!e || !readable(icon_px[k], e->size)) continue;
        int r = o3_put(icon_px[k], e, show);
        if (r < 0) LOG("[rueda] icon %s: other pixels there, not touched\n", ICON_NAME[k]), icon_px[k] = 0;
    }
}

__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    const uint64_t H[] = {UI_UPDATE, RING_ENTER, RING_UPDATE, RING_EXIT, RING_OPEN, RING_NEXT, RING_PREV, RING_ICON,
                          LIST_FN, ICON_TEX, CREATE_PART, ATTR_FN, SECTORS_FN};
    int n = 0;
    if (!ready || !on) return 0;
    for (unsigned i = 0; i < sizeof H / sizeof *H && n < max; i++) out[n++] = H[i];
    for (unsigned i = 0; i < sizeof OTHERS / sizeof *OTHERS && n < max; i++) out[n++] = OTHERS[i];
    return n;
}
__declspec(dllexport) void mod_init(void) {
    lg = fopen("mods-code\\rueda_pagina.log", "w");
    FILE *f = fopen("mods-code\\rueda.ini", "r");
    if (f) {
        char l[128];
        while (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "enabled=", 8)) on = atoi(l + 8);
            else if (!strncmp(l, "icons=", 6)) icons = atoi(l + 6);
            else if (!strncmp(l, "always=", 7)) always = atoi(l + 7);
            else if (!strncmp(l, "debug=", 6)) debug = atoi(l + 6);
        }
        fclose(f);
    }
    // (only with the game's own data exactly as read in v3.0.3)
    const volatile uint32_t *t = (const volatile uint32_t *)(uintptr_t)G(0x23d826c);
    int ok = readable(G(0x23d826c), 40) && readable(COUNT_PTR, 8) && readable(COUNT_12, 4) && LD32(COUNT_12) == 12 &&
             LD32(COUNT_10) == 10 && (LD64(COUNT_PTR) == COUNT_10 || LD64(COUNT_PTR) == COUNT_12);
    for (int i = 0; ok && i < 10; i++) ok = t[i] == ITEMS[i];
    if (ok) {
        MEMORY_BASIC_INFORMATION mi;
        if (VirtualQuery((void *)(uintptr_t)COUNT_PTR, &mi, sizeof mi) &&
            !(mi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            DWORD old;
            ok = VirtualProtect((void *)(uintptr_t)COUNT_PTR, 8, PAGE_READWRITE, &old);
            LOG("[rueda] count table was read only (%#lx): %s\n", mi.Protect, ok ? "made writable" : "FAILED");
        }
    }
    ready = ok;
    LOG("[rueda] v3 loaded: enabled %d icons %d always %d, game data %s, Wii style now %d\n", on, icons, always,
        ok ? "ok" : "NOT as expected: off", ok ? o3_wii() : 0);
}

__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (addr == UI_UPDATE || addr == RING_UPDATE || addr == RING_OPEN || addr == RING_NEXT || addr == RING_PREV) {
        int a = active();
        static int was = -1;
        if (a != was) LOG("[rueda] editor: 12 slots in Items %s\n", a ? "ON (NSMB Wii)" : "off"), was = a;
        set_count(a);
        if (addr == RING_OPEN) LOG("[rueda] ring filled: category %d\n", (int)LD32(x[0] + ED_CATEGORY));
        return 0;
    }
    if (addr == RING_ENTER) {
        ring_open = 1;
        LOG("[rueda] ring opened (category %d)\n", (int)LD32(x[0] + ED_CATEGORY));
        set_count(active());
        return 0;
    }
    if (addr == RING_EXIT) {
        ring_open = 0;
        LOG("[rueda] ring closed\n");
        if (icons) icons_put(0);
        return 0;
    }
    if (addr == RING_ICON) {
        icon_slot = (int)(uint32_t)x[2] == CAT_ITEMS && (uint32_t)x[3] >= 10 && active() ? (int)(uint32_t)x[3] - 10 : -1;
        return 0;
    }
    if (addr == LIST_FN) {
        int cat = (int)(uint32_t)x[0], slot = (int)(uint32_t)x[1], a = active();
        if (debug) LOG("[rueda] lookup category %d slot %d (lr main+%#llx)\n", cat, slot, (unsigned long long)(x[30] - G(0)));
        int extra = a && cat == CAT_ITEMS && slot >= 10 && slot < 12;
        if (x[30] == LR_CHOSEN) {
            uint32_t part = extra ? slot_part[slot - 10] : cat == CAT_ITEMS && slot >= 0 && slot < 10 ? ITEMS[slot] : ~0u;
            LOG("[rueda] chosen: category %d slot %d (Wii %d)%s%s\n", cat, slot, a, extra ? ": " : "", extra ? WHAT[slot - 10] : "");
            for (int k = 0; k < 2; k++)
                if (part == slot_part[k]) armed[k] = extra;
        }
        if (!extra) return 0;
        x[0] = (uint64_t)(uintptr_t)&slot_part[slot - 10];
        return 1;
    }
    if (addr == ICON_TEX) {
        if (icon_slot < 0 || x[30] != LR_RING_ICON) return 0;
        int k = icon_slot;
        icon_slot = -1;
        if (!icons || k > 1 || !o3_ent(ICON_NAME[k])) return 0;
        if (!icon_px[k]) {
            uint32_t sz = 0;
            uint64_t px = LD32(x[0]) == 0x53455246 ? o3_texture(x[0], ICON_NAME[k], &sz) : 0;
            LOG("[rueda] icon %s: pixels %#llx (%u bytes)\n", ICON_NAME[k], (unsigned long long)px, sz);
            if (px && sz == o3_ent(ICON_NAME[k])->size) icon_px[k] = px;
        }
        if (!icon_px[k]) return 0;
        icons_put(1);
        if (icon_px[k]) x[1] = (uint64_t)(uintptr_t)&icon_part[k];
        return 0;
    }
    if (addr == CREATE_PART) {
        uint64_t lr = x[30], d = x[1];
        if (lr != G(0xf9e21c) && lr != G(0xfad234) && lr != G(0xfbe1c0)) return 0;  // (put by the player)
        int type = (int)LD32(d + 0x20);
        for (int k = 0; k < 2; k++) {
            if (type != COURSE_TYPE[k]) continue;
            int m = armed[k] && active();
            if (m) ST32(d + 0x38, LD32(d + 0x38) | O3_MARK);
            LOG("[rueda] part put: type %d flags %08x %s(lr main+%#llx)\n", type, LD32(d + 0x38), m ? "MARKED " : "",
                (unsigned long long)(lr - G(0)));
        }
        return 0;
    }
    if (addr == SECTORS_FN) {
        uint64_t ed = x[30] == G(0x18ecb10) ? x[0] - 0x7d0 : x[30] == G(0x18ecb68) ? x[0] - 0x808 : 0;
        if (ed && LD32(ed + ED_CATEGORY) == CAT_ITEMS && LD32(x[1]) == 10 && active()) ST32(x[1], 12);
        return 0;
    }
    if (addr == ATTR_FN) {
        LOG("[rueda] variant asked (menu / shaken): attribute %u\n", (unsigned)x[1]);
        return 0;
    }
    for (unsigned i = 0; i < sizeof OTHERS / sizeof *OTHERS; i++)
        if (addr == OTHERS[i]) { set_count(0); return 0; }
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) {
    (void)h, (void)r;
    if (why == DLL_PROCESS_DETACH && !r) {  // (unloaded by the host: everything as the game had it)
        if (icons) icons_put(0);
        set_count(0);
        if (lg) fclose(lg);
    }
    return TRUE;
}
