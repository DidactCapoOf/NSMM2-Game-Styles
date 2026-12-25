// Penguin Suit prototype (NSMB Wii-style mechanics) for SMM2 v3.0.3 under SMM2Recomp.
//
// A code mod for the mod host (gamelib-src/modhost.c): build it into penguin.dll and put that in <data>\mods-code\.
// The host calls mod_player_frame once per player update (main+0x158a5c4), before the game's own update runs, and
// reloads this DLL when the file changes, so no recompile of the game is needed. smm2mods.ini is read again when
// it changes too.
//
// What it does (only when penguin=1 in smm2mods.ini, only in New Super Mario Bros. U style courses):
//   - A Fire Mario counts as Penguin Mario (form 2 stays form 2 for the game: damage, fireballs and the item rules
//     are SMM2's; the look stays Fire Mario until there are models of our own).
//   - Belly slide: crouching while running keeps the speed instead of braking (cState_Crouch / CrouchWalk), at least
//     SLIDE_SPEED px/frame in the facing direction, until the player stands up, jumps, hits a wall or leaves the
//     ground. A crouch jump out of a slide keeps the momentum (the game's own jump does that).
//   - Fast swimming: in the swim states the horizontal speed builds up to SWIM_MAX instead of SMM2's water cap.
//
// Everything here is our own code; it reads and writes only the player's fields listed below.
// Fields of the player actor (v3.0.3), from the recomp's notes and the binary:
//   +0x23c vx (float, px/frame)       [inf: the speed vector before vy at +0x240 - CHECK with penguin_debug=1]
//   +0x240 vy (float)                 [obs: recomp lanky.c]
//   +0x3f0 state machine, +0x3f8 the current state's index ([machine+8], main+0x8b9320 changeState)
//   +0x4a8 form (0 Normal, 1 Super, 2 Fire, 3 Propeller, ... the game's "Invalid, Normal, Super, Fire..." enum)
//   +0x2308 bit 0: on the ground      [obs: recomp lanky.c]
//   the course style: *(*(*(main+0x2c57d58) + 0x30) + 0x1c) (0 SMB1, 1 SMB3, 2 SMW, 3 NSMBU, 4 3D World)
//           [obs: recomp costume.c / smm1_extras.c]. (Not the player's +0x2f90 holder: penguin_debug 2026-12-19 read
//           garbage there.)
//   +0x23c vx [obs 2026-12-19 penguin_debug: 1.48 walking, 3.0 running, the sign follows the direction]
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>

#define LD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#ifndef LD8
#define LD8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#endif
#define LD64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define ST32(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))
#ifdef _WIN32
#define PG_EXPORT __declspec(dllexport)
#else
#define PG_EXPORT __attribute__((visibility("default")))
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PG_VX 0x23c
#define PG_VY 0x240
#define PG_SPEED 0x274  // the horizontal speed the game derives vx from each frame [obs 2026-12-19 speed finder: =vx in 1196 of 1200 moving frames]
#define PG_STATE 0x3f8
#define PG_FORM 0x4a8
#define PG_GROUND 0x2308
#ifndef PG_STYLE_PTR
#define PG_STYLE_PTR 0x7002c57d58ull  // main (0x7000000000) + 0x2c57d58
#endif

#define PG_STYLE_NSMBU 3
#define PG_FORM_FIRE 2
#define PG_FORM_FLYING 13  // ("Invalid, Normal, Super, Fire, Propeller, Mant, Sippo, Mega, Neko, Builder, SuperBall,
                           //   Link, Frog, Balloon, Flying, ...": the Super Acorn; the NSMB Wii style's Penguin Suit)

// player states (index in the player's state machine, main+0x15e1358 registers them in this order)
enum {
    ST_WALK = 1, ST_FALL = 2, ST_JUMP = 3, ST_CROUCH = 5, ST_CROUCH_END = 6, ST_CROUCH_JUMP = 7,
    ST_CROUCH_SWIM = 9, ST_CROUCH_WALK = 11, ST_CROUCH_SWIM_WALK = 12, ST_SLIP = 21, ST_SWIM = 43,
    ST_CROUCH_SWIM_JUMP = 44, ST_FIRE_SWIM = 46,
};

// Belly slide as in NSMB Wii (behaviour taken from the NSMBW decompilation, our own code):
//   - it starts from a crouch at |speed| >= 1.0;
//   - it pushes forward: target = |speed| + f, f = |speed| / HIGH_SPEED + 0.2 kept within 0.5..1.0, at most 4.0;
//   - the speed goes toward the target by 0.1 a frame, and on flat ground it does not brake.
#define SLIDE_START 1.0f
#define SLIDE_MAX 4.0f
#define SLIDE_ACCEL 0.1f
#define HIGH_SPEED 3.0f    // SMM2 NSMBU-style running speed [obs 2026-12-19: 3.0]
#define SLIDE_HOLD 70        // (frames at full speed before the slide slows down)
#define SLIDE_FRICTION 0.035f  // (speed lost per frame after that)
#define ST_SLIP_END 18
#define SLIDE_SPEED 2.4f   // (the harness' floor: any slide keeps at least this)
// ---- (2026-12-24) flat hitbox while the belly slide lasts (static analysis of main, notas/hitbox.md):
//   - +0x480 bit 3 (0x8): the low (crouch) hitbox. The player's update (vtable +0x2a0 = main+0x159e750, every frame)
//     copies it to the hitbox component (player+0x560, flag at comp+0xc88 = player+0x11e8); main+0x1579290 then
//     picks the crouch box (index 9 for big forms: centre y 7, half height 7 -> 14 px instead of 24) for the box that
//     touches enemies and items (comp+0x70) and the second one (comp+0x238: 16 px instead of 28).
//     cState_Crouch's init (main+0x15a0b30) sets it, its end clears it; cState_Slip (main+0x15ddfd0) does NOT set it.
//   - +0x49c bit 8 (0x100): the low terrain sensors (pose 1 at +0x1290: head 13.9 px instead of 27, main+0x1592480).
//     cState_Slip already sets it (and its end clears it), so on the belly Mario already fits under one block.
//   - +0x230c bit 7 (0x80): standing up would hit a ceiling (main+0x15948b0, rebuilt every frame by the terrain
//     update main+0x1592b70). cState_Crouch stays crouched while it is set.
#define PG_STATUS 0x480
#define PG_LOWBOX 0x8u
#define PG_BGLOW_WORD 0x49c
#define PG_BGLOW 0x100u
#define PG_CEIL_WORD 0x230c
#define PG_CEIL 0x80u
#define PG_CC_A (0x560 + 0x10)   // the hitbox objects handed to main+0xe288d0 (register): box (offX, offY, halfW,
#define PG_CC_B (0x560 + 0x1d8)  // halfH) at +0x60 (= comp+0x70 and comp+0x238)
#define CC_REGISTER 0x7000e288d0ull
#define FLAT_SCALE 0.7f          // penguin_slide_hitbox=2: the crouch box's height x this, its bottom kept
#define ST_LANDING 4
#define ST_WALL_SLIDE 23  // (cState_WallSlide; 24 cState_WallJump; names from main+0x15e1358)
#define ST_CROUCH_JUMP_END 8
#define SWIM_MAX 2.2f      // fast swimming: horizontal cap
#define SWIM_GAIN 1.06f    // ... reached by this factor per frame while moving

