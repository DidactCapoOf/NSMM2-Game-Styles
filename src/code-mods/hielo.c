// hielo.c: Ice Flower (NSMB Wii) for SMM2 v3.0.3 under SMM2Recomp, stage 1 = tracer + Ice Mario bookkeeping.
// Mod host API as penguin.c: mod_init, mod_hook_list, mod_on_call (return 1 skips the call), mod_player_frame.
// No threads. Log: mods-code\hielo.log (capped). Settings: mods-code\hielo.ini (hielo=0 turns everything off).
//
// Static facts (main+X = guest 0x7000000000 + X; img.pkl relocations, notas/hielo.md):
//   ItemFireFlower      vtable main+0x29290f0 (getName main+0x1353860, slot 0x10)
//     slot 0x140 main+0x13538b0: sets its first speed: vy (+0x240) 2.0 or 2.5 by flag 0x10000000 of +0x520 (the
//                                 flower's own flags; candidate for the placed piece's variant bit) -> hooked
//     slot 0x2e0 main+0x1353930: picks one of two resources by slot 0x610 (always 1 for items)
//   BulletPlayerFire    vtable main+0x2863b98 (getName main+0xdf1530)
//     slot 0x2c8 main+0xdf1750: start (reads +0x288 player index, +0x26c, sets the bounce speed from a table) -> hooked
//     slot 0x2d0 main+0xdf1d00: builds its model "Object_firebar"/"firebar_model" (main+0x1429b00) -> hooked (log)
//   BulletPlayerSuperBall vtable main+0x2864870 (SMB1's bouncing ball: an alternative base for the ice ball)
//   MapObjBlockFreeze   vtable main+0x2937970 (SMM2's ice block, the look of a frozen enemy; WU_Object_block_kori)
//   player: +0x4a8 form (2 = Fire), +0x3f8 state, +0x23c vx, +0x240 vy (penguin.c)
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <windows.h>

#define EXPORT __declspec(dllexport)
#define LD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define LD64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define LDF(a) (*(volatile float *)(uintptr_t)(a))
#define MAIN 0x7000000000ull

#define VT_FIREFLOWER (MAIN + 0x29290f0)
#define VT_FIREBALL (MAIN + 0x2863b98)
#define H_FLOWER_SPEED (MAIN + 0x13538b0)
#define H_BALL_START (MAIN + 0xdf1750)
#define H_BALL_MODEL (MAIN + 0xdf1d00)
#define FLOWER_VARIANT 0x10000000u  // (stage 1 guess; +0x520 is a runtime flag word: probably NOT the variant)
#define FORM_REQUEST (MAIN + 0x15a94a0)  // (player, int *form) — the item pickup calls it with LR = PICKUP_LR, x19 = item
#define PICKUP_LR (MAIN + 0x1350378)
#define MARK_BIT 0x4u                    // course object flags (+0x1c): the "shaken" attribute, set by rueda_pagina.dll
#define TYPE_FLOWER 34
#define P_FORM 0x4a8
#define FORM_FIRE 2

static FILE *lg;
static int on = 1, nlog;
static void LOG(const char *f, ...) {
    if (!lg || nlog > 4000) return;
    va_list a; va_start(a, f); vfprintf(lg, f, a); va_end(a); fflush(lg); nlog++;
}
// (2026-12-25) VirtualQuery costs 15-20 ms per call in the recomp: called from hooks it froze the game (Koopas,
// placing parts). Committed regions are remembered for 2 s; a hit costs a few comparisons.
static int vq_cached(uint64_t a, size_t n) {
    static uint64_t cb[32], ce[32]; static ULONGLONG ct[32]; static unsigned cn;
    ULONGLONG now = GetTickCount64();
    for (unsigned i = 0; i < 32; i++)
        if (a >= cb[i] && a + n <= ce[i] && now - ct[i] < 2000) return 1;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return 0;
    uint64_t b = (uint64_t)(uintptr_t)mi.BaseAddress, e = b + mi.RegionSize;
    unsigned k = cn++ % 32; cb[k] = b, ce[k] = e, ct[k] = now;
    return e >= a + n;
}
static int readable(uint64_t a, size_t n) {
    if (a < MAIN || a > 0x7fffffffffffull) return 0;
    return vq_cached(a, n);
}
static int wii_on(void) {  // (estilos writes "<pid> <variant>" here; 1 = NSMB Wii)
    static unsigned tick; static int v;
    if (tick++ % 60 == 0) {
        FILE *f = fopen("mods-code\\estilos_estado.txt", "r");
        unsigned long pid = 0; int var = 0; v = 0;
        if (f) { if (fscanf(f, "%lu %d", &pid, &var) == 2 && pid == GetCurrentProcessId()) v = var == 1; fclose(f); }
    }
    return v;
}

