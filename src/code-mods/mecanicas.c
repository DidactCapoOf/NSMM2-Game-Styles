// NSMB Wii mechanics on SMM2 host parts (tarea 7, notas/mecanicas.md) for SMM2 v3.0.3 under SMM2Recomp: a code mod
// for the mod host. Build: python3 -m ziglang cc -target x86_64-windows-gnu -O2 -shared -o mecanicas.dll mecanicas.c
// and put mecanicas.dll in <data>\mods-code\ (the host reloads it when the file changes). Independent of estilos.dll
// and penguin.dll: it only reads mods-code\estilos_estado.txt ("<pid> <variant>", 1 = NSMB Wii) like hielo.c.
// Only active with the NSMB Wii style; in every other style the host parts behave as in SMM2.
// v3 (tercera tanda). The addresses and fields below come from main.bin; how each was proven is in mecanicas.md.
//
// 1. Rotating platform (lift_zen_kaiten) on the Seesaw: main+0x13d9950 (x0 = seesaw), the angle integrator, is replaced
//    by a constant step of +0x844 (binary angle, 0x40000000 = 90 degrees) with +0x840 (speed) = 0.
// 2. Sand geyser (sandpillar) on the Twister (MapObjTornado, vtable main+0x2943540): the Twister has a height, +0x166c
//    (units; it grows 0.7 a frame up to 128), and its update main+0x13ed4a0 derives the wind effect and the box that
//    lifts Mario from it. We write the height of a rise / stay / sink / rest cycle there each frame, and in
//    main+0x13ee0c0 (the last call of the update, places the sprite) the sprite's Y scale and, near the ground, the box.
// 3. Quicksand (obj_quicksand) on the poison: main+0x15be1f0 (x0 = player), the per-frame hazard check, ends in
//    main+0x1594bd0, which kills when +0x230c has bit 1 (lava) or bit 2 (poison), set by main+0x15764e0 from the
//    area's liquid (1 water, 2 lava, 3 poison). At the check's entry we clear bit 2 until Mario is covered, so only the
//    poison is changed: lava, enemies, falls and crushing keep their own paths.
// 4. Hidden zones on the dotted P block: main+0xda4200 (x2 = list of this frame's visible tiles) draws the tiles;
//    the dotted P blocks (atlas cell 0x2b1, not solid) become the theme's ground fill (0xc4) in front of Mario, and the
//    group he enters dissolves around him.
// 5. Swaying mushrooms: look only, off by default (the collision does not move).
//
// Settings in smm2mods.ini (read again when the file changes):
//   mec_kaiten=1  mec_kaiten_speed=0.5 (degrees per frame)  mec_kaiten_dir=1/-1
//   mec_debug=0             1: mecanicas.log in the game folder (400 lines)
//   mec_diag=1              deaths and their origin -> mods-code\mecanicas_diag.log (60 lines)
//   mec_arena=1             quicksand (0 = poison kills as in SMM2)
//   mec_arena_sink=0.15     sinking, px/frame
//   mec_arena_drag=0.9      horizontal speed kept per frame in the sand
//   mec_arena_jump=0.65     launch speed of a jump out of the sand (1 = the normal jump)
//   mec_arena_ground=1      Mario counts as standing on the sand, so the game lets him jump (0 = he only sinks)
//   mec_arena_tema=-1       only in this theme (-1 any; the poison only exists in the forest at night, 9)
//   mec_geiser=1  mec_geiser_alto=128 (px)  mec_geiser_speed=2.5 (px/frame)  mec_geiser_up=150 / mec_geiser_down=90
//                           (frames at the top / at rest)
//   mec_oculto=1            hidden zones  mec_oculto_tile=0x2b1 (0x163 / 0x162 = dotted blue / red ON/OFF block)
//   mec_oculto_z=16         how far in front of Mario
//   mec_baile=0             pixels of sway of the mushroom semisolids (look only; try 2)
//   (mec_arena_lr and mec_arena_frames of v2 are ignored: that address was the death of any cause)
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <windows.h>

#define EXPORT __declspec(dllexport)
#define LD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define ST32(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))

