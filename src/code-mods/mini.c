// Mini Mushroom prototype (NSMB Wii's Mini Mario) for SMM2 v3.0.3 under SMM2Recomp: a code mod for the mod host
// (gamelib-src/modhost.c). Build: python3 -m ziglang cc -target x86_64-windows-gnu -O2 -shared -o mini.dll mini.c
// and put mini.dll in <data>\mods-code\ (reloaded by the host when the file changes). Independent of estilos.dll and
// penguin.dll: it only reads mods-code\estilos_estado.txt (the NSMB Wii variant) like penguin.dll does.
//
// Settings in smm2mods.ini (read again when the file changes):
//   mini=1               on (default 0)
//   mini_debug=1         mini.log in the game folder: pickups (item kind), state changes, the scale candidates
//   mini_key=0           a virtual-key code (118 = F7) that toggles Mini Mario for player 1 while held 0.3 s
//                        (test only; stage 2: off by default, the marked Super Mushroom gives Mini Mario)
//   mini_item_kind=-1    the item kind (item+0xd20, 0 = Super Mushroom) whose pickup gives Mini Mario; -1 = none.
//                        mini_debug logs the kind of every pickup to find it (the Super Mushroom with attribute 1)
//   mini_jump=1.25       the launch vy of a jump x this (Wii: Mini Mario jumps higher)
//   mini_gravity=0.55    gravity x this in the air (floaty fall)
//   mini_fall_max=2.0    the fall speed's cap in px/frame (normal ~4)
//   mini_water=1         runs over water at speed (experimental, see mini.md)
//   mini_water_speed=2.0 the |speed| needed to run on water
//   mini_box=0.5         the hitboxes (both boxes the game registers) x this, bottoms kept (1 = off: no hook)
//   mini_scale_off=0     a float of the player's model holder (+0x2f90 / +0x2f98) to write mini_scale into each frame;
//                        0 = off: the offset is not known yet, mini_debug logs the candidates (floats equal to 1.0)
//   mini_scale=0.5
//
// What Mini Mario is here: small Mario (form 0) for the game's logic, so one hit kills him and he bumps bricks without
// breaking them, as in the Wii; this mod adds the higher jump, the floaty fall, the smaller hitboxes, running on
// water, and (once the field is found) the smaller model. It ends when the form changes (another power-up) or when the
// player dies / leaves the course (the player object goes away).
//
// Player fields used (v3.0.3, see penguin.c and the recomp's lanky.c): +0x230 pos x, +0x234 pos y (floats),
// +0x23c vx, +0x240 vy, +0x274 the horizontal speed the game derives vx from, +0x3f8 state, +0x4a8 form,
// +0x2308 bit 0 on the ground, +0x2f90 / +0x2f98 the model holders (+0x478 the drawn form slot).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <windows.h>

#define EXPORT __declspec(dllexport)
#define LD8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define LD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define LD64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define ST32(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))

#define P_POSX 0x230
#define P_POSY 0x234
#define P_VX 0x23c
#define P_VY 0x240
#define P_SPEED 0x274
#define P_STATE 0x3f8
#define P_FORM 0x4a8
#define P_GROUND 0x2308
#define P_HOLDER 0x2f90
#define P_HOLDER2 0x2f98
#define P_CC_A (0x560 + 0x10)   // the two hitbox objects main+0x1579010 hands to main+0xe288d0 (penguin.c)
#define P_CC_B (0x560 + 0x1d8)
#define STYLE_PTR 0x7002c57d58ull  // *(*(*(this) + 0x30) + 0x1c): the course style (3 NSMBU)
#define PLAYERS 0x7002c19290ull    // ptr: the players at +0x28 + 8 * i (recomp lanky.c)

#define CHANGE_STATE 0x70008b9320ull  // (machine, state): the player's machine is player+0x3f0
#define FORM_REQUEST 0x70015a94a0ull  // (player, int *form): 0 accepted, 1 the same change pending, 2 refused
#define PICKUP_LR 0x7001350378ull     // its call in the item's update (main+0x134ffd0): x19 there = the item
#define CC_REGISTER 0x7000e288d0ull   // (hitbox object): right after the boxes are written for this frame