// ---- (stage 2) the mark: the item's course object (a pointer field of the item, searched once at the first pickups,
// as mini.c) with type 34 at +0x28 and flags at +0x1c (or the raw course layout: type +0x18, flags +0x0c).
static int mark_off = -1, mark_layout;
static int course_flags(uint64_t item, int type, uint32_t *flags) {
    if (mark_off >= 0) {
        uint64_t p = LD64(item + mark_off);
        int to = mark_layout ? 0x18 : 0x28, fo = mark_layout ? 0x0c : 0x1c;
        if (!readable(p, 0x30) || *(volatile int16_t *)(uintptr_t)(p + to) != type) return 0;
        *flags = LD32(p + fo);
        return 1;
    }
    static int tries;
    if (tries++ > 20) return 0;
    for (uint32_t o = 0x8; o < 0xd40; o += 8) {
        uint64_t p = LD64(item + o);
        if (p < MAIN || p >= 0x7f00000000ull || (p & 3) || !readable(p, 0x30)) continue;
        for (int lay = 0; lay < 2; lay++) {
            int to = lay ? 0x18 : 0x28, fo = lay ? 0x0c : 0x1c;
            if (*(volatile int16_t *)(uintptr_t)(p + to) != type) continue;
            LOG("[hielo] course object candidate: item+%#x -> %#llx (%s layout), flags %08x\n", o,
                (unsigned long long)p, lay ? "raw" : "editor", LD32(p + fo));
            mark_off = (int)o, mark_layout = lay, *flags = LD32(p + fo);
            return 1;
        }
    }
    LOG("[hielo] no course object found from the flower\n");
    return 0;
}

// ---- Ice Mario bookkeeping: the last flower seen with the variant bit, the player who became Fire right after
static uint64_t last_ice_flower; static DWORD last_ice_t;
static struct { uint64_t player; uint32_t form; int ice; } pl[4];

EXPORT void mod_init(void) {
    lg = fopen("mods-code\\hielo.log", "a");
    FILE *f = fopen("mods-code\\hielo.ini", "r");
    if (f) {
        char l[128];
        while (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "hielo=", 6)) on = l[6] != '0';
            else if (!strncmp(l, "mark_off=", 9)) mark_off = atoi(l + 9);
            else if (!strncmp(l, "mark_layout=", 12)) mark_layout = atoi(l + 12);
        }
        fclose(f);
    }
    memset(pl, 0, sizeof pl); nlog = 0;
    LOG("[hielo] loaded (stage 2: marked flower -> Ice Mario), on=%d\n", on);
}

EXPORT int mod_hook_list(uint64_t *out, int max) {
    const uint64_t H[] = {H_FLOWER_SPEED, H_BALL_START, H_BALL_MODEL, FORM_REQUEST};
    int n = 0;
    for (; n < 4 && n < max; n++) out[n] = H[n];
    return n;
}

static void dump_floats(const char *what, uint64_t a, uint32_t from, uint32_t to) {
    char buf[512]; int k = 0;
    for (uint32_t o = from; o < to && k < 480; o += 4) k += snprintf(buf + k, sizeof buf - k, " %x:%.2f", o, LDF(a + o));
    LOG("[hielo] %s%s\n", what, buf);
}

EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (!on) return 0;
    if (addr == FORM_REQUEST) {  // a pickup: is it a marked fire flower (Ice Flower) in the Wii style?
        if (x[30] != PICKUP_LR || !readable(x[19], 0xd40)) return 0;
        uint64_t item = x[19];
        if (LD64(item) != VT_FIREFLOWER) return 0;
        uint32_t cf = 0;
        int marked = wii_on() && course_flags(item, TYPE_FLOWER, &cf) && (cf & MARK_BIT);
        static int n;
        if (n++ < 60) LOG("[hielo] fire flower picked up %#llx: course flags %08x%s\n", (unsigned long long)item, cf,
                          marked ? " (marked: Ice Flower)" : "");
        if (marked) last_ice_flower = item, last_ice_t = GetTickCount();
        return 0;
    }
    uint64_t a = x[0];
    if (!readable(a, 0x700)) return 0;
    if (addr == H_FLOWER_SPEED) {
        if (LD64(a) != VT_FIREFLOWER) return 0;
        uint32_t fl = LD32(a + 0x520);
        static int n;
        if (n++ < 60)
            LOG("[hielo] fire flower %#llx starts: +0x520 %08x (variant bit %d) +0x524 %08x +0x2b8 %u wii %d\n",
                (unsigned long long)a, fl, (fl & FLOWER_VARIANT) != 0, LD32(a + 0x524), LD32(a + 0x2b8) & 0xff, wii_on());
        // (stage 1 heuristic removed: the mark is read at pickup, see FORM_REQUEST)
        return 0;
    }
    if (addr == H_BALL_START || addr == H_BALL_MODEL) {
        if (LD64(a) != VT_FIREBALL) return 0;
        static int n;
        if (n++ < 40) {
            LOG("[hielo] fireball %#llx %s: player %d +0x26c %d\n", (unsigned long long)a,
                addr == H_BALL_START ? "start" : "model", (int)(int8_t)(LD32(a + 0x288) & 0xff), (int)LD32(a + 0x26c));
            if (addr == H_BALL_START && n < 6) dump_floats("  ", a, 0x220, 0x260);
        }
        return 0;
    }
    return 0;
}

EXPORT void mod_player_frame(uint64_t player) {
    if (!on || !readable(player, 0x500)) return;
    int i = 0;
    for (; i < 4 && pl[i].player && pl[i].player != player; i++) {}
    if (i == 4) return;
    pl[i].player = player;
    uint32_t form = LD32(player + P_FORM);
    if (form != pl[i].form) {
        // (became Fire within 2 s of touching a flower with the variant bit, in the Wii style: Ice Mario)
        int ice = form == FORM_FIRE && last_ice_flower && GetTickCount() - last_ice_t < 2000;
        LOG("[hielo] player %#llx form %u -> %u%s\n", (unsigned long long)player, pl[i].form, form,
            ice ? " (Ice Mario)" : "");
        pl[i].form = form, pl[i].ice = ice;
        if (ice) last_ice_flower = 0;
    }
}