typedef struct {
    uint64_t player;
    int sliding;           // 0 no, else the direction (+1 / -1)
    int penguin;           // (this frame: the Penguin Suit is on)
    float target;          // the slide's speed (|px/frame|)
    int slide_frames;      // (frames since the slide started)
    int slide_over;        // (v8) the slide ended on the ground (wall / slowed down): the next crouch asked becomes standing
    uint32_t last_state, last_form, last_style;
    float last_vx;
    int flat;              // (the low hitbox bit was set by us for this slide)
    int flat_logged;       // (the flatter box was logged for this slide)
    int ceil_kept;         // (the slide was kept going under a low ceiling)
    int air_frames;        // (v6) frames in an air state (Fall/Jump/crouch jump/glide) in a row
    int fall_ground;       // (v6) frames in Fall with the ground bit set
    int unstick_n;         // (v6) times the ground bit was cleared to let the landing happen again
    int slide_jump;        // (2026-12-24 v5) a jump out of the belly slide: its direction (+1/-1), 0 none
    float jump_speed;      // ... the slide's speed, kept through the jump
    int slide_fall;        // (v7) off a ledge out of the belly slide: its direction (+1/-1), 0 none
    int anim_n;            // (v7) animations replaced by "slip" in this jump/fall (log cap)
} PgPlayer;

static PgPlayer pg_p[4];
static int pg_loaded, pg_on, pg_debug, pg_slide = 1, pg_swim = 1, pg_slide_pose = 1, pg_still_item = 1;
static int pg_slide_hitbox = 1;
static int pg_slide_ceiling = 0;
static int pg_unstick = 1;       // (v6) Fall on the ground for 20 frames: the ground bit cleared once (the landing again)
static int pg_no_wallcling = 1;  // (v8) no acorn wall cling (state 53) for the Penguin Suit: no endless fall at walls
static int pg_stand_after = 1;   // (v8) the belly slide's end (wall or slowed down): Mario stands up, as in the Wii
static int pg_wallslide = 1;     // (v9) wall slide and wall jump of the plain player (23/24), as in the Wii, instead of
                                 // the acorn's wall cling (53); 0 = v8 (no wall at all)
static int pg_no_glide = 1;      // (v5) the acorn's glide check is not run for the Penguin Suit (the endless fall)
static int pg_slide_air_pose = 1; // (v7) jump/fall out of the belly slide: the slide's pose ("slip" = M_slip) kept
static int pg_slide_jump = 1;    // (v5) a jump out of the belly slide stays low (the game's crouch jump), speed kept
static int pg_item_spin = 0;     // (v5) 0: the Penguin Suit item does not play the acorn's spinning 'wait' animation  // (2026-12-24 15:19: on, Diego's Mario slid for ever: the "low ceiling" bit is not that; off until checked)  // 0 off, 1 the crouch box while sliding, 2 lower still (FLAT_SCALE)
static long long pg_ini_mtime = -1;
static unsigned pg_ticks;
static FILE *pg_log;

static const char *pg_ini(void) { return getenv("RECOMP_MOD_INI") ? getenv("RECOMP_MOD_INI") : "smm2mods.ini"; }
static long long pg_mtime(void) { struct stat s; return stat(pg_ini(), &s) ? -1 : (long long)s.st_mtime; }

static void pg_load(void) {
    pg_loaded = 1;
    pg_ini_mtime = pg_mtime();
    pg_on = 0, pg_debug = 0, pg_slide = 1, pg_swim = 1, pg_slide_pose = 1, pg_still_item = 1, pg_slide_hitbox = 1;
    pg_no_glide = 1, pg_slide_jump = 1, pg_item_spin = 0, pg_no_wallcling = 1, pg_stand_after = 1, pg_wallslide = 1;
    const char *ini = pg_ini();
    FILE *f = fopen(ini, "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            if (!strncmp(line, "penguin=", 8)) pg_on = atoi(line + 8) != 0;
            else if (!strncmp(line, "penguin_debug=", 14)) pg_debug = atoi(line + 14) != 0;
            else if (!strncmp(line, "penguin_slide=", 14)) pg_slide = atoi(line + 14) != 0;
            else if (!strncmp(line, "penguin_swim=", 13)) pg_swim = atoi(line + 13) != 0;
            else if (!strncmp(line, "penguin_slide_pose=", 19)) pg_slide_pose = atoi(line + 19) != 0;
            else if (!strncmp(line, "penguin_still_item=", 19)) pg_still_item = atoi(line + 19) != 0;
            else if (!strncmp(line, "penguin_slide_hitbox=", 21)) pg_slide_hitbox = atoi(line + 21);
            else if (!strncmp(line, "penguin_slide_ceiling=", 22)) pg_slide_ceiling = atoi(line + 22);
            else if (!strncmp(line, "penguin_no_glide=", 17)) pg_no_glide = atoi(line + 17) != 0;
            else if (!strncmp(line, "penguin_no_wallcling=", 21)) pg_no_wallcling = atoi(line + 21) != 0;
            else if (!strncmp(line, "penguin_stand_after=", 20)) pg_stand_after = atoi(line + 20) != 0;
            else if (!strncmp(line, "penguin_wallslide=", 18)) pg_wallslide = atoi(line + 18) != 0;
            else if (!strncmp(line, "penguin_unstick=", 16)) pg_unstick = atoi(line + 16) != 0;
            else if (!strncmp(line, "penguin_slide_jump=", 19)) pg_slide_jump = atoi(line + 19) != 0;
            else if (!strncmp(line, "penguin_slide_air_pose=", 23)) pg_slide_air_pose = atoi(line + 23) != 0;
            else if (!strncmp(line, "penguin_item_spin=", 18)) pg_item_spin = atoi(line + 18) != 0;
        }
        fclose(f);
    }
    if (getenv("RECOMP_MOD_PENGUIN")) pg_on = atoi(getenv("RECOMP_MOD_PENGUIN")) != 0;
    if (pg_debug && !pg_log) pg_log = fopen("penguin_debug.log", "w");
    if (pg_log) {
        fprintf(pg_log, "[penguin] on=%d slide=%d swim=%d slide_hitbox=%d no_glide=%d slide_jump=%d item_spin=%d unstick=%d air_pose=%d no_wallcling=%d stand_after=%d wallslide=%d (v9)\n",
                pg_on, pg_slide, pg_swim, pg_slide_hitbox, pg_no_glide, pg_slide_jump, pg_item_spin, pg_unstick, pg_slide_air_pose,
                pg_no_wallcling, pg_stand_after, pg_wallslide);
        fflush(pg_log);
    }
}

#define PGLOG(...) do { if (pg_log) { fprintf(pg_log, __VA_ARGS__); fflush(pg_log); } } while (0)

static float pg_getf(uint64_t a) { uint32_t w = LD32(a); float f; memcpy(&f, &w, 4); return f; }
static void pg_setf(uint64_t a, float f) { uint32_t w; memcpy(&w, &f, 4); ST32(a, w); }

static PgPlayer *pg_slot(uint64_t player) {
    for (int i = 0; i < 4; i++)
        if (pg_p[i].player == player) return &pg_p[i];
    for (int i = 0; i < 4; i++)
        if (!pg_p[i].player) { memset(&pg_p[i], 0, sizeof pg_p[i]); pg_p[i].player = player; return &pg_p[i]; }
    static int next;  // (more than 4 players seen over time: reuse the slots in turn)
    PgPlayer *p = &pg_p[next++ & 3];
    memset(p, 0, sizeof *p);
    p->player = player;
    return p;
}


