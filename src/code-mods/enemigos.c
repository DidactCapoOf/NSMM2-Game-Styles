// NSMB Wii enemy behaviour on SMM2 host enemies (notas/enemigos_nuevos.md section 7) for SMM2 v3.0.3 under
// SMM2Recomp: a code mod for the mod host. Build:
//   python3 -m ziglang cc -target x86_64-windows-gnu -O2 -shared -o enemigos.dll enemigos.c
// and put enemigos.dll in <data>\mods-code\. Independent of the other mods; only active with the NSMB Wii style
// (mods-code\estilos_estado.txt = "<pid> 1"); in every other style the hosts behave as in SMM2.
//
// What was found in the binary (main+offset; details in the notes):
//   actor:  +0x40 kind, +0x58 course flags (bit 2 variant, bits 13-14 == 2 wings), +0x230 x/y/z, +0x240 vy,
//           +0x26c facing (0 right, 1 left), +0x274 speed, +0x278 target speed, +0x27c terminal vy, +0x280 gravity,
//           +0x284 acceleration, +0x400 actor state, +0x524.. state flags, +0x658 contact bits (0 ground, 12 left
//           wall, 13 right wall)
//   a behaviour component: +0 vtable, +8 actor, +0x10 view, +0x20 state machine (+0x28 state)
//   0x8b9320 changeState(machine, state)      0x11da000 play animation(view, index, 0, 0; s0 = 0)
//   0x128f790 reaction(actor, code, damage type, attacker): returns the code the actor reacts with (8/9 = none)
//   0x123aca0 applies an accepted hit (mgr -> actor, code, event {+8 attacker, +0x10 type}): the death
//
// 1. Broozer on the Rocky Wrench (class "Poo", component vtable main+0x29037e8): every state but BcFall (1),
//    Tornado (14) and None is turned into BcFall, whose per-frame function (0x1221900) is replaced by ours: he runs
//    at Mario with little grip, runs off ledges, needs 3 stomps. He never hides or throws.
// 2. Cooligan on the blue Spike Top without wings (class "Togemet", vtable 0x2911ee0): slides on the floor only: walls
//    turn him round, he keeps sliding over ledges and falls, he can be stomped (2 stomps; slower after the first).
// 3. Walking Piranha Plant on the Goombrat (kinds 0x65/0x66): a stomp hurts Mario.
// 4. Crowber on the winged Rocky Wrench: hovers and swoops at Mario in an arc. EXPERIMENTAL, off by default.
//
// Settings in smm2mods.ini (read again when it changes):
//   enem=1                    everything below (0 = SMM2's behaviour)
//   enem_broozer=1            enem_broozer_vel=1.5 (px/frame)  enem_broozer_agarre=0.05 (px/frame gained per frame)
//   enem_broozer_vista=160    distance (px) at which he sees Mario     enem_broozer_golpes=3 (stomps)
//   enem_cooligan=1           enem_cooligan_vel=1.5   enem_cooligan_golpes=2 (stomps; 0 = cannot be stomped, spiky)
//   enem_piranha=1            the walking Piranha Plant cannot be stomped
//   enem_crowber=0            enem_crowber_altura=48 (px above where it was placed)
//   enem_anim=1               lets the Broozer switch between walking and running (calls the game's play animation)
//   enem_debug=1              mods-code\enemigos.log (300 lines at most)
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#define EXPORT __declspec(dllexport)
#else  // (the tests, notas/xscripts: the same code over a mapped copy of main)
#include <unistd.h>
#define EXPORT __attribute__((visibility("default")))
typedef unsigned long long ULONGLONG;
extern int test_wii; extern ULONGLONG test_ms; extern void *test_call;
#define GetTickCount64() test_ms
#endif

#define M 0x7000000000ull
#define LD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define LD64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define LD8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define ST32(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))
#define ST8(a, v) (*(volatile uint8_t *)(uintptr_t)(a) = (uint8_t)(v))
#define F(a) (*(volatile float *)(uintptr_t)(a))

#define CHANGE_STATE (M + 0x8b9320)
#define PLAY_ANIM (M + 0x11da000)
#define REACTION (M + 0x128f790)
#define APPLY_HIT (M + 0x123aca0)
#define PLAYERS (M + 0x2c19290)  // -> manager; the players at +0x28 + 8 * i