#define SEESAW_ANGLE_FN 0x70013d9950ull
#define SEESAW_VTABLE 0x7002940888ull   // (the seesaw's vtable, from its constructor main+0x13d752c)
#define SS_VEL 0x840
#define SS_ANGLE 0x844

#define MAIN_BASE 0x7000000000ull
#define LD8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define LD64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define FL(a) (*(volatile float *)(uintptr_t)(a))

#define PL_HAZARD 0x70015be1f0ull      // the player's hazard check (x0 player), once per frame after the terrain
#define PL_DOWN 0x70015a8270ull        // starts the death: enemies, poison, crushed, time (x0 player)
#define PL_DOWN_LAVA 0x70015a8470ull   // starts the death in lava
#define PL_X 0x230
#define PL_Y 0x234
#define PL_Z 0x238
#define PL_VY 0x240
#define PL_SPEED 0x274
#define PL_SLOT 0x288
#define PL_STATE 0x3f8
#define PL_DEAD 0x4a0        // & 0x8020: the game does not look at the liquid either
#define PL_FORM 0x4a8        // 0 small
#define PL_GROUND 0x2308     // bit 0; cleared and found again by main+0x1592b70 every frame, before the hazard check
#define PL_LIQUID 0x230c     // bit 0 water, 1 lava, 2 poison (main+0x15764e0)
#define PL_SURFACE 0x2338    // the liquid's height (float)
#define STYLE_PTR 0x7002c57d58ull

#define TORNADO_UPDATE 0x70013ed4a0ull
#define TORNADO_PLACE 0x70013ee0c0ull  // (called by the update with LR main+0x13eda90, by the init with another)
#define TORNADO_PLACE_LR 0x70013eda90ull
#define TORNADO_VTABLE 0x7002943540ull
#define TN_SCALE_Y 0x1c
#define TN_BOX_CY 0x49c
#define TN_BOX_HH 0x4a4
#define TN_HEIGHT 0x166c
#define TN_STEP 0.7f        // (what the update adds after our value)
#define TN_SPRITE_H 20.48f  // (the sprite's quad goes from about 0 to 20.48 over its position)

#define TILES_DRAW 0x7000da4200ull     // x2: +0x48 entries, +0x50 capacity, +0x54 first, +0x58 count
#define TILE_SIZE 0x14                 // id, flags, x, y, z (centre, units of 1/16 block)
#define TILE_FILL 0xc4

static int k_on = 1, k_dir = 1, m_debug;
static float k_speed = 0.5f;
static int d_on = 1, a_on = 1, a_ground = 1, a_theme = -1;
static float a_sink = 0.15f, a_drag = 0.9f, a_jump = 0.65f;
static int g_on = 1, g_up = 150, g_down = 90;
static float g_max = 128.f, g_speed = 2.5f;
static int o_on = 1, o_tile = 0x2b1;
static float o_z = 16.f, b_px;
static FILE *d_log;
static int d_lines;
static long long m_ini_mtime = -2;
static FILE *m_log;
static int m_lines;
#define MLOG(...) do { if (m_log && m_lines < 400) { fprintf(m_log, __VA_ARGS__); fflush(m_log); m_lines++; } } while (0)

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
            KI("mec_kaiten", k_on); KI("mec_kaiten_dir", k_dir); KI("mec_debug", m_debug);
            KF("mec_kaiten_speed", k_speed);
            KI("mec_diag", d_on); KI("mec_arena", a_on); KI("mec_arena_ground", a_ground);
            KI("mec_arena_tema", a_theme); KF("mec_arena_sink", a_sink); KF("mec_arena_drag", a_drag);
            KF("mec_arena_jump", a_jump); KI("mec_geiser", g_on); KI("mec_geiser_up", g_up);
            KI("mec_geiser_down", g_down); KF("mec_geiser_alto", g_max); KF("mec_geiser_speed", g_speed);
            KI("mec_oculto", o_on); KF("mec_oculto_z", o_z); KF("mec_baile", b_px);
            else if (!strncmp(l, "mec_oculto_tile=", 16)) o_tile = (int)strtol(l + 16, 0, 0);
        }
        fclose(f);
    }
    if (g_speed < 0.1f) g_speed = 0.1f;
    if (g_max > 128.f) g_max = 128.f;  // (the update clamps it there anyway)
    if (g_max < 24.f) g_max = 24.f;
    if (m_debug && !m_log) m_log = fopen("mecanicas.log", "w");
    MLOG("[mec] v3 kaiten=%d geiser=%d (%.0f px, up %d, down %d) arena=%d (sink %.2f ground %d) oculto=%d (%#x) baile=%.1f\n",
         k_on, g_on, g_max, g_up, g_down, a_on, a_sink, a_ground, o_on, o_tile, b_px);
}