// ---- speed field finder (penguin_debug=1): which floats of the player follow vx? The game writes vx from another
// field each frame (penguin_debug 2026-12-19: vx set at the update's start did not hold), so log the floats in the
// player that equal vx or |vx| while Mario moves; the one that keeps matching is the speed to drive.
#define SC_LO 0x100
#define SC_HI 0x2600
static unsigned sc_same[(SC_HI - SC_LO) / 4], sc_abs[(SC_HI - SC_LO) / 4], sc_frames, sc_dumps;
__attribute__((unused)) static void pg_scan(uint64_t player, float vx) {
    if (!pg_log || fabsf(vx) < 0.3f) return;
    sc_frames++;
    for (int i = 0; i < (SC_HI - SC_LO) / 4; i++) {
        int off = SC_LO + 4 * i;
        if (off == PG_VX) continue;
        float f = pg_getf(player + off);
        if (fabsf(f - vx) < 1e-3f) sc_same[i]++;
        else if (fabsf(f - fabsf(vx)) < 1e-3f) sc_abs[i]++;
    }
    if (sc_frames % 300 == 0 && sc_dumps < 20) {
        sc_dumps++;
        PGLOG("[penguin] speed fields after %u moving frames:", sc_frames);
        for (int n = 0; n < 8; n++) {
            int best = -1; unsigned bv = 0;
            for (int i = 0; i < (SC_HI - SC_LO) / 4; i++) {
                unsigned v = sc_same[i] > sc_abs[i] ? sc_same[i] : sc_abs[i];
                if (v > bv) bv = v, best = i;
            }
            if (best < 0 || bv < sc_frames / 4) break;
            PGLOG(" +%#x(%s %u)", SC_LO + 4 * best, sc_same[best] > sc_abs[best] ? "=vx" : "=|vx|", bv);
            sc_same[best] |= 0x80000000u, sc_abs[best] |= 0x80000000u;  // (shown: out of the next rounds' picks)
        }
        for (int i = 0; i < (SC_HI - SC_LO) / 4; i++) sc_same[i] &= 0x7fffffffu, sc_abs[i] &= 0x7fffffffu;
        PGLOG("\n");
    }
}

static int pg_is_swim(uint32_t st) {
    return st == ST_SWIM || st == ST_CROUCH_SWIM || st == ST_CROUCH_SWIM_WALK || st == ST_FIRE_SWIM ||
           st == ST_CROUCH_SWIM_JUMP;
}

// The NSMB Wii style is on (the estilos mod keeps "<game pid> <variant>" in mods-code\\estilos_estado.txt)
#include <windows.h>
static int pg_wii(void) {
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
    return v;
}

// ---- flat hitbox helpers
static int hb_crouchy(uint32_t st) {  // (states whose own init sets the low hitbox bit: we must not clear it there)
    return st == ST_CROUCH || st == ST_CROUCH_JUMP || st == ST_CROUCH_JUMP_END || st == ST_CROUCH_SWIM ||
           st == ST_CROUCH_WALK || st == ST_CROUCH_SWIM_WALK || st == ST_CROUCH_SWIM_JUMP;
}
static int hb_ceiling(uint64_t player) { return (LD32(player + PG_CEIL_WORD) & PG_CEIL) != 0; }
static void hb_flat_on(PgPlayer *p, uint64_t player) {
    uint32_t s = LD32(player + PG_STATUS);
    if (!(s & PG_LOWBOX)) ST32(player + PG_STATUS, s | PG_LOWBOX);
    if (!p->flat) {
        p->flat = 1, p->flat_logged = 0, p->ceil_kept = 0;
        PGLOG("[penguin] slide hitbox low: +0x480 %#x -> %#x, terrain sensors %s (+0x49c %#x), ceiling %d\n", s,
              s | PG_LOWBOX, (LD32(player + PG_BGLOW_WORD) & PG_BGLOW) ? "low" : "STANDING",
              LD32(player + PG_BGLOW_WORD), hb_ceiling(player));
    }
}
static void hb_flat_off(PgPlayer *p, uint64_t player, const char *why, uint32_t next) {
    if (!p->flat) return;
    p->flat = 0;
    uint32_t s = LD32(player + PG_STATUS);
    if (hb_crouchy(next)) {  // (the next state keeps the low box by itself)
        PGLOG("[penguin] slide hitbox: %s -> state %u keeps the crouch box\n", why, next);
        return;
    }
    ST32(player + PG_STATUS, s & ~PG_LOWBOX);
    PGLOG("[penguin] slide hitbox normal again (%s, next state %u, ceiling %d)\n", why, next, hb_ceiling(player));
}