#define POO_VT (M + 0x29037e8)       // component
#define POO_ACTOR_VT (M + 0x2903aa8)
#define POO_STATES 15
#define POO_FALL_EXEC (M + 0x1221900)
#define POO_SETUP (M + 0x1220ca0)
#define POO_LR_SETUP (M + 0x1221174)     // changeState asked by the component's set-up (which snaps the actor to the
                                         // tile when it is solid; +0x68..0x70 keep where it was)
#define POO_LR_FALL_ANIM (M + 0x12218cc) // play animation asked by BcFall's start
#define ANIM_WALK 1
#define ANIM_THROW 0x2b  // ("throw": the Broozer's run in the pack; does not loop by itself: 87 frames)
#define ANIM_FLY 0x19

#define TOGE_VT (M + 0x2911ee0)
#define TOGE_ACTOR_VT (M + 0x2912108)
#define TOGE_SETUP (M + 0x1275f10)
#define TOGE_AIR_EXEC (M + 0x1276730)
#define TOGE_WALK_EXEC (M + 0x1276c70)
#define TOGE_LR_WALL (M + 0x12772b0)     // Walk -> RotationWall (surface already set to the wall)
#define TOGE_LR_CLIFF (M + 0x1278438)    // Walk -> RotationCliff
#define TOGE_LR_LOST (M + 0x1276d88)     // Walk -> InAir (speed already zeroed)
#define FLOOR 3                          // component +0x68: the surface it walks on

static int k_on = 1, k_br = 1, k_br_hits = 3, k_co = 1, k_co_hits = 2, k_pi = 1, k_cr, k_anim = 1, k_debug = 1;
static float k_br_v = 1.5f, k_br_a = 0.05f, k_br_see = 160.f, k_co_v = 1.5f, k_cr_h = 48.f;
static long long g_mtime = -2;
static FILE *g_log;
static int g_lines;
#define LOG(...) do { if (k_debug && g_lines < 300) { \
    if (!g_log) g_log = fopen("mods-code\\enemigos.log", "w"); \
    if (g_log) { fprintf(g_log, __VA_ARGS__); fflush(g_log); g_lines++; } } } while (0)

static const char *ini_path(void) { return getenv("RECOMP_MOD_INI") ? getenv("RECOMP_MOD_INI") : "smm2mods.ini"; }
static long long ini_mtime(void) { struct stat s; return stat(ini_path(), &s) ? -1 : (long long)s.st_mtime; }
static float lim(float v, float lo, float hi) { return v >= lo && v <= hi ? v : v > hi ? hi : lo; }
static void load_ini(void) {
    g_mtime = ini_mtime();
    FILE *f = fopen(ini_path(), "r");
    if (f) {
        char l[512];
        while (fgets(l, sizeof l, f)) {
#define KI(k, v) else if (!strncmp(l, k "=", sizeof k)) v = atoi(l + sizeof k)
#define KF(k, v) else if (!strncmp(l, k "=", sizeof k)) v = (float)atof(l + sizeof k)
            if (0) {}
            KI("enem", k_on); KI("enem_broozer", k_br); KI("enem_broozer_golpes", k_br_hits);
            KF("enem_broozer_vel", k_br_v); KF("enem_broozer_agarre", k_br_a); KF("enem_broozer_vista", k_br_see);
            KI("enem_cooligan", k_co); KF("enem_cooligan_vel", k_co_v); KI("enem_cooligan_golpes", k_co_hits);
            KI("enem_piranha", k_pi); KI("enem_crowber", k_cr); KF("enem_crowber_altura", k_cr_h);
            KI("enem_anim", k_anim); KI("enem_debug", k_debug);
        }
        fclose(f);
    }
    k_br_v = lim(k_br_v, 0.1f, 4.f), k_br_a = lim(k_br_a, 0.005f, 1.f), k_co_v = lim(k_co_v, 0.1f, 4.f);
    LOG("[enem] on=%d broozer=%d (v %.2f, grip %.3f, sees %.0f, %d stomps) cooligan=%d (v %.2f, %d stomps) piranha=%d "
        "crowber=%d anim=%d\n", k_on, k_br, k_br_v, k_br_a, k_br_see, k_br_hits, k_co, k_co_v, k_co_hits, k_pi, k_cr,
        k_anim);
}
static void tick_ini(void) {
    static ULONGLONG last;
    ULONGLONG now = GetTickCount64();
    if (g_mtime == -2) load_ini();
    else if (now - last >= 2000) { last = now; if (ini_mtime() != g_mtime) load_ini(); }
}