// (No VirtualQuery at all: every pointer read below is an argument that the hooked function itself reads right after.)
static int wii_on(void) {  // estilos.dll writes "<pid> <variant>"; 1 = NSMB Wii. Read at most once a second.
    static ULONGLONG last; static int v;
    ULONGLONG now = GetTickCount64();
    if (!last || now - last >= 1000) {
        last = now; v = 0;
        FILE *f = fopen("mods-code\\estilos_estado.txt", "r");
        unsigned long pid = 0; int var = 0;
        if (f) { if (fscanf(f, "%lu %d", &pid, &var) == 2 && pid == GetCurrentProcessId()) v = var == 1; fclose(f); }
    }
    return v;
}

static void tick_ini(void) {
    static ULONGLONG last;
    ULONGLONG now = GetTickCount64();
    if (m_ini_mtime == -2) load_ini();
    else if (now - last >= 2000) { last = now; if (ini_mtime() != m_ini_mtime) load_ini(); }
}

EXPORT int mod_hook_list(uint64_t *out, int max) {
    static const uint64_t H[] = { SEESAW_ANGLE_FN, PL_HAZARD, PL_DOWN, PL_DOWN_LAVA, TORNADO_UPDATE, TORNADO_PLACE,
                                  TILES_DRAW };
    if (m_ini_mtime == -2) load_ini();
    int n = 0;
    for (unsigned i = 0; i < sizeof H / sizeof *H && n < max; i++) out[n++] = H[i];
    return n;
}

static int style_nsmbu(void) {  // (the host style of the Wii one)
    uint64_t a = LD64(STYLE_PTR), b = a ? LD64(a + 0x30) : 0;
    return b && LD32(b + 0x1c) == 3;
}

// ---- the player, as last seen by the hazard check (for the hidden zones)
static uint64_t pl_ptr;
static ULONGLONG pl_time;

static int pl_theme(uint64_t pl) {  // (course theme: 2 castle, 4 water, 9 forest; +0x2c = 1 at night)
    uint64_t a = LD64(pl + 0x48), w = a ? LD64(a + 0x140) : 0;
    return w ? (int)LD32(w + 0x28) : -1;
}

// ---- 3. quicksand
typedef struct { uint64_t pl; ULONGLONG t; float y; int in, n; } Sand;
static Sand sand[4];