// One frame of one player, before the game's update. Exposed for the test harness.
void penguin_step(uint64_t player) {
    if (!pg_loaded || (pg_ticks++ % 64 == 0 && pg_mtime() != pg_ini_mtime)) pg_load();  // (settings changed: again)
    if (!pg_on || !player) return;
    uint64_t sp = LD64(PG_STYLE_PTR), info = sp ? LD64(sp + 0x30) : 0;
    if (!info) return;
    uint32_t style = LD32(info + 0x1c), form = LD32(player + PG_FORM), st = LD32(player + PG_STATE);
    int ground = LD32(player + PG_GROUND) & 1;
    float vx = pg_getf(player + PG_VX);
    PgPlayer *p = pg_slot(player);

    if (pg_debug && (st != p->last_state || form != p->last_form || style != p->last_style))
        PGLOG("[penguin] player %#llx style %u form %u state %u -> vx %.3f vy %.3f ground %d\n",
              (unsigned long long)player, style, form, st, vx, pg_getf(player + PG_VY), ground);

    // (the Penguin Suit: the Super Acorn's form, in the NSMB Wii style)
    int penguin = style == PG_STYLE_NSMBU && form == PG_FORM_FLYING && pg_wii();
    p->penguin = penguin;
    // ---- (v6, 2026-12-24) the endless fall: a log of every frame once Penguin Mario has been in the air 30 frames,
    // and a way out of Fall when Mario is already on the ground (Diego's v5 log: state 2, vy -0.5, ground 1, again
    // and again: standing on the floor, still in Fall, no landing)
    if (penguin) {
        int air = st == ST_FALL || st == ST_JUMP || st == ST_CROUCH_JUMP || (st >= 51 && st <= 53);
        p->air_frames = air ? p->air_frames + 1 : 0;
        if (p->air_frames > 30) {
            static unsigned nair;
            if (nair++ < 240)
                PGLOG("[penguin] air %d: state %u vx %.3f vy %.3f +0x2308 %02x +0x230c %02x +0x230a %02x +0x27e0 %u +0x480 %08x\n",
                      p->air_frames, st, vx, pg_getf(player + PG_VY), LD8(player + 0x2308), LD8(player + 0x230c),
                      LD8(player + 0x230a), LD32(player + 0x27e0), LD32(player + 0x480));
        }
        p->fall_ground = (st == ST_FALL && (LD8(player + 0x2308) & 1)) ? p->fall_ground + 1 : 0;
        if (pg_unstick && p->fall_ground >= 20 && p->unstick_n < 50) {
            // (the ground bits are the terrain's, rebuilt every frame: cleared, the next frame sets them again, and the
            // landing comes from that change, as after any fall)
            uint8_t g = LD8(player + 0x2308);
            *(volatile uint8_t *)(uintptr_t)(player + 0x2308) = (uint8_t)(g & ~3u);
            p->unstick_n++;
            p->fall_ground = 0;
            PGLOG("[penguin] stuck in Fall on the ground for 20 frames: ground bits %02x -> %02x (time %d)\n", g,
                  (unsigned)(g & ~3u), p->unstick_n);
        }
    } else
        p->air_frames = p->fall_ground = 0;
    if (!penguin) {
        p->sliding = 0;
        p->slide_jump = 0;
        p->slide_fall = 0;
        hb_flat_off(p, player, "no Penguin Suit", st);
    } else {
        if (st != ST_SLIP) p->slide_over = 0;  // (v8: only the crouch asked by Slip right after the slide's end)
        // ---- belly slide
        int crouch = st == ST_CROUCH || st == ST_CROUCH_WALK || (pg_slide_pose && st == ST_SLIP);
        if (pg_slide && crouch && ground) {
            if (!p->sliding) {
                float before = fabsf(vx) > fabsf(p->last_vx) ? vx : p->last_vx;  // (the crouch's first frame may brake)
                if (fabsf(before) >= SLIDE_START) {
                    p->sliding = before > 0 ? 1 : -1;
                    float f = fabsf(before) / HIGH_SPEED + 0.2f;
                    f = f > 1.0f ? 1.0f : f < 0.5f ? 0.5f : f;
                    p->target = fabsf(before) + f > SLIDE_MAX ? SLIDE_MAX : fabsf(before) + f;
                    p->slide_frames = 0;
                    PGLOG("[penguin] belly slide starts, dir %d (vx %.3f, target %.3f)\n", p->sliding, before, p->target);
                    vx = before;
                }
            }
            if (p->sliding) {
                if (fabsf(vx) < 0.05f && fabsf(p->last_vx) >= 0.5f) {  // (a wall stopped it)
                    PGLOG("[penguin] belly slide stopped by a wall\n");
                    p->sliding = 0;
                    p->slide_over = 1;
                } else if (++p->slide_frames > SLIDE_HOLD && (p->target -= SLIDE_FRICTION) < SLIDE_START &&
                           pg_slide_ceiling && pg_slide_hitbox && hb_ceiling(player)) {
                    // (as in the Wii: lying under a ceiling too low to stand up, it keeps sliding at the slowest speed)
                    p->target = SLIDE_START;
                    if (!p->ceil_kept++) PGLOG("[penguin] belly slide kept going: a low ceiling over Mario\n");
                    vx = SLIDE_START * (float)p->sliding;
                    pg_setf(player + PG_VX, vx);
                    pg_setf(player + PG_SPEED, vx);
                } else if (p->slide_frames > SLIDE_HOLD && p->target < SLIDE_START) {
                    // (2026-12-23: the slide on the belly is kept on flat ground (the game's own slope slide ended
                    // at once, Diego's log: Slip -> 18 the next frame); after SLIDE_HOLD frames it slows down and
                    // stops by itself, unless a jump or a wall ends it first)
                    PGLOG("[penguin] belly slide slowed down to a stop after %d frames\n", p->slide_frames);
                    p->sliding = 0;
                    p->slide_over = 1;
                } else {
                    float cur = fabsf(p->last_vx) > fabsf(vx) ? fabsf(p->last_vx) : fabsf(vx);  // (no braking)
                    cur = cur < p->target ? (cur + SLIDE_ACCEL > p->target ? p->target : cur + SLIDE_ACCEL) : p->target;
                    vx = cur * (float)p->sliding;
                    pg_setf(player + PG_VX, vx);
                    pg_setf(player + PG_SPEED, vx);
                }
            }
        } else if (p->sliding) {
            PGLOG("[penguin] belly slide ends (state %u, ground %d)\n", st, ground);
            p->sliding = 0;
        }
        // ---- flat hitbox: lying on the belly (cState_Slip) the box that touches enemies and items is the crouch one
        // (set every frame: the game copies the bit to the hitbox component in this same update)
        if (pg_slide_hitbox && (st == ST_SLIP || (p->slide_fall && st == ST_FALL))) hb_flat_on(p, player);
        else if (p->flat) hb_flat_off(p, player, "the slide state is over", st);  // (a change our hook did not see)
        // ---- (v5) a jump out of the belly slide: the crouch jump (low box, crouched) keeps the slide's speed, as in
        // the Wii; on landing with down held the game asks for a crouch, which becomes the belly slide again
        if (p->slide_jump) {
            if (st != ST_CROUCH_JUMP && st != ST_CROUCH_JUMP_END) {
                PGLOG("[penguin] slide jump ends (state %u, ground %d, vx %.3f)\n", st, ground, vx);
                p->slide_jump = 0;
            } else if (fabsf(vx) < 0.05f && fabsf(p->last_vx) >= 0.5f) {
                PGLOG("[penguin] slide jump stopped by a wall\n");
                p->slide_jump = 0;
            } else {
                vx = p->jump_speed * (float)p->slide_jump;
                pg_setf(player + PG_VX, vx);
                pg_setf(player + PG_SPEED, vx);
            }
        }
        // ---- (v7) off a ledge out of the belly slide: Fall keeps the slide's speed and (by the animation hook) its
        // pose, the low box set above; on landing fast it slides on (pg_change_state)
        if (p->slide_fall) {
            if (st != ST_FALL) {
                PGLOG("[penguin] slide fall ends (state %u, ground %d, vx %.3f)\n", st, ground, vx);
                p->slide_fall = 0;
            } else if (fabsf(vx) < 0.05f && fabsf(p->last_vx) >= 0.5f) {
                PGLOG("[penguin] slide fall stopped by a wall\n");
                p->slide_fall = 0;
            } else {
                vx = p->jump_speed * (float)p->slide_fall;
                pg_setf(player + PG_VX, vx);
                pg_setf(player + PG_SPEED, vx);
            }
        }
        // ---- fast swimming
        if (pg_swim && pg_is_swim(st) && fabsf(vx) > 0.3f && fabsf(vx) < SWIM_MAX) {
            float nv = vx * SWIM_GAIN;
            if (fabsf(nv) > SWIM_MAX) nv = nv > 0 ? SWIM_MAX : -SWIM_MAX;
            pg_setf(player + PG_VX, nv);
            pg_setf(player + PG_SPEED, nv);
            vx = nv;
        }
    }
    p->last_state = st, p->last_form = form, p->last_style = style, p->last_vx = vx;
}