// Region cache: VirtualQuery costs 15-20 ms per call in the recomp (CLAUDE.md), never per call.
static int vq_cached(uint64_t a, size_t n) {
#ifdef _WIN32
    static uint64_t cb[32], ce[32]; static ULONGLONG ct[32]; static unsigned cn;
    ULONGLONG now = GetTickCount64();
    for (unsigned i = 0; i < 32; i++)
        if (a >= cb[i] && a + n <= ce[i] && now - ct[i] < 2000) return 1;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    uint64_t b = (uint64_t)(uintptr_t)mi.BaseAddress, e = b + mi.RegionSize;
    unsigned k = cn++ % 32; cb[k] = b, ce[k] = e, ct[k] = now;
    return e >= a + n;
#else
    return a >= M;
#endif
}

static int wii_on(void) {  // (read at most once a second)
#ifdef _WIN32
    static ULONGLONG last; static int v;
    ULONGLONG now = GetTickCount64();
    if (!last || now - last >= 1000) {
        last = now; v = 0;
        FILE *f = fopen("mods-code\\estilos_estado.txt", "r");
        unsigned long pid = 0; int var = 0;
        if (f) { if (fscanf(f, "%lu %d", &pid, &var) == 2 && pid == GetCurrentProcessId()) v = var == 1; fclose(f); }
    }
    return v;
#else
    return test_wii;
#endif
}
static int active(void) { tick_ini(); return k_on && wii_on(); }

// ---- calling the game's own functions from a hook that replaces one: guest_call_orig(Cpu *, address), exported by
// the executable. The hook's x points at the start of the Cpu (x0..x30; v0 at +512).
typedef void (*GuestCall)(void *cpu, uint64_t addr);
static void play_anim(uint64_t *x, uint64_t view, uint32_t anim) {
    static GuestCall call; static int tried;
    if (!tried) {
        tried = 1;
#ifdef _WIN32
        call = (GuestCall)(void *)GetProcAddress(GetModuleHandleA(NULL), "guest_call_orig");
#else
        call = (GuestCall)test_call;
#endif
        LOG("[enem] guest_call_orig %s\n", call ? "found" : "NOT exported: the Broozer keeps one animation");
    }
    if (!call || !k_anim || !view) return;
    x[0] = view, x[1] = anim, x[2] = 0, x[3] = 0;
    memset((uint8_t *)x + 512, 0, 16);  // (s0: start frame)
    call(x, PLAY_ANIM);
}

// ---- what we remember of each enemy (by actor; started again when its component is set up)
typedef struct {
    uint64_t actor;
    unsigned used;                 // (for replacing the oldest)
    int hits, stun, anim, anim_t;
    int phase, t, T;               // Crowber
    float hx, hy, vx, D;
} Enemy;
static Enemy g_e[64];
static unsigned g_use;
static Enemy *enemy(uint64_t actor, int fresh) {
    Enemy *old = g_e;
    for (int i = 0; i < 64; i++) {
        if (g_e[i].actor == actor) {
            if (fresh) memset(&g_e[i], 0, sizeof g_e[i]), g_e[i].actor = actor;
            g_e[i].used = ++g_use;
            return &g_e[i];
        }
        if (g_e[i].used < old->used) old = &g_e[i];
    }
    memset(old, 0, sizeof *old);
    old->actor = actor, old->used = ++g_use;
    return old;
}

static int winged(uint64_t actor) { return (LD32(actor + 0x58) & 0x6000) == 0x4000; }
static int riding(uint64_t actor) { return LD32(actor + 0x400) == 0x10; }  // (in a Clown Car: SMM2's behaviour)
static int is_cooligan(uint64_t actor) { return k_co && (LD32(actor + 0x58) & 4) && !winged(actor); }
static int poo_ours(uint64_t actor) { return !riding(actor) && (winged(actor) ? k_cr : k_br); }