static int hazard(uint64_t pl) {
    if (!wii_on()) return 0;
    ULONGLONG now = GetTickCount64();
    pl_ptr = pl, pl_time = now;
    if (!a_on) return 0;
    Sand *s = &sand[LD8(pl + PL_SLOT) & 3];
    if (s->pl != pl || now - s->t > 200) s->pl = pl, s->in = s->n = 0;
    s->t = now;
    float vy = FL(pl + PL_VY);
    if (s->in && vy > 0.5f) {  // the first frame of a jump out of the sand
        FL(pl + PL_VY) = vy * a_jump;
        s->in = 0;
        MLOG("[mec] sand: jump out, vy %.2f -> %.2f\n", vy, vy * a_jump);
    }
    uint32_t liq = LD32(pl + PL_LIQUID);
    if (!(liq & 4) || (liq & 2) || (LD32(pl + PL_DEAD) & 0x8020) || (LD8(pl + 0x4c0) && LD8(pl + 0x4c4)) ||
        LD64(pl + 0x2a30) || (a_theme >= 0 && pl_theme(pl) != a_theme)) {  // (riding or wearing something: as in SMM2)
        s->in = s->n = 0;
        return 0;
    }
    float y = FL(pl + PL_Y), depth = FL(pl + PL_SURFACE) - y;
    if (depth >= (LD32(pl + PL_FORM) ? 28.f : 20.f)) {  // covered: the game's own poison death
        MLOG("[mec] sand: covered at depth %.1f after %d frames\n", depth, s->n);
        s->in = s->n = 0;
        return 0;
    }
    ST32(pl + PL_LIQUID, liq & ~4u);  // (rebuilt every frame by main+0x15764e0: no death this time)
    if (!s->n++) MLOG("[mec] sand: in at depth %.1f vy %.2f state %u\n", depth, vy, LD32(pl + PL_STATE));
    if (vy > 0.f) { s->in = 0; return 0; }  // (jumping: up and out)
    FL(pl + PL_SPEED) = FL(pl + PL_SPEED) * a_drag;
    if (LD32(pl + PL_GROUND) & 1) { s->in = 0; return 0; }  // (a real floor under the sand: he stands on it)
    if (s->in && y < s->y - a_sink) y = s->y - a_sink, FL(pl + PL_Y) = y;  // (never faster than the sand takes him)
    FL(pl + PL_VY) = -a_sink;
    if (a_ground) ST32(pl + PL_GROUND, LD32(pl + PL_GROUND) | 1);  // (read by next frame's states: walk and jump)
    s->in = 1, s->y = y;
    return 0;
}

static int down_diag(uint64_t addr, uint64_t *x) {
    if (!d_on || d_lines >= 60 || !wii_on()) return 0;
    if (!d_log) d_log = fopen("mods-code\\mecanicas_diag.log", "w");
    if (!d_log) return 0;
    uint64_t pl = x[0], fp = x[29], up = fp > 0x10000 ? LD64(fp + 8) : 0;  // (the frame record of the caller)
    uint32_t liq = LD32(pl + PL_LIQUID);
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(d_log, "%02d:%02d:%02d down%s from main+%#llx < main+%#llx: liquid%s%s%s depth %.1f, theme %d, form %u, state %u\n",
            t.wHour, t.wMinute, t.wSecond, addr == PL_DOWN_LAVA ? " (lava)" : "", (unsigned long long)(x[30] - MAIN_BASE),
            (unsigned long long)(up - MAIN_BASE), liq & 4 ? " poison" : "", liq & 2 ? " lava" : "",
            liq & 1 ? " water" : "", FL(pl + PL_SURFACE) - FL(pl + PL_Y), pl_theme(pl), LD32(pl + PL_FORM),
            LD32(pl + PL_STATE));
    fflush(d_log); d_lines++;
    return 0;
}

// ---- 2. geyser: rise, stay, sink, rest (the last 30 frames of the rest it already bubbles: 8 px)
typedef struct { uint64_t a; ULONGLONG t; int f; float h; } Geiser;
static Geiser gs[64];

static Geiser *geiser(uint64_t a, int add) {
    ULONGLONG now = GetTickCount64();
    Geiser *old = 0;
    for (int i = 0; i < 64; i++) {
        if (gs[i].a == a) {
            if (add && now - gs[i].t > 1000) gs[i].f = 0;  // (a new actor in the same place of memory, or a long pause)
            gs[i].t = now;
            return &gs[i];
        }
        if (!old || gs[i].t < old->t) old = &gs[i];
    }
    if (!add) return 0;
    old->a = a, old->t = now, old->f = 0, old->h = 0;
    return old;
}

static int tornado_update(uint64_t a) {
    if (LD64(a) != TORNADO_VTABLE) return 0;
    if (!g_on || !wii_on()) {
        Geiser *g = geiser(a, 0);
        if (g) FL(a + TN_SCALE_Y) = 1.f, g->a = 0;  // (switched off: the plain Twister again)
        return 0;
    }
    Geiser *g = geiser(a, 1);
    int ramp = (int)(g_max / g_speed) + 1, total = 2 * ramp + g_up + g_down, f = g->f++ % total;
    float h;
    if (f < ramp) h = f * g_speed;
    else if (f < ramp + g_up) h = g_max;
    else if (f < 2 * ramp + g_up) h = g_max - (f - ramp - g_up) * g_speed;
    else h = 0.f;
    if (h < 8.f && (f < ramp || f >= total - 30)) h = 8.f;
    if (h < 0.f) h = 0.f;
    if (h > g_max) h = g_max;
    g->h = h;
    FL(a + TN_HEIGHT) = h - TN_STEP;
    return 0;
}