// ---- the Super Acorn's own moves are not the Penguin Suit's: the game's state changes into them are skipped
// (main+0x8b9320 changeState(machine x0, state w1); the player's machine is player+0x3f0; states by
// main+0x15e1358's names: 51 cState_Flying (the spin boost), 52 cState_FlyingSlowFall (gliding),
// 53 cState_FlyingWallStick)
#define CHANGE_STATE 0x70008b9320ull
// (v5, 2026-12-24) the Super Acorn's glide check, main+0x15c2f60(player): called by the air states' updates (Fall,
// Jump...: main+0x15a1f9c, 0x15c9230, 0x15ca17c, 0x15dfbc0, 0x15f9e18); for form 13 falling (vy < 0, off the ground)
// it asks for state 52 (cState_FlyingSlowFall) through the player's changeState wrapper main+0x15e3fb0 and returns 1,
// and the caller then stops its own update for that frame. Off a ledge without a jump ([+0x2718] == 0 and the byte
// +0x2924 == 0) it asks every frame with no button at all. pg_change_state dropped that request (Mario already
// falling), so the Fall state's update was cut short every frame: no gravity, no movement, Mario hung in the air
// for good (Diego 2026-12-24 15:48: "la caida infinita cuando mario cae sin saltar mientras se desliza"; his log:
// state 2, vy -0.160, then only "the acorn's state 52 -> dropped"). Now, for the Penguin Suit, the check is not run
// (result 0: nothing changed), except its first part, which asks for state 0x8d on its own conditions (kept as is).
#define GLIDE_CHECK 0x70015c2f60ull
// (v8, 2026-12-24) the Super Acorn's wall cling, main+0x15c3940(player, side): asked by the player's wall check
// main+0x15e6ce0 (reached through the vtable from the air states). For form 13 touching a wall in the air the check
// asks the player's changeState wrapper main+0x15e3fb0 for state 53 (cState_FlyingWallStick) and returns 1, so the
// air state stops its update. The wrapper resets part of the player (+0x27c, +0x2478, +0x27c0...) BEFORE
// changeState: when pg_change_state then dropped 53 (Mario already in Fall), Mario was left half reset in Fall and
// never landed (Diego 2026-12-24 19:30, his log: "change 2 -> 53 SKIPPED", vx 3.0 -> 0.08, then "stuck in Fall on
// the ground" for good, +0x2308 = 07). For the Penguin Suit this check answers 0 (no cling), so the wall check
// returns 0 without asking anything and Fall/the jump go on (and land) as for a form without the cling.
#define WALLCLING_CHECK 0x70015c3940ull
// (v5) the acorn item plays its model's "wait" animation (main+0x1355cf0, slot 0x600 of ItemMusasabi's vtable; the
// mushroom's is main+0x1354a80): the NSMBU acorn's idle spin. The Penguin Suit stands still, as in the Wii.
#define ITEM_WAIT_ANIM 0x7001355cf0ull
#define PLAY_ANIM 0x700155e6e0ull  // (v7) playAnim(animCtrl, name, blend), see play_anim
#define SLIP_NAME 0x70023101c1ull  // (v7) "slip"
// (2026-12-24 perf) the collision register main+0xe288d0 (every actor's hitboxes, every frame) is hooked only with
// penguin_slide_hitbox=2, the one setting that uses it: with 1 the hook only cost time on every enemy's boxes.
static int pg_ini_int(const char *key, int def) {
    FILE *f = fopen(pg_ini(), "r");
    if (!f) return def;
    char line[512]; size_t n = strlen(key); int v = def;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, key, n) && line[n] == '=') v = atoi(line + n + 1);
    fclose(f);
    return v;
}
PG_EXPORT int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    const uint64_t H[] = {CHANGE_STATE, GLIDE_CHECK, ITEM_WAIT_ANIM, PLAY_ANIM, WALLCLING_CHECK, CC_REGISTER};
    int count = pg_ini_int("penguin_slide_hitbox", 1) >= 2 ? 6 : 5;
    for (; n < count && n < max; n++) out[n] = H[n];
    return n;
}
// ---- (2026-12-24 perf) calls per second of each hook, every 10 s in mods-code\\perf.log (Diego: red Koopas, 35 fps)
static volatile LONG64 perf_n[6];
static ULONGLONG perf_t0;
static void perf_tick(void) {
    ULONGLONG now = GetTickCount64();
    if (!perf_t0) { perf_t0 = now; return; }
    if (now - perf_t0 < 10000) return;
    double s = (now - perf_t0) / 1000.0;
    FILE *f = fopen("mods-code\\perf.log", "a");
    if (f) {
        fprintf(f, "[penguin] calls/s: changeState %.0f  glide %.0f  item_wait %.0f  cc_register %.0f  play_anim %.0f  wallcling %.0f\n",
                perf_n[0] / s, perf_n[1] / s, perf_n[2] / s, perf_n[3] / s, perf_n[4] / s, perf_n[5] / s);
        fclose(f);
    }
    for (int i = 0; i < 6; i++) perf_n[i] = 0;
    perf_t0 = now;
}
// ---- (2026-12-22, finding the items' states) every actor's state machine goes through this changeState: the first
// time a state table is seen, its state names go to mods-code\estados.log, and each table's first transitions with
// the machine's address. (The table: machine+0x30, 0x40 bytes a state; a name pointer somewhere in the entry.)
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
static int st_readable(uint64_t a, size_t n) {
    if (a < 0x7000000000ull || a + n > 0x7800000000ull) return 0;
    return vq_cached(a, n);
}
static const char *st_name(uint64_t e, int *off) {
    for (int k = 0; k < 8; k++) {
        if (*off >= 0 && k != *off) continue;
        uint64_t q = *(const uint64_t *)(uintptr_t)(e + 8 * k);
        if (st_readable(q, 8) && !memcmp((const void *)(uintptr_t)q, "cState_", 7)) { *off = k; return (const char *)(uintptr_t)q; }
    }
    return NULL;
}
static FILE *st_log;
static struct { uint64_t tbl; int off, n; } st_seen[1024];
static int st_nseen;
static void st_note(uint64_t mach, uint32_t to) {
    if (!st_readable(mach, 0x40)) return;
    uint64_t tbl = *(const uint64_t *)(uintptr_t)(mach + 0x30);
    uint32_t cur = *(const uint32_t *)(uintptr_t)(mach + 8);
    int i;
    for (i = 0; i < st_nseen; i++) if (st_seen[i].tbl == tbl) break;
    if (i == st_nseen) {
        if (st_nseen >= 1024 || !st_readable(tbl, 0x40)) return;
        st_seen[st_nseen].tbl = tbl, st_seen[st_nseen].off = -1, st_seen[st_nseen].n = 0, st_nseen++;
        if (!st_log) st_log = fopen("mods-code\\estados.log", "a");
        if (!st_log) return;
        fprintf(st_log, "table %#llx (machine %#llx):", (unsigned long long)tbl, (unsigned long long)mach);
        for (int k = 0; k < 96 && st_readable(tbl + 0x40ull * k, 0x40); k++) {
            const char *nm = st_name(tbl + 0x40ull * k, &st_seen[i].off);
            if (!nm) break;
            fprintf(st_log, " %d=%s", k, nm + 7);
        }
        fprintf(st_log, "\n"); fflush(st_log);
    }
    if (st_log && st_seen[i].n < 12) {
        st_seen[i].n++;
        fprintf(st_log, "  %#llx: %d -> %u\n", (unsigned long long)mach, (int)cur, to); fflush(st_log);
    }
}

// (2026-12-23, to find the Penguin Suit item's machine: every machine that asks for state 1..3 (the items' Fall,
// Move, Wait), once per state table, with the qwords before it (the owner's vtable is among them). Off with
// penguin_item_log=0; it writes penguin_items.log.)
static int pg_item_log = 0;
static void item_note(uint64_t mach, uint32_t to) {
    static FILE *f; static uint64_t seen[64]; static int ns;
    if (!pg_item_log || to < 1 || to > 3 || !st_readable(mach - 0x400, 0x440)) return;
    uint64_t tbl = LD64(mach + 0x30);
    for (int i = 0; i < ns; i++) if (seen[i] == (tbl ^ to)) return;
    if (ns >= 64) return;
    seen[ns++] = tbl ^ to;
    if (!f) f = fopen("penguin_items.log", "a");
    if (!f) return;
    fprintf(f, "mach %#llx table %#llx cur %u -> %u\n", (unsigned long long)mach, (unsigned long long)tbl, LD32(mach + 8), to);
    for (int k = 1; k <= 0x80; k++) {
        uint64_t v = LD64(mach - 8ull * k);
        if (v >> 32 == 0x71 || v >> 32 == 0x72) fprintf(f, "  -%#x: %#llx\n", 8 * k, (unsigned long long)v);
    }
    fflush(f);
}