static uint64_t nearest_player(uint64_t actor, float *dx, float *dy) {
    uint64_t pm = LD64(PLAYERS), best = 0;
    float bd = 1e30f;
    if (pm < M || (pm & 7) || !vq_cached(pm, 0x48)) return 0;
    for (int i = 0; i < 4; i++) {
        uint64_t p = LD64(pm + 0x28 + 8 * i);
        if (p < M || (p & 7) || !vq_cached(p, 0x4c0)) continue;
        float x = F(p + 0x230) - F(actor + 0x230), y = F(p + 0x234) - F(actor + 0x234);
        float d = fabsf(x) + fabsf(y);
        if (d < bd) bd = d, best = p, *dx = x, *dy = y;
    }
    return best;
}

// ---------------------------------------------------------------- Broozer
static void broozer_frame(uint64_t *x, uint64_t comp, uint64_t a) {
    Enemy *e = enemy(a, 0);
    float dx = 0, dy = 0, v = F(a + 0x274);
    int left = LD32(a + 0x26c) == 1, sees = 0;
    if (nearest_player(a, &dx, &dy)) sees = fabsf(dx) <= k_br_see && fabsf(dy) <= 96.f;
    if (sees && fabsf(dx) > 4.f) left = dx < 0;  // (little grip: he turns at once but keeps skidding the old way)
    float want = sees ? k_br_v : 0.f, sign = left ? -1.f : 1.f;
    if (e->stun > 0) e->stun--, want = 0;
    want *= sign;
    float step = k_br_a;  // (the same step to gain speed and to brake: he overshoots Mario)
    v = v < want ? fminf(v + step, want) : fmaxf(v - step, want);
    uint32_t touch = LD32(a + 0x658);
    if ((v > 0 && (touch & 0x2000)) || (v < 0 && (touch & 0x1000))) v = 0;
    ST32(a + 0x26c, left);
    F(a + 0x274) = v, F(a + 0x278) = v;
    F(a + 0x284) = 0.f, F(a + 0x280) = -0.1875f, F(a + 0x27c) = -4.f;
    // BcFall marks it as falling (these bits are clear in the enemies that walk)
    ST32(a + 0x524, LD32(a + 0x524) & ~0x10001000u);
    ST32(a + 0x52c, LD32(a + 0x52c) & ~0x200u);
    if ((LD32(a + 0x530) & 3) == 1) ST32(a + 0x530, LD32(a + 0x530) & ~1u);  // (what BcFall's own function does)
    int anim = want != 0 ? ANIM_THROW : ANIM_WALK;
    if (anim != e->anim || (anim == ANIM_THROW && ++e->anim_t >= 86)) {
        if (e->anim || anim == ANIM_THROW) play_anim(x, LD64(comp + 0x10), (uint32_t)anim);
        e->anim = anim, e->anim_t = 0;
    }
}

// ---------------------------------------------------------------- Crowber (experimental)
static void crowber_frame(uint64_t a) {
    Enemy *e = enemy(a, 0);
    float dx = 0, dy = 0, vx = 0, vy = 0;
    uint32_t touch = LD32(a + 0x658);
    if (!e->phase) e->phase = 1, e->hx = F(a + 0x230), e->hy = F(a + 0x234) + k_cr_h, e->t = 0;
    int seen = nearest_player(a, &dx, &dy) != 0;
    if (e->phase == 1) {  // hovering at its height, facing Mario
        vy = lim((e->hy - F(a + 0x234)) * 0.05f, -1.5f, 1.5f);
        if (seen) ST32(a + 0x26c, dx < 0);
        if (++e->t > 75 && seen && fabsf(dx) > 8.f && fabsf(dx) < 128.f && dy < -16.f && dy > -160.f) {
            e->T = (int)lim(fabsf(dx) / 2.f, 24.f, 60.f);
            e->vx = dx / (float)e->T, e->D = dy + 8.f, e->t = 0, e->phase = 2;
        }
    } else {  // the swoop: a parabola whose lowest point is Mario, then up again on the other side
        vx = e->vx, vy = 2.f * e->D / (float)e->T * (1.f - (float)e->t / (float)e->T);
        if ((touch & 1) && vy < 0) vy = 0, e->t = e->T;
        if (++e->t >= 2 * e->T || (touch & 0x3000)) e->phase = 1, e->t = 0;
    }
    F(a + 0x274) = vx, F(a + 0x278) = vx, F(a + 0x284) = 0.f;
    F(a + 0x280) = 0.f, F(a + 0x27c) = -8.f, F(a + 0x240) = vy;
    F(a + 0x18) = 1.f, F(a + 0x1c) = 1.f, F(a + 0x20) = 1.f;  // (it shrinks to a half inside its hole)
    ST32(a + 0x52c, LD32(a + 0x52c) & ~0x200u);
    if ((LD32(a + 0x530) & 3) == 1) ST32(a + 0x530, LD32(a + 0x530) & ~1u);
}