static int tornado_place(uint64_t a) {
    if (LD64(a) != TORNADO_VTABLE) return 0;
    Geiser *g = geiser(a, 0);
    if (!g) return 0;
    float h = FL(a + TN_HEIGHT);  // (after the update: under a liquid the game keeps it lower)
    FL(a + TN_SCALE_Y) = h < 2.f ? 0.1f : h / TN_SPRITE_H;
    if (h < 24.f) {  // (the update never makes the box less than 20 px high: at rest nothing must be lifted)
        FL(a + TN_BOX_CY) = h > 8.f ? h * 0.42f : -12.f;
        FL(a + TN_BOX_HH) = h > 8.f ? h * 0.42f : 0.f;
    }
    return 0;
}

// ---- 4. hidden zones (and 5. the sway of the mushrooms) on the frame's tile list
#define OC_MAX 1024
#define OC_G 128
static struct { int c, r, group; uint64_t e; } oc[OC_MAX];
static short oc_map[OC_G][OC_G];
static struct { int c, r; } oc_open[OC_MAX];  // the cells of the group that is open
static int oc_n_open;
static float oc_x, oc_y, oc_rad;

static int oc_is_open(int c, int r) {
    for (int i = 0; i < oc_n_open; i++) if (oc_open[i].c == c && oc_open[i].r == r) return 1;
    return 0;
}