// (2026-12-24) The Penguin Suit item stays where it lands, like the Wii's, instead of walking off like the
// mushroom. Items share one actor class layout; only the vtable tells them apart (static analysis of main):
//   - ItemMusasabi (the Super Acorn's item, the Penguin Suit in the Wii style): vtable main+0x292baa8
//     (constructor at main+0x1355910; its getName returns "ItemMusasabi"); the mushroom's (ItemKinoko) is
//     main+0x292a5c0. Both store item kind 5 at +0x2b8, so the kind byte does not tell them apart.
//   - The item's state component: machine at comp+0x20, its state table inline (machine+0x30 points to
//     machine+0x50), the owner actor at comp+8 = machine-0x18 (the states are registered at main+0x133e820:
//     0 None, 1 Fall, 2 Move, 3 Wait, 4 EatOut, 5 DeleteWait, 6 DeleteSmoke, 7 LavaIn).
//   - Wait (main+0x133e1f0) zeroes the actor's speed (+0x274) on the ground and keeps it pressed down (vy -1):
//     so every request for Move on this item becomes Wait.
#define ITEM_ACORN_VTABLE 0x700292baa8ull
#define ITEM_ST_MOVE 2
#define ITEM_ST_WAIT 3
static int still_item(uint64_t mach, uint64_t *to) {
    if (!pg_still_item || *to != ITEM_ST_MOVE || !st_readable(mach - 0x20, 0x80)) return 0;
    if (LD64(mach + 0x30) != mach + 0x50) return 0;  // (not an item's state component)
    uint64_t owner = LD64(mach - 0x18);
    if (!st_readable(owner, 0x2c0) || LD64(owner) != ITEM_ACORN_VTABLE) return 0;
    uint64_t sp = LD64(PG_STYLE_PTR), info = sp && st_readable(sp + 0x30, 8) ? LD64(sp + 0x30) : 0;
    if (!info || LD32(info + 0x1c) != PG_STYLE_NSMBU || !pg_wii()) return 0;
    *to = ITEM_ST_WAIT;
    static uint64_t seen[16]; static int ns;
    int known = 0;
    for (int i = 0; i < ns; i++) known |= seen[i] == owner;
    if (!known && ns < 16) {
        seen[ns++] = owner;
        PGLOG("[penguin] Penguin Suit item %#llx (vtable %#llx, kind %u): Move -> Wait, it stays put\n",
              (unsigned long long)owner, (unsigned long long)LD64(owner), (unsigned)*(volatile uint8_t *)(uintptr_t)(owner + 0x2b8));
    }
    return 1;
}
// ---- penguin_slide_hitbox=2: lower than the crouch box. main+0x1579010 writes the boxes (comp+0x70, comp+0x238)
// and hands each hitbox object to main+0xe288d0 right after; here, before that call, the box's height is scaled
// by FLAT_SCALE with its bottom kept (the game rebuilds it from its tables every frame, so nothing builds up).
static int hb_cc_register(uint64_t cc) {
    if (pg_slide_hitbox < 2) return 0;
    for (int i = 0; i < 4; i++) {
        PgPlayer *p = &pg_p[i];
        if (!p->player || !p->flat) continue;
        int which = cc == p->player + PG_CC_A ? 0 : cc == p->player + PG_CC_B ? 1 : -1;
        if (which < 0) continue;
        float oy = pg_getf(cc + 0x64), hh = pg_getf(cc + 0x6c);
        if (!(hh > 2.0f && hh < 40.0f)) return 0;  // (not a box as expected: left alone)
        float bottom = oy - hh, nh = hh * FLAT_SCALE;
        pg_setf(cc + 0x64, bottom + nh);
        pg_setf(cc + 0x6c, nh);
        if (p->flat_logged < 2) {
            p->flat_logged++;
            PGLOG("[penguin] slide hitbox %c flatter: centre y %.1f half %.1f -> %.1f %.1f (half width %.1f)\n",
                  which ? 'B' : 'A', oy, hh, bottom + nh, nh, pg_getf(cc + 0x68));
        }
        return 0;
    }
    return 0;
}

// ---- under a ceiling too low to stand up, a slide that ends does not stand Mario up: the game's requests for a
// standing state from cState_Slip become the crouch (which stays low by itself while the ceiling is there), and a
// jump the crouch jump. Damage, death, pipes, doors and the rest pass untouched.
static void hb_ceiling_redirect(uint64_t player, uint64_t *x) {
    if (!pg_slide_hitbox || !pg_slide_ceiling) return;
    PgPlayer *p = NULL;
    for (int i = 0; i < 4; i++) if (pg_p[i].player == player) p = &pg_p[i];
    if (!p || !p->penguin || LD32(player + PG_STATE) != ST_SLIP || !(LD32(player + PG_GROUND) & 1) || !hb_ceiling(player))
        return;
    uint32_t to = (uint32_t)x[1], nt = to;
    if (to == ST_WALK || to == ST_LANDING || to == ST_CROUCH_END || to == ST_SLIP_END) nt = ST_CROUCH;
    else if (to == ST_JUMP) nt = ST_CROUCH_JUMP;
    if (nt == to) return;
    static unsigned n;
    if (n++ < 30) PGLOG("[penguin] low ceiling: slip -> %u becomes %u (Mario doesn't fit standing)\n", to, nt);
    x[1] = nt;
}