enum { ST_WALK = 1, ST_FALL = 2, ST_JUMP = 3, ST_CROUCH_JUMP = 7, ST_SWIM = 43, ST_FIRE_SWIM = 46 };

static int m_on, m_debug, m_key = 0, m_item_kind = -1, m_water = 1, m_scale_off;
static float m_jump = 1.25f, m_grav = 0.55f, m_fall_max = 2.0f, m_water_speed = 2.0f, m_box = 0.5f, m_scale = 0.5f;
static long long m_ini_mtime = -2;
static unsigned m_ticks;
static FILE *m_log;
#define MLOG(...) do { if (m_log) { fprintf(m_log, __VA_ARGS__); fflush(m_log); } } while (0)

typedef struct {
    uint64_t player;
    int mini, grace, jumped, holding, logged_scale;
    uint32_t last_state, last_form;
    float last_vy, water_y, last_x;
} Mini;
static Mini g_m[4];

static float getf(uint64_t a) { uint32_t w = LD32(a); float f; memcpy(&f, &w, 4); return f; }
static void setf(uint64_t a, float f) { uint32_t w; memcpy(&w, &f, 4); ST32(a, w); }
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
    if (a < 0x7000000000ull || a >= 0x7f00000000ull) return 0;
    return vq_cached(a, n);
}

// ---- (stage 2, 2026-12-25) the mark: a Super Mushroom placed in the NSMB Wii style and shaken in the editor gets bit
// 0x4 in its course object's flags (rueda_pagina.dll, notas/rueda.md / mini.md). In the level the item has to find its
// course object: a pointer field of the item whose target has the course type (s16) at +0x28 (editor/course object
// layout, flags at +0x1c) or at +0x18 (the course file's raw layout, flags at +0x0c). The field is not known
// statically: it is searched once at the first pickups (readable() is cached, pickups are rare) and kept.
#define MARK_BIT 0x4u
#define TYPE_MUSHROOM 20
static int mark_off = -1, mark_layout;  // (item field holding the pointer; 0x28/0x1c or 0x18/0x0c)
static int course_flags(uint64_t item, int type, uint32_t *flags) {
    if (mark_off >= 0) {
        uint64_t p = LD64(item + mark_off);
        int to = mark_layout ? 0x18 : 0x28, fo = mark_layout ? 0x0c : 0x1c;
        if (!readable(p, 0x30) || *(volatile int16_t *)(uintptr_t)(p + to) != type) return 0;
        *flags = LD32(p + fo);
        return 1;
    }
    static int tries;
    if (tries++ > 20) return 0;  // (never found: not searched again)
    for (uint32_t o = 0x8; o < 0xd40; o += 8) {
        uint64_t p = LD64(item + o);
        if (p < 0x7000000000ull || p >= 0x7f00000000ull || (p & 3) || !readable(p, 0x30)) continue;
        for (int lay = 0; lay < 2; lay++) {
            int to = lay ? 0x18 : 0x28, fo = lay ? 0x0c : 0x1c;
            if (*(volatile int16_t *)(uintptr_t)(p + to) != type) continue;
            uint32_t f = LD32(p + fo);
            MLOG("[mini] course object candidate: item+%#x -> %#llx (%s layout), type %d, flags %08x\n", o,
                 (unsigned long long)p, lay ? "raw" : "editor", type, f);
            mark_off = (int)o, mark_layout = lay, *flags = f;
            return 1;
        }
    }
    MLOG("[mini] no course object found from the item (type %d)\n", type);
    return 0;
}

