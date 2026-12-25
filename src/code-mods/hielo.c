// hielo.c v3 (2026-12-25): Ice Flower (NSMB Wii) for SMM2 v3.0.3 under SMM2Recomp. See objetos3.h, notas/hielo.md.
//
//   - The marked Fire Flower (bit 0x4, put by rueda_pagina.dll) looks like the Wii's Ice Flower, in the editor and in the
//     level: its model set asks for WU_Object_kinopio, whose entry in the pack holds our file (entradas/).
//   - A player who takes it becomes Ice Mario: Fire Mario for the game (form 2), with the Wii's ice clothes
//     (player_body.1 / player_head.1 of Player_MarioMdl written over in memory, and put back when it ends). Only Mario:
//     the other characters have their own files.
//   - The balls are still the game's fireballs. Same numbers as the Wii's (NSMBW-Decomp d_a_iceball.cpp, FireMove:
//     vx 3.6, vy -3, gravity -0.4375, fall -4; SMM2 main+0xdf1750: 3.625, -3, -0.4375, -4): nothing to change there.
//     ball=1 (off, not proven): the snow ball's model instead of the fire one.
//   - Freezing enemies: not done (a mod can only watch and skip calls, it cannot create the ice block; notas/hielo.md).
//
// mods-code\hielo.ini: hielo=1, texturas=1, ball=0, ball_scale=0.34, debug=0. Log: mods-code\hielo.log (1500 lines).
#include <stdarg.h>
#include "objetos3.h"
#define EXPORT __declspec(dllexport)
#define VT_FLOWER G(0x29290f0)
#define VT_EDIT_FLOWER G(0x2877ed0)
#define VT_FIREBALL G(0x2863b98)
#define ITEM_UPDATE G(0x134ffd0)
#define BALL_START G(0xdf1750)
#define BALL_UPDATE G(0xdf1600)
#define MODEL_BUILD G(0x1429b00)
#define BALL_MODEL_LR G(0xdf1dac)
#define PLAYERS G(0x2c19290)
#define P_FORM 0x4a8
#define FORM_FIRE 2

static FILE *lg;
static int on = 1, tex_on = 1, ball, debug, nlog;
static float ball_scale = 0.34f;
static void LOG(const char *f, ...) {
    if (!lg || nlog > 1500) return;
    va_list a; va_start(a, f); vfprintf(lg, f, a); va_end(a); fflush(lg); nlog++;
}
static struct { uint64_t player; uint32_t form; int ice; ULONGLONG touch; int touch_ice; } pl[4];

static uint64_t player_at(int i) {
    uint64_t pm = LD64(PLAYERS);
    return i >= 0 && i < 4 && o3_ptr(pm) ? LD64(pm + 0x28 + 8 * i) : 0;
}
static int thrower_is_ice(uint64_t b) {
    uint64_t p = player_at((int)(int8_t)LD8(b + 0x288));
    for (int i = 0; i < 4; i++) if (p && pl[i].player == p) return pl[i].ice;
    return 0;
}

// ---- Ice Mario's clothes
static const char *TEX[2] = {"player_body.1", "player_head.1"};
static uint64_t tx_res, tx_px[2];
static int tx_shown;
static void clothes(int show) {
    if (!tex_on || (!show && !tx_shown)) return;
    const O3Ent *e[2] = {o3_ent(TEX[0]), o3_ent(TEX[1])};
    static int said;
    if (!e[0] || !e[1]) { if (!said++) LOG("[hielo] no objetos3.bin: clothes stay as they are\n"); return; }
    uint64_t r = o3_resource("WU_Player_MarioMdl");
    if (!r) { tx_res = 0, tx_shown = 0; return; }
    if (r != tx_res) {  // (loaded again: found again)
        uint64_t f = o3_fres(r);
        tx_res = r, tx_px[0] = tx_px[1] = 0;
        for (int k = 0; f && k < 2; k++) {
            uint32_t sz = 0;
            tx_px[k] = o3_texture(f, TEX[k], &sz);
            if (sz != e[k]->size) tx_px[k] = 0;
        }
        LOG("[hielo] Mario's model: resource %#llx FRES %#llx body %#llx head %#llx\n", (unsigned long long)r,
            (unsigned long long)f, (unsigned long long)tx_px[0], (unsigned long long)tx_px[1]);
    }
    for (int k = 0; k < 2; k++) {
        if (!tx_px[k] || !readable(tx_px[k], e[k]->size)) continue;
        int w = o3_put(tx_px[k], e[k], show);
        if (w) LOG("[hielo] %s: %s\n", TEX[k], w < 0 ? "other pixels there, not touched" : show ? "ice clothes on" : "fire clothes back");
        if (w < 0) tx_px[k] = 0;
    }
    tx_shown = show;
}
static void refresh(void) {
    int any = 0;
    for (int i = 0; i < 4; i++) any |= pl[i].player && pl[i].ice;
    clothes(any && o3_wii());
}