#define LD8(a) (*(volatile uint8_t *)(uintptr_t)(a))
static int glide_check(uint64_t *x) {
    if (!pg_no_glide) return 0;
    uint64_t player = x[0];
    PgPlayer *p = NULL;
    for (int i = 0; i < 4; i++) if (pg_p[i].player && pg_p[i].player == player) p = &pg_p[i];
    if (!p || !p->penguin) return 0;
    // (the function's first part, main+0x15c2f70..0x15c2fe4: state 0x8d on these conditions; left to the game)
    uint64_t in = LD64(player + 0x550);
    if (LD32(player + 0x4bc) == 4 && !(LD8(player + PG_GROUND) & 1) && st_readable(in, 0x20) && LD8(in + 0x17) &&
        !(LD8(player + 0x487) & 0x10) && (pg_getf(player + PG_VY) < -0.5f || (LD8(player + PG_CEIL_WORD) & 1)) &&
        LD32(player + 0x294c) && !LD32(player + 0x2950) && !(LD8(player + PG_CEIL_WORD) & PG_CEIL))
        return 0;
    static unsigned n;
    if (n++ < 10) PGLOG("[penguin] the acorn's glide check skipped (state %u, vy %.3f, ground %d): falls normally\n",
                        LD32(player + PG_STATE), pg_getf(player + PG_VY), LD32(player + PG_GROUND) & 1);
    x[0] = 0;
    return 1;
}
// (v9, 2026-12-24) the player's wall check main+0x15e6ce0: after its common tests (a wall on that side, falling,
// vy < 0...) it asks, for every form but 13, for cState_WallSlide (23) at once (main+0x15e6e80: mov w1,#0x17); only
// the acorn (form 13, at main+0x15e6e18) goes through main+0x15c3940 (its own extra tests) to cState_FlyingWallStick
// (53, main+0x15e6e40). Both go through the same wrapper main+0x15e3fb0 (it only looks at the state for 5), so for
// the Penguin Suit the acorn's extra tests are answered "yes" when called from there (LR main+0x15e6e3c) and the 53
// that follows becomes 23 in pg_change_state: exactly the plain player's path, with its wall jump (24) from there,
// as every form has in NSMB Wii. The other caller (main+0x15c3cc0, whose acorn branch itself asks for 23) runs as is.
#define WALLCHECK_LR 0x70015e6e3cull
static int wallcling_check(uint64_t *x) {
    if (!pg_no_wallcling && !pg_wallslide) return 0;
    uint64_t player = x[0];
    PgPlayer *p = NULL;
    for (int i = 0; i < 4; i++) if (pg_p[i].player && pg_p[i].player == player) p = &pg_p[i];
    if (!p || !p->penguin) return 0;
    if (pg_wallslide) {
        if (x[30] != WALLCHECK_LR) return 0;  // (the other caller: the game's own acorn code, untouched)
        static unsigned nw;
        if (nw++ < 20) PGLOG("[penguin] wall check: the plain wall slide (state %u, vx %.3f, vy %.3f)\n",
                             LD32(player + PG_STATE), pg_getf(player + PG_VX), pg_getf(player + PG_VY));
        x[0] = 1;
        return 1;
    }
    static unsigned n;
    if (n++ < 10) PGLOG("[penguin] the acorn's wall cling skipped (state %u, vx %.3f, wall bits %02x): no state 53\n",
                        LD32(player + PG_STATE), pg_getf(player + PG_VX), LD8(player + 0x230a));
    x[0] = 0;
    return 1;
}
static int item_wait_anim(uint64_t *x) {
    if (pg_item_spin || !st_readable(x[0], 0x40) || LD64(x[0]) != ITEM_ACORN_VTABLE) return 0;
    uint64_t sp = LD64(PG_STYLE_PTR), info = sp && st_readable(sp + 0x30, 8) ? LD64(sp + 0x30) : 0;
    if (!info || LD32(info + 0x1c) != PG_STYLE_NSMBU || !pg_wii()) return 0;
    static uint64_t seen[16]; static int ns;
    int known = 0;
    for (int i = 0; i < ns; i++) known |= seen[i] == x[0];
    if (!known && ns < 16) {
        seen[ns++] = x[0];
        PGLOG("[penguin] Penguin Suit item %#llx: the acorn's spinning 'wait' animation not played\n", (unsigned long long)x[0]);
    }
    return 1;
}

// ---- (v7, 2026-12-24) the slide's pose in the air. main+0x155e6e0 playAnim(animCtrl x0, const char *name x1,
// float blend s0): the player's animations by name (218 callers; animCtrl = [player+0x4d0]). cState_Slip's init
// (main+0x15ddfd0) asks for "slip" (string main+0x23101c1), which the acorn form plays as M_slip (the Wii's P_slip
// pose). While Penguin Mario is in a jump (crouch jump, 7) or a fall (2) that came out of the belly slide, any other
// animation asked for is played as "slip": he stays lying on his belly in the air, as in NSMB Wii (Diego
// 2026-12-24 19:05). Only the name changes: the states, their physics and the landing run as they are.
static int play_anim(uint64_t *x) {
    if (!pg_slide_air_pose || !pg_on) return 0;
    uint64_t ctrl = x[0], name = x[1];
    if (!ctrl) return 0;
    for (int i = 0; i < 4; i++) {
        PgPlayer *p = &pg_p[i];
        if (!p->player || !p->penguin || (!p->slide_jump && !p->slide_fall)) continue;
        if (LD64(p->player + 0x4d0) != ctrl) continue;
        uint32_t st = LD32(p->player + PG_STATE);
        if (st != ST_CROUCH_JUMP && st != ST_CROUCH_JUMP_END && st != ST_FALL && st != ST_JUMP) return 0;
        if (memcmp((const void *)(uintptr_t)SLIP_NAME, "slip", 5)) return 0;  // (not this version's string)
        if (name == SLIP_NAME) return 0;
        char nm[24] = "?";
        if (name >= 0x7000000000ull && name < 0x7400000000ull)
            for (int k = 0; k < 23; k++) { char c = *(volatile char *)(uintptr_t)(name + k); nm[k] = c; nm[k + 1] = 0; if (!c) break; }
        if (!strcmp(nm, "slip")) return 0;
        x[1] = SLIP_NAME;
        if (p->anim_n++ < 8) PGLOG("[penguin] slide pose kept in the air: '%s' -> 'slip' (state %u)\n", nm, st);
        return 0;
    }
    return 0;
}

static int pg_change_state(uint64_t *x);
PG_EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    perf_n[addr == CHANGE_STATE ? 0 : addr == GLIDE_CHECK ? 1 : addr == ITEM_WAIT_ANIM ? 2 : addr == PLAY_ANIM ? 4 :
           addr == WALLCLING_CHECK ? 5 : 3]++;
    if (addr == PLAY_ANIM) return play_anim(x);
    if (addr == WALLCLING_CHECK) return wallcling_check(x);
    if (addr == CC_REGISTER) return hb_cc_register(x[0]);
    if (addr == GLIDE_CHECK) return glide_check(x);
    if (addr == ITEM_WAIT_ANIM) return item_wait_anim(x);
    if (addr != CHANGE_STATE) return 0;
    uint64_t player = x[0] - 0x3f0;
    PgPlayer *p = NULL;
    for (int i = 0; i < 4; i++) if (pg_p[i].player && pg_p[i].player == player) p = &pg_p[i];
    if (p) hb_ceiling_redirect(player, x);
    uint32_t asked = (uint32_t)x[1];
    int skip = pg_change_state(x);
    if (p && p->penguin) {  // (v6: every request for Penguin Mario, what was asked and what was done)
        static unsigned nreq;
        if (nreq++ < 300)
            PGLOG("[penguin] change %u -> %u%s%s (vy %.3f, ground bits %02x)\n", LD32(player + PG_STATE), asked,
                  skip ? " SKIPPED" : "", (!skip && (uint32_t)x[1] != asked) ? " (redirected)" : "",
                  pg_getf(player + PG_VY), LD8(player + 0x2308));
    }
    // (leaving the slide: back to the normal box before the next state's init runs; a crouch sets it again itself)
    if (p && p->flat && !skip && (uint32_t)x[1] != ST_SLIP) hb_flat_off(p, player, "state change", (uint32_t)x[1]);
    return skip;
}