static const char *ini_path(void) { return getenv("RECOMP_MOD_INI") ? getenv("RECOMP_MOD_INI") : "smm2mods.ini"; }
static long long ini_mtime(void) { struct stat s; return stat(ini_path(), &s) ? -1 : (long long)s.st_mtime; }
static void load_ini(void) {
    m_ini_mtime = ini_mtime();
    FILE *f = fopen(ini_path(), "r");
    if (f) {
        char l[512];
        while (fgets(l, sizeof l, f)) {
#define KI(k, v) else if (!strncmp(l, k "=", sizeof k)) v = atoi(l + sizeof k)
#define KF(k, v) else if (!strncmp(l, k "=", sizeof k)) v = (float)atof(l + sizeof k)
            if (0) {}
            KI("mini", m_on); KI("mini_debug", m_debug); KI("mini_key", m_key); KI("mini_item_kind", m_item_kind);
            KI("mini_water", m_water); KI("mini_scale_off", m_scale_off); KI("mini_mark_off", mark_off);
            KI("mini_mark_layout", mark_layout);
            KF("mini_jump", m_jump); KF("mini_gravity", m_grav); KF("mini_fall_max", m_fall_max);
            KF("mini_water_speed", m_water_speed); KF("mini_box", m_box); KF("mini_scale", m_scale);
        }
        fclose(f);
    }
    if (m_debug && !m_log) m_log = fopen("mini.log", "w");
    MLOG("[mini] on=%d key=%d item_kind=%d jump=%.2f gravity=%.2f fall_max=%.2f water=%d/%.2f box=%.2f scale_off=%#x/%.2f\n",
         m_on, m_key, m_item_kind, m_jump, m_grav, m_fall_max, m_water, m_water_speed, m_box, m_scale_off, m_scale);
}

static int wii_style(void) {  // (NSMBU inside, with the NSMB Wii variant of estilos.dll)
    static unsigned tick; static int v;
    if (tick++ % 60 == 0) {
        FILE *f = fopen("mods-code\\estilos_estado.txt", "r");
        unsigned long pid = 0; int var = 0;
        v = 0;
        if (f) {
            if (fscanf(f, "%lu %d", &pid, &var) == 2 && pid == GetCurrentProcessId()) v = var == 1;
            fclose(f);
        }
    }
    uint64_t sp = LD64(STYLE_PTR), info = sp ? LD64(sp + 0x30) : 0;
    return v && info && LD32(info + 0x1c) == 3;
}

static Mini *slot(uint64_t player, int make) {
    for (int i = 0; i < 4; i++) if (g_m[i].player == player) return &g_m[i];
    if (!make) return NULL;
    for (int i = 0; i < 4; i++)
        if (!g_m[i].player || !readable(g_m[i].player, 0x3000)) { memset(&g_m[i], 0, sizeof g_m[i]); g_m[i].player = player; return &g_m[i]; }
    memset(&g_m[0], 0, sizeof g_m[0]); g_m[0].player = player; return &g_m[0];
}
static int player1(uint64_t player) {
    uint64_t pm = LD64(PLAYERS);
    return pm && readable(pm + 0x28, 8) && LD64(pm + 0x28) == player;
}

// the model holders' floats equal to 1.0 (the scale is one of them): logged once per Mini Mario, to set mini_scale_off
static void log_scale_candidates(Mini *m) {
    if (!m_debug || m->logged_scale) return;
    m->logged_scale = 1;
    uint64_t hs[2] = {LD64(m->player + P_HOLDER), LD64(m->player + P_HOLDER2)};
    for (int k = 0; k < 2; k++) {
        if (!readable(hs[k], 0x1000)) continue;
        MLOG("[mini] holder %d %#llx (slot %u): floats = 1.0 at", k, (unsigned long long)hs[k], LD32(hs[k] + 0x478));
        for (uint32_t o = 0; o < 0x1000; o += 4) if (LD32(hs[k] + o) == 0x3f800000u) MLOG(" +%#x", o);
        MLOG("\n");
    }
    MLOG("[mini] player floats = 1.0 at");
    for (uint32_t o = 0x100; o < 0x800; o += 4) if (LD32(m->player + o) == 0x3f800000u) MLOG(" +%#x", o);
    MLOG("\n");
}

static void set_mini(Mini *m, int on, const char *why) {
    if (m->mini == on) return;
    m->mini = on, m->grace = on ? 30 : 0, m->jumped = 0, m->holding = 0, m->logged_scale = 0;
    MLOG("[mini] player %#llx: Mini Mario %s (%s, form %u)\n", (unsigned long long)m->player, on ? "ON" : "off", why,
         LD32(m->player + P_FORM));
    if (!on && m_scale_off) {  // (the normal size back)
        uint64_t hs[2] = {LD64(m->player + P_HOLDER), LD64(m->player + P_HOLDER2)};
        for (int k = 0; k < 2; k++) if (readable(hs[k] + m_scale_off, 4)) setf(hs[k] + m_scale_off, 1.0f);
    }
}