// ---------------------------------------------------------------- hooks
static int on_change_state(uint64_t *x) {
    uint64_t mach = x[0], lr = x[30];
    uint32_t st = (uint32_t)x[1];
    // Cooligan: three calls inside the Spike Top's Walk, known by who asks (so nothing is read from other machines)
    if (lr == TOGE_LR_WALL || lr == TOGE_LR_CLIFF || lr == TOGE_LR_LOST) {
        uint64_t comp = mach - 0x20, a = LD64(comp + 8);
        if (LD64(comp) != TOGE_VT || !active() || !is_cooligan(a)) return 0;
        if (lr == TOGE_LR_LOST) {  // the floor has ended: he falls with his speed (the Spike Top drops straight down)
            if (st == 1 && LD32(comp + 0x68) == FLOOR) {
                Enemy *e = enemy(a, 0);
                F(a + 0x274) = (LD32(a + 0x26c) == 1 ? -1.f : 1.f) * k_co_v * (e->hits ? 0.6f : 1.f);
            }
            return 0;
        }
        ST32(comp + 0x68, FLOOR);  // (the caller has just written the wall or the far side of the ledge)
        if (lr == TOGE_LR_WALL && !LD32(comp + 0x84)) {
            ST32(a + 0x26c, LD32(a + 0x26c) ^ 1);
            ST32(comp + 0x84, 8);  // (the Walk's own pause between two turns)
            F(a + 0x274) = -F(a + 0x274), F(a + 0x278) = -F(a + 0x278);
        }
        return 1;  // (stays in Walk; at a ledge he goes on until the ground is gone)
    }
    if (st < 2 || st > 13 || LD32(mach + 0x1c) != POO_STATES) return 0;
    uint64_t comp = mach - 0x20;
    if (!vq_cached(comp, 0x90) || LD64(comp) != POO_VT || !active()) return 0;
    uint64_t a = LD64(comp + 8);
    if (!poo_ours(a)) return 0;
    if (lr == POO_LR_SETUP) {  // just placed: back to where it was before the host snapped it to its hole
        for (int i = 0; i < 12; i += 4) ST32(a + 0x230 + i, LD32(comp + 0x68 + i));
        ST32(a + 0xcfc, LD32(a + 0xcfc) & ~0x400u);
        if (st == 4) F(a + 0x234) += 16.f;  // (DigUp: it was placed inside a solid tile; stand on top of it)
    }
    enemy(a, 0)->anim = 0;  // (BcFall starts the walking animation again)
    static int seen_states;
    if (!(seen_states >> st & 1)) {
        seen_states |= 1 << st;
        LOG("[enem] %s %#llx: state %u -> 1 (asked by main+%#llx, actor state %u, at %.0f,%.0f)\n",
            winged(a) ? "Crowber" : "Broozer", (unsigned long long)a, st, (unsigned long long)(lr - M),
            LD32(a + 0x400), F(a + 0x230), F(a + 0x234));
    }
    x[1] = 1;
    return 0;
}

static int on_reaction(uint64_t *x) {
    uint64_t a = x[0];
    uint32_t type = (uint32_t)x[2], kind = LD32(a + 0x40);
    if (type > 39) return 0;
    if (kind == 0x65 || kind == 0x66) {  // Goombrat = walking Piranha Plant: a stomp (0) is refused -> it hurts
        if (type == 0 && k_pi && active()) x[1] = 8;
        return 0;
    }
    if (LD64(a) != TOGE_ACTOR_VT || !k_co_hits || !active() || !is_cooligan(a)) return 0;
    // the codes the game itself gives a Spike Top hit on its soft side (component's filter, main+0x1276580)
    if (type == 0 || type == 8 || type == 25 || type == 39) x[1] = 0;
    else if (type == 1 || type == 2) x[1] = 2;
    return 0;
}