static int tiles(uint64_t L) {
    if ((!o_on && b_px == 0.f) || !L || !wii_on() || !style_nsmbu()) return 0;
    ULONGLONG now = GetTickCount64();
    if (!pl_ptr || now - pl_time > 200) { oc_n_open = 0; oc_rad = 0; return 0; }  // (not playing: the editor sees them)
    uint64_t buf = LD64(L + 0x48), pl = pl_ptr;
    int cap = (int)LD32(L + 0x50), first = (int)LD32(L + 0x54), cnt = (int)LD32(L + 0x58);
    if (!buf || cap <= 0 || cnt <= 0 || cnt > cap) return 0;
    static unsigned frame; frame++;
    float sway = b_px != 0.f && pl_theme(pl) == 0 ? b_px * sinf(frame * 0.07f) : 0.f;
    int n = 0, c0 = 1 << 30, r0 = 1 << 30;
    for (int i = 0; i < cnt; i++) {
        int k = first + i; if (k >= cap) k -= cap;
        uint64_t e = buf + (uint64_t)k * TILE_SIZE;
        uint32_t id = LD32(e);
        if (sway != 0.f && (id & 15) >= 3 && (id & 15) <= 5 && id >> 4 >= 2 && id >> 4 <= 4) FL(e + 8) = FL(e + 8) + sway;
        if (!o_on || id != (uint32_t)o_tile || n == OC_MAX) continue;
        int c = (int)floorf(FL(e + 8) / 16.f), r = (int)floorf(FL(e + 12) / 16.f);
        oc[n].c = c, oc[n].r = r, oc[n].group = 0, oc[n].e = e; n++;
        if (c < c0) c0 = c;
        if (r < r0) r0 = r;
    }
    if (!n) return 0;
    // the tile Mario is in, and its group (4-connected)
    float px = FL(pl + PL_X), py = FL(pl + PL_Y), ph = LD32(pl + PL_FORM) ? 26.f : 13.f;
    int hit = -1;
    memset(oc_map, -1, sizeof oc_map);
    for (int i = 0; i < n; i++) {
        int c = oc[i].c - c0, r = oc[i].r - r0;
        if (c < OC_G && r < OC_G) oc_map[c][r] = (short)i;
        float x0 = oc[i].c * 16.f, y0 = oc[i].r * 16.f;
        if (px + 4.f > x0 && px - 4.f < x0 + 16.f && py + ph > y0 && py + 1.f < y0 + 16.f) hit = i;
    }
    if (hit >= 0) {
        static short q[OC_MAX];
        int a = 0, b = 0;
        int fresh = !oc_is_open(oc[hit].c, oc[hit].r);
        q[b++] = (short)hit; oc[hit].group = 1;
        while (a < b) {
            int i = q[a++], c = oc[i].c - c0, r = oc[i].r - r0;
            static const int D[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
            for (int d = 0; d < 4; d++) {
                int cc = c + D[d][0], rr = r + D[d][1];
                if (cc < 0 || rr < 0 || cc >= OC_G || rr >= OC_G || oc_map[cc][rr] < 0) continue;
                int j = oc_map[cc][rr];
                if (!oc[j].group) oc[j].group = 1, q[b++] = (short)j;
            }
        }
        if (fresh) { oc_rad = 0; MLOG("[mec] hidden zone: Mario in, %d tiles of %d seen\n", b, n); }
        oc_n_open = 0;
        for (int i = 0; i < b; i++) oc_open[oc_n_open].c = oc[q[i]].c, oc_open[oc_n_open++].r = oc[q[i]].r;
        oc_x = px, oc_y = py + ph / 2;
        if (oc_rad < 600.f) oc_rad += 12.f;
    } else if (oc_rad > 0.f) {
        if (oc_rad > 240.f) oc_rad = 240.f;  // (only what is near closes in sight)
        oc_rad -= 12.f;
        if (oc_rad <= 0.f) oc_rad = 0.f, oc_n_open = 0;
    }
    float z = FL(pl + PL_Z) + o_z;
    for (int i = 0; i < n; i++) {
        float dx = oc[i].c * 16.f + 8.f - oc_x, dy = oc[i].r * 16.f + 8.f - oc_y;
        int open = oc_rad > 0.f && dx * dx + dy * dy < oc_rad * oc_rad && (oc[i].group || (hit < 0 && oc_is_open(oc[i].c, oc[i].r)));
        ST32(oc[i].e, open ? 0 : TILE_FILL);  // (cell 0 of the atlas is empty)
        if (!open) FL(oc[i].e + 16) = z;
    }
    return 0;
}

EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    tick_ini();
    switch (addr) {
    case PL_HAZARD: return hazard(x[0]);
    case PL_DOWN: case PL_DOWN_LAVA: return down_diag(addr, x);
    case TORNADO_UPDATE: return tornado_update(x[0]);
    case TORNADO_PLACE: return x[30] == TORNADO_PLACE_LR ? tornado_place(x[0]) : 0;
    case TILES_DRAW: return tiles(x[2]);
    case SEESAW_ANGLE_FN: break;
    default: return 0;
    }
    if (!k_on || !wii_on()) return 0;
    uint64_t ss = x[0];
    if (*(volatile uint64_t *)(uintptr_t)ss != SEESAW_VTABLE) {  // (only the seesaw: the function is its own,
        static int warned;                                       //  but stay safe if something else calls it)
        if (!warned++) MLOG("[mec] angle fn called on %#llx with vtable %#llx: left alone\n",
                            (unsigned long long)ss, (unsigned long long)*(volatile uint64_t *)(uintptr_t)ss);
        return 0;
    }
    float deg = k_speed * (k_dir < 0 ? -1.f : 1.f);
    int32_t step = (int32_t)(deg * (float)(0x40000000 / 90.0));
    uint32_t a = LD32(ss + SS_ANGLE) + (uint32_t)step;
    ST32(ss + SS_ANGLE, a);
    *(volatile float *)(uintptr_t)(ss + SS_VEL) = 0.f;
    static unsigned calls;
    if (m_debug && (calls++ % 600) == 0)
        MLOG("[mec] seesaw %#llx angle %.1f deg (call %u)\n", (unsigned long long)ss, a * (90.0 / 0x40000000), calls);
    return 1;  // (skip the integrator: no +-45 clamp, no bounce)
}

EXPORT void mod_init(void) { m_ini_mtime = -2; }