static int is_air(uint32_t st) { return st == ST_FALL || st == ST_JUMP || st == ST_CROUCH_JUMP; }
static int is_swim(uint32_t st) { return st >= ST_SWIM && st <= ST_FIRE_SWIM; }

static void mini_step(uint64_t player) {
    if (m_ini_mtime == -2 || (m_ticks++ % 64 == 0 && ini_mtime() != m_ini_mtime)) load_ini();
    if (!player) return;
    Mini *m = slot(player, 0);
    if (!m_on && !(m && m->mini)) return;  // (stage 2: the marked mushroom turns it on without mini=1)
    if (!readable(player, 0x3000)) return;
    if (!m) m = slot(player, 1);
    int wii = wii_style();
    uint32_t st = LD32(player + P_STATE), form = LD32(player + P_FORM);

    // the test key (player 1): held 0.3 s toggles
    static int held;
    if (m_on && m_key && player1(player)) {
        if (GetAsyncKeyState(m_key) & 0x8000) {
            if (++held == 18 && wii) set_mini(m, !m->mini, "test key");
        } else held = 0;
    }
    if (!m->mini) { m->last_state = st, m->last_form = form; return; }
    if (!wii) { set_mini(m, 0, "not the NSMB Wii style"); return; }
    if (m->grace > 0) m->grace--;
    else if (form != 0) { set_mini(m, 0, "another form"); return; }
    if (st != m->last_state) MLOG("[mini] state %u -> %u (vy %.2f, ground %d)\n", m->last_state, st, getf(player + P_VY), LD8(player + P_GROUND) & 1);

    float vy = getf(player + P_VY);
    int ground = LD8(player + P_GROUND) & 1;
    // higher jump: the first frame of a jump with the launch's vy
    if ((st == ST_JUMP || st == ST_CROUCH_JUMP) && vy > 0.5f && !m->jumped) {
        m->jumped = 1;
        vy *= m_jump;
        setf(player + P_VY, vy);
        MLOG("[mini] jump: vy -> %.2f\n", vy);
    }
    if (!is_air(st) || ground) m->jumped = 0;
    // floaty fall: what gravity took off vy since our last frame, times mini_gravity; capped fall speed
    if (is_air(st) && !ground && m->last_vy != 0.0f) {
        float d = vy - m->last_vy;
        if (d < 0.0f && d > -1.0f) vy = m->last_vy + d * m_grav;
        if (vy < -m_fall_max) vy = -m_fall_max;
        setf(player + P_VY, vy);
    }
    // running on water (the swim states' entry is skipped in on_call while fast enough; here Mario is kept on the
    // surface, and moved on if the game's update stopped when the change was skipped)
    if (m->holding) {
        float speed = getf(player + P_SPEED);
        if (fabsf(speed) < m_water_speed * 0.8f || st == ST_JUMP || st == ST_CROUCH_JUMP) {
            m->holding = 0;
            MLOG("[mini] water run ends (speed %.2f, state %u)\n", speed, st);
        } else {
            float x = getf(player + P_POSX);
            if (fabsf(x - m->last_x) < 0.01f) setf(player + P_POSX, x + getf(player + P_VX));
            setf(player + P_POSY, m->water_y);
            setf(player + P_VY, 0.0f), vy = 0.0f;
        }
    }
    m->last_x = getf(player + P_POSX);
    m->last_vy = is_air(st) && !ground ? vy : 0.0f;
    // the model's size, once the holder's scale field is known
    log_scale_candidates(m);
    if (m_scale_off > 0 && m_scale_off < 0x1000) {
        uint64_t hs[2] = {LD64(player + P_HOLDER), LD64(player + P_HOLDER2)};
        for (int k = 0; k < 2; k++) if (readable(hs[k] + m_scale_off, 4)) setf(hs[k] + m_scale_off, m_scale);
    }
    m->last_state = st, m->last_form = form;
}