EXPORT void mod_init(void) {
    lg = fopen("mods-code\\hielo.log", "w");
    FILE *f = fopen("mods-code\\hielo.ini", "r");
    if (f) {
        char l[128];
        while (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "hielo=", 6)) on = atoi(l + 6);
            else if (!strncmp(l, "texturas=", 9)) tex_on = atoi(l + 9);
            else if (!strncmp(l, "ball=", 5)) ball = atoi(l + 5);
            else if (!strncmp(l, "ball_scale=", 11)) ball_scale = (float)atof(l + 11);
            else if (!strncmp(l, "debug=", 6)) debug = atoi(l + 6);
        }
        fclose(f);
    }
    LOG("[hielo] v3 loaded: on %d clothes %d ball %d, objetos3.bin %s\n", on, tex_on, ball, o3_ent(TEX[0]) ? "found" : "MISSING");
}
EXPORT int mod_hook_list(uint64_t *out, int max) {
    const uint64_t H[] = {O3_MODEL, ITEM_UPDATE, BALL_START, MODEL_BUILD, BALL_UPDATE};
    int n = 0, want = !on ? 0 : ball ? 5 : 3;
    for (; n < want && n < max; n++) out[n] = H[n];
    return n;
}
EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (!on) return 0;
    if (addr == O3_MODEL) {
        uint32_t fl = 0; int ed = 0;
        int r = o3_model_call(x, VT_FLOWER, VT_EDIT_FLOWER, "Object_kinopio", "WU_Object_kinopio", "flower_model", &fl, &ed);
        static int n;
        if (r && (r != 1 || (fl & O3_MARK) || debug) && n++ < 200)
            LOG("[hielo] %s Fire Flower flags %08x: %s\n", ed ? "editor" : "level", fl,
                r == 2 ? "Ice Flower look" : r == 1 ? "normal look" : r == -1 ? "resource WU_Object_kinopio not loaded" :
                r == -2 ? "resource without readable FRES" : "WU_Object_kinopio is not our model (old pack?)");
        return 0;
    }
    if (addr == ITEM_UPDATE) {  // (+0xd28: the player that touched it, -1 none)
        uint64_t item = x[0];
        int who = (int)LD32(item + 0xd28);
        if (who < 0 || who > 3 || LD64(item) != VT_FLOWER) return 0;
        uint64_t p = player_at(who);
        int ice = (LD32(item + 0x58) & O3_MARK) && o3_wii();
        for (int i = 0; i < 4; i++) {
            if (!p || pl[i].player != p) continue;
            pl[i].touch = GetTickCount64(), pl[i].touch_ice = ice;
            LOG("[hielo] player %d (form %u) touches a flower, flags %08x%s\n", who, LD32(p + P_FORM), LD32(item + 0x58),
                ice ? " (Ice Flower)" : "");
            // (already Fire / Ice: the game eats the flower without a change of form)
            if (LD32(p + P_FORM) == FORM_FIRE && pl[i].ice != ice) pl[i].ice = ice, refresh();
        }
        return 0;
    }
    uint64_t b = x[0];
    if (addr == BALL_START) {
        if (LD64(b) != VT_FIREBALL) return 0;
        static int n;
        int ice = thrower_is_ice(b);
        if (n++ < 20) LOG("[hielo] ball thrown by player %d%s\n", (int)(int8_t)LD8(b + 0x288), ice ? " (Ice Mario)" : "");
        return 0;
    }
    if (addr == BALL_UPDATE) {
        if (LD64(b) == VT_FIREBALL && thrower_is_ice(b))
            for (int i = 0; i < 3; i++) memcpy((void *)(uintptr_t)(b + 0x18 + 4 * i), &ball_scale, 4);
        return 0;
    }
    if (addr == MODEL_BUILD && x[30] == BALL_MODEL_LR) {
        if (!o3_ptr(x[19]) || LD64(x[19]) != VT_FIREBALL || !o3_wii() || !thrower_is_ice(x[19])) return 0;
        static O3Str res, mdl;
        res.vt = mdl.vt = O3_SAFESTRING_VT, res.str = "Enemy_gabonballsnow", mdl.str = "gabonballsnow_model";
        x[2] = (uint64_t)(uintptr_t)&res, x[3] = (uint64_t)(uintptr_t)&mdl;
    }
    return 0;
}
EXPORT void mod_player_frame(uint64_t player) {
    if (!on || !o3_ptr(player)) return;
    int i = 0;
    for (; i < 4 && pl[i].player && pl[i].player != player; i++) {}
    if (i == 4) { memset(pl, 0, sizeof pl); i = 0; }  // (new players: a new course)
    pl[i].player = player;
    uint32_t form = LD32(player + P_FORM);
    if (form != pl[i].form) {
        int ice = form == FORM_FIRE && pl[i].touch_ice && GetTickCount64() - pl[i].touch < 3000;
        LOG("[hielo] player %d form %u -> %u%s\n", i, pl[i].form, form, ice ? " (Ice Mario)" : "");
        pl[i].form = form;
        if (ice != pl[i].ice) pl[i].ice = ice, refresh();
    }
    static ULONGLONG t;  // (the style or the model file may have changed meanwhile)
    if ((pl[i].ice || tx_shown) && GetTickCount64() - t > 1000) t = GetTickCount64(), refresh();
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) {
    (void)h;
    if (why == DLL_PROCESS_DETACH && !r) { clothes(0); if (lg) fclose(lg); }
    return TRUE;
}