static int on_apply_hit(uint64_t *x) {
    if (!x[2] || LD32(x[2] + 0x10) != 0) return 0;  // (stomps only; ground pounds, fire, shells... kill at once)
    uint64_t a = LD64(x[0]), vt = LD64(a);
    int need;
    if (vt == POO_ACTOR_VT) need = k_br_hits;
    else if (vt == TOGE_ACTOR_VT) need = k_co_hits;
    else return 0;
    if (!active() || (vt == POO_ACTOR_VT ? winged(a) || !poo_ours(a) : !is_cooligan(a))) return 0;
    Enemy *e = enemy(a, 0);
    LOG("[enem] %s %#llx: stomp %d of %d (code %u)\n", vt == POO_ACTOR_VT ? "Broozer" : "Cooligan",
        (unsigned long long)a, e->hits + 1, need, (uint32_t)x[1]);
    if (++e->hits >= need) return 0;
    e->stun = 40;
    F(a + 0x274) = 0.f;
    return 1;  // (he takes it: Mario bounces, the hit is not applied)
}

EXPORT int mod_hook_list(uint64_t *out, int max) {
    if (g_mtime == -2) load_ini();
    const uint64_t h[] = {CHANGE_STATE, POO_SETUP, POO_FALL_EXEC, TOGE_SETUP, TOGE_AIR_EXEC, TOGE_WALK_EXEC, REACTION, APPLY_HIT,
                          PLAY_ANIM};
    int n = (int)(sizeof h / sizeof *h) - (k_cr ? 0 : 1);  // (the animation hook only serves the Crowber)
    if (n > max) n = max;
    memcpy(out, h, n * sizeof *h);
    return n;
}

EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (addr == CHANGE_STATE) return on_change_state(x);
    if (addr == REACTION) return on_reaction(x);
    if (addr == APPLY_HIT) return on_apply_hit(x);
    if (addr == PLAY_ANIM) {  // BcFall starts the walk ("wait"); with wings, the flying frames
        if (x[30] == POO_LR_FALL_ANIM && k_cr && active()) {
            // (x0 = the view; the caller keeps the component in x19)
            uint64_t comp = x[19];
            if (LD64(comp) == POO_VT && LD64(comp + 0x10) == x[0] && winged(LD64(comp + 8)) &&
                poo_ours(LD64(comp + 8))) x[1] = ANIM_FLY;
        }
        return 0;
    }
    uint64_t comp = x[0];
    if (addr == POO_SETUP || addr == POO_FALL_EXEC) {
        if (LD64(comp) != POO_VT || !active()) return 0;
        uint64_t a = LD64(comp + 8);
        if (addr == POO_SETUP) { enemy(a, 1); return 0; }
        if (!poo_ours(a)) return 0;
        if (winged(a)) crowber_frame(a); else broozer_frame(x, comp, a);
        return 1;
    }
    // the Spike Top's own functions
    if (LD64(comp) != TOGE_VT || !active()) return 0;
    uint64_t a = LD64(comp + 8);
    if (!is_cooligan(a)) return 0;
    if (addr == TOGE_SETUP) {
        enemy(a, 1);
        static int seen; if (!seen++) LOG("[enem] Cooligan %#llx set up (kind %#x, flags %#x)\n",
                                          (unsigned long long)a, LD32(a + 0x40), LD32(a + 0x58));
        return 0;
    }
    if (addr == TOGE_AIR_EXEC) {
        ST8(comp + 0x88, 0);  // (no sticking to walls in the air)
        return 0;
    }
    if (addr == TOGE_WALK_EXEC) {
        // The Walk writes +-0.75 to the speed and the actor's physics (main+0x12913e0), right after it, moves the speed
        // towards the target +0x278 by |+0x284| (0 for a Spike Top): with a big step it ends every frame at our target.
        Enemy *e = enemy(a, 0);
        float v = k_co_v * (e->hits ? 0.6f : 1.f);
        if (e->stun > 0) e->stun--, v = 0;
        if (LD32(comp + 0x68) != FLOOR) ST32(comp + 0x68, FLOOR);  // (placed on a wall or ceiling: he lets go)
        F(a + 0x278) = LD32(a + 0x26c) == 1 ? -v : v;
        F(a + 0x284) = 8.f;
        F(a + 0x280) = -1.5f;  // (0 in the Walk, which rewrites vy each frame: this keeps him on down slopes)
    }
    return 0;
}

EXPORT void mod_init(void) { g_mtime = -2; memset(g_e, 0, sizeof g_e); }