// ---- hooks
EXPORT int mod_hook_list(uint64_t *out, int max) {
    if (m_ini_mtime == -2) load_ini();
    int n = 0;
    if (n < max) out[n++] = FORM_REQUEST;
    if (n < max) out[n++] = CHANGE_STATE;
    // (review 3: every actor's boxes pass there; with the mod off (mini=0, the default) it is not hooked at all)
    if (m_on && m_box < 0.99f && n < max) out[n++] = CC_REGISTER;
    return n;
}

EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (addr == FORM_REQUEST) {  // the item pickup's form request: which item, and is it the Mini Mushroom?
        if (x[30] != PICKUP_LR || !readable(x[19], 0xd40) || !readable(x[1], 4)) return 0;
        uint64_t item = x[19], player = x[0];
        int kind = (int)LD32(item + 0xd20), want = (int)LD32(x[1]);
        static int n;
        uint32_t cflags = 0;
        int marked = kind == 0 && wii_style() && course_flags(item, TYPE_MUSHROOM, &cflags) && (cflags & MARK_BIT);
        if (n++ < 100) MLOG("[mini] pickup%s: item %#llx vtable main+%#llx kind %d (+0xd24 %u +0xd28 %u +0xd2c %u) -> form %d, player form %u\n",
                            marked ? " (marked: Mini Mushroom)" : "", (unsigned long long)item,
                            (unsigned long long)(LD64(item) - 0x7000000000ull), kind,
                            LD32(item + 0xd24), LD32(item + 0xd28), LD32(item + 0xd2c), want, LD32(player + P_FORM));
        if (marked || (m_item_kind >= 0 && kind == m_item_kind && wii_style())) {
            Mini *m = slot(player, 1);
            set_mini(m, 1, "Mini Mushroom");
            // (small Mario for the game: a Super / Fire Mario shrinks, as with the Wii's Mini Mushroom. Already
            // small: the request itself is skipped with 1, "the same change pending", so the item is still taken
            // (main+0x1350384 -> 0x13503d4: the sound, then consumed) instead of 2, refused, which leaves it there)
            if (LD32(player + P_FORM) == 0) { x[0] = 1; return 1; }
            ST32(x[1], 0);
        }
        return 0;
    }
    if (addr == CHANGE_STATE) {  // into the water at speed: stays on the surface (Wii)
        uint64_t player = x[0] - 0x3f0;
        if (!is_swim((uint32_t)x[1])) return 0;
        Mini *m = slot(player, 0);
        if (!m || !m->mini || !m_water) return 0;
        uint32_t cur = LD32(player + P_STATE);
        if (is_swim(cur)) return 0;
        float speed = getf(player + P_SPEED);
        if (fabsf(speed) < m_water_speed && !m->holding) return 0;
        if (!m->holding) {
            m->holding = 1, m->water_y = getf(player + P_POSY);
            MLOG("[mini] water run: swim %u skipped at speed %.2f, surface y %.1f\n", (unsigned)x[1], speed, m->water_y);
        }
        x[0] = 0;
        return 1;
    }
    if (addr == CC_REGISTER) {  // smaller hitboxes: both of a Mini Mario's boxes, bottoms kept
        uint64_t cc = x[0];
        for (int i = 0; i < 4; i++) {
            Mini *m = &g_m[i];
            if (!m->player || !m->mini || (cc != m->player + P_CC_A && cc != m->player + P_CC_B)) continue;
            float oy = getf(cc + 0x64), hw = getf(cc + 0x68), hh = getf(cc + 0x6c);
            if (!(hh > 1.0f && hh < 40.0f && hw > 1.0f && hw < 40.0f)) return 0;
            float bottom = oy - hh, nh = hh * m_box;
            setf(cc + 0x64, bottom + nh), setf(cc + 0x6c, nh), setf(cc + 0x68, hw * (0.5f + m_box * 0.5f));
            return 0;
        }
        return 0;
    }
    return 0;
}

EXPORT void mod_init(void) { memset(g_m, 0, sizeof g_m); m_ini_mtime = -2; }
EXPORT void mod_player_frame(uint64_t player) { mini_step(player); }