static int pg_change_state(uint64_t *x) {
    if (0) st_note(x[0], (uint32_t)x[1]);  // (off: the entries hold no name pointers, 2026-12-22)
    item_note(x[0], (uint32_t)x[1]);
    still_item(x[0], &x[1]);
    uint64_t player = x[0] - 0x3f0;
    uint32_t to = (uint32_t)x[1];
    // ---- (v5) a jump out of the belly slide: as in the Wii Mario stays low (the box that touches enemies stays the
    // crouch one): the game's crouch jump instead of the plain jump, its speed kept by penguin_step until it lands
    if (pg_slide_jump && to == ST_JUMP && LD32(player + PG_STATE) == ST_SLIP)
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin) {
                float vx = pg_getf(player + PG_VX), lv = pg_p[i].last_vx;
                float sp = fabsf(vx) > fabsf(lv) ? fabsf(vx) : fabsf(lv);
                if (sp < SLIDE_START) break;
                pg_p[i].slide_jump = (fabsf(vx) > 0.01f ? vx : lv) > 0 ? 1 : -1;
                pg_p[i].jump_speed = sp > SLIDE_MAX ? SLIDE_MAX : sp;
                PGLOG("[penguin] jump out of the belly slide: crouch jump (state 7), speed %.3f dir %d\n",
                      pg_p[i].jump_speed, pg_p[i].slide_jump);
                x[1] = ST_CROUCH_JUMP;
                to = ST_CROUCH_JUMP;
                break;
            }
    // ---- (v7) off a ledge out of the belly slide (Slip -> Fall): the slide's speed, pose and low box kept in the air
    if (to == ST_FALL && LD32(player + PG_STATE) == ST_SLIP)
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin) {  // (not .sliding: the frame Mario leaves the ground,
                // penguin_step already ended it, before the game asks for Fall; at speed in Slip it is our slide)
                float vx = pg_getf(player + PG_VX), lv = pg_p[i].last_vx;
                float sp = fabsf(vx) > fabsf(lv) ? fabsf(vx) : fabsf(lv);
                if (sp < SLIDE_START) break;
                pg_p[i].slide_fall = (fabsf(vx) > 0.01f ? vx : lv) > 0 ? 1 : -1;
                pg_p[i].jump_speed = sp > SLIDE_MAX ? SLIDE_MAX : sp;
                pg_p[i].anim_n = 0;
                PGLOG("[penguin] off a ledge out of the belly slide: fall, speed %.3f dir %d\n", pg_p[i].jump_speed,
                      pg_p[i].slide_fall);
                break;
            }
    if (to == ST_CROUCH_JUMP && LD32(player + PG_STATE) == ST_SLIP)
        for (int i = 0; i < 4; i++) if (pg_p[i].player == player) pg_p[i].anim_n = 0;
    // ---- (v7) landing out of a slide jump/fall, still fast and on the ground: the belly slide goes on (Slip) instead
    // of the landing (as in the Wii); slow, or not on the ground yet, the game's own landing
    if (pg_slide_air_pose && (to == ST_LANDING || to == ST_CROUCH_JUMP_END || to == ST_WALK || to == ST_CROUCH ||
                              to == ST_CROUCH_WALK))
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin && (pg_p[i].slide_jump || pg_p[i].slide_fall)) {
                uint32_t cur = LD32(player + PG_STATE);
                if (cur != ST_FALL && cur != ST_CROUCH_JUMP && cur != ST_CROUCH_JUMP_END) break;
                if (!(LD32(player + PG_GROUND) & 1)) break;
                float vx = pg_getf(player + PG_VX);
                if (fabsf(vx) < SLIDE_START) break;
                static unsigned n;
                if (n++ < 30) PGLOG("[penguin] landing at vx %.2f (state %u, asked %u): the belly slide goes on\n", vx, cur, to);
                pg_p[i].slide_jump = pg_p[i].slide_fall = 0;
                pg_p[i].sliding = 0;  // (penguin_step starts it again from this speed)
                x[1] = ST_SLIP;
                return 0;
            }
    // ---- (v8) the belly slide is over (a wall stopped it, or it slowed down to a stop): in the Wii Mario gets up;
    // the game's Slip asks for a crouch (5) or the slide's end, which become standing (1, the walk/wait state) unless
    // a low ceiling keeps him down (+0x230c bit 7) or he is off the ground. Down still held crouches again by itself.
    if (pg_stand_after && (to == ST_CROUCH || to == ST_CROUCH_WALK) && LD32(player + PG_STATE) == ST_SLIP)
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin && !pg_p[i].sliding && pg_p[i].slide_over) {
                if (!(LD8(player + PG_GROUND) & 1) || (LD8(player + PG_CEIL_WORD) & PG_CEIL)) break;
                pg_p[i].slide_over = 0;
                static unsigned n;
                if (n++ < 30) PGLOG("[penguin] the belly slide is over: Mario stands up (asked %u -> 1)\n", to);
                x[1] = ST_WALK;
                return 0;
            }
    // ---- (2026-12-22) the belly slide lying down: a crouch at running speed becomes the game's slide on the belly/
    // back (cState_Slip, the slope slide), held on flat ground by penguin_step; a crouch asked for during it (the
    // slide's own end on flat ground) keeps it sliding. Off with penguin_slide_pose=0.
    if (pg_slide_pose && (to == ST_CROUCH || to == ST_CROUCH_WALK))
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin && (LD32(player + PG_GROUND) & 1)) {
                float vx = pg_getf(player + PG_VX);
                uint32_t cur = LD32(player + PG_STATE);
                if (fabsf(vx) >= SLIDE_START || (cur == ST_SLIP && pg_p[i].sliding)) {
                    static unsigned n;
                    if (n++ < 30) PGLOG("[penguin] crouch at vx %.2f (state %u): belly slide (slip)\n", vx, cur);
                    if (cur == ST_SLIP) return 1;  // (already sliding: stays)
                    x[1] = ST_SLIP;
                    return 0;
                }
            }
    // (the slope slide's end on flat ground, asked for every time it starts there: dropped while the belly slide
    // lasts, so Mario stays lying on his belly)
    if (pg_slide_pose && to == ST_SLIP_END)
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin && pg_p[i].sliding && LD32(player + PG_STATE) == ST_SLIP) {
                static unsigned n;
                if (n++ < 20) PGLOG("[penguin] the slide's end dropped: still sliding\n");
                return 1;
            }
    // (v9) the acorn's wall cling asked through the wall check becomes the plain player's wall slide (see wallcling_check)
    if (pg_wallslide && to == 53)
        for (int i = 0; i < 4; i++)
            if (pg_p[i].player == player && pg_p[i].penguin) {
                static unsigned n;
                if (n++ < 40) PGLOG("[penguin] the acorn's wall cling (53) -> wall slide (23) (state %u, vy %.3f)\n",
                                    LD32(player + PG_STATE), pg_getf(player + PG_VY));
                pg_p[i].slide_jump = pg_p[i].slide_fall = 0;
                x[1] = ST_WALL_SLIDE;
                return 0;
            }
    if (to < 51 || to > 53) return 0;
    for (int i = 0; i < 4; i++)
        if (pg_p[i].player == player && pg_p[i].penguin) {
            // (skipping the change left Mario half in the acorn's state: falling pose for good, 2026-12-20. Now a
            // real change, ALWAYS: the player's wrapper main+0x15e3fb0 has already reset part of Mario before
            // changeState, so a dropped request left him half reset in Fall, never landing (v8, Diego 19:30). On the
            // ground it becomes the landing, in the air plain falling (Fall again if he already falls: its init
            // sets him up again))
            uint32_t cur = LD32(player + PG_STATE);
            int on_ground = LD8(player + PG_GROUND) & 1;
            static unsigned n;
            if (n++ < 50) PGLOG("[penguin] the acorn's state %u -> %s (state %u)\n", to, on_ground ? "landing" : "fall", cur);
            x[1] = on_ground ? ST_LANDING : ST_FALL;
            return 0;
        }
    return 0;
}

// ---- the mod host's entry points
PG_EXPORT void mod_init(void) { pg_loaded = 0; memset(pg_p, 0, sizeof pg_p); }
PG_EXPORT void mod_player_frame(uint64_t player) { perf_tick(); penguin_step(player); }
