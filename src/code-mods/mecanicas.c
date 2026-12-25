// NSMB Wii mechanics on SMM2 host parts (tarea 7, notas/mecanicas.md) for SMM2 v3.0.3 under SMM2Recomp: a code mod
// for the mod host. Build: python3 -m ziglang cc -target x86_64-windows-gnu -O2 -shared -o mecanicas.dll mecanicas.c
// and put mecanicas.dll in <data>\mods-code\ (the host reloads it when the file changes). Independent of estilos.dll
// and penguin.dll: it only reads mods-code\estilos_estado.txt ("<pid> <variant>", 1 = NSMB Wii) like hielo.c.
// Only active with the NSMB Wii style; in every other style the host parts behave as in SMM2.
//
// 1. Rotating platform (Wii lift_zen_kaiten) on the Seesaw: the seesaw's angle integrator main+0x13d9950
//    (x0 = seesaw, s0 = restitution; void; called once per frame from its update, main+0x13d8298 or +0x13d8af0)
//    normally turns +0x840 (angular velocity, float) into +0x844 (angle, binary angle: 0x40000000 = 90 degrees),
//    clamps it to +-45 degrees and bounces. With the Wii style we add a constant step to +0x844 instead, zero
//    +0x840 (so the rider-torque code that follows sees a still bar) and skip the original: the bar turns all the
//    way round at a steady speed. The angle wraps by itself (the sin/cos lookups use its top bits); collision and
//    drawing read +0x844 (main+0x1428f60 with the helper at +0xc20), so the riders turn with it.
// 2. Sand geyser (Wii sandpillar) on the Twister: look only for now (mecanicas_aspecto.py); the Twister already
//    lifts Mario. No hook (see mecanicas.md for the planned rise/fall cycle).
// 3. (segunda tanda) Quicksand (Wii obj_quicksand) on the poison: the look is in the pack (WU_Object_poisonhalf).
//    Behaviour, in two steps, both through the player's changeState wrapper main+0x15e3fb0 (x0 = player, w1 =
//    state; 245 call sites, only on state changes; penguin.dll hooks main+0x8b9320, not this one):
//    a) diagnosis (mec_diag=1, default): every death state asked (113 DownPose .. 117 DownRestart) is written with
//       the caller (LR as main+offset) to mods-code\mecanicas_diag.log (60 lines at most). One death in the
//       poison with the Wii style gives the offset of the poison's death call.
//    b) sinking (off until mec_arena_lr is set to that offset): a death asked from that caller with the Wii style
//       is skipped while Mario has been in it for fewer than mec_arena_frames requests; meanwhile his fall is
//       slowed to mec_arena_sink px/frame and his speed (+0x274) damped. Requests more than 150 ms apart start a
//       new count (he got out). With mec_arena_ground=1 the ground bit (+0x2308 bit 0) is set too, so that the
//       game lets him jump (the Wii lets Mario jump out of quicksand) - unverified, off by default.
//
// Settings in smm2mods.ini (read again when the file changes):
//   mec_kaiten=1            rotating seesaw in the Wii style (default 1; 0 = SMM2 seesaw)
//   mec_kaiten_speed=0.5    degrees per frame (the Wii's lift_zen_kaiten: about half a degree)
//   mec_kaiten_dir=1        1 counter-clockwise, -1 clockwise
//   mec_debug=0             1: mecanicas.log in the game folder (capped at 400 lines)
//   mec_diag=1              death states asked -> mods-code\mecanicas_diag.log (60 lines)
//   mec_arena_lr=0          offset (hex 0x... or decimal) of the poison's death call; 0 = no sinking
//   mec_arena_frames=180    death requests skipped before the quicksand kills (about 3 s if asked every frame)
//   mec_arena_sink=0.4      fall speed while sinking (px/frame)
//   mec_arena_ground=0      1: set the ground bit while sinking (lets him jump; unverified)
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
#define SS_SIZE 0xc28

#define PL_CHANGE_STATE 0x70015e3fb0ull  // player changeState wrapper (x0 player, w1 state)
#define MAIN_BASE 0x7000000000ull
#define PL_VY 0x240
#define PL_SPEED 0x274
#define PL_GROUND 0x2308
#define PL_SIZE 0x2900

static int k_on = 1, k_dir = 1, m_debug;
static float k_speed = 0.5f;
static int d_on = 1, a_frames = 180, a_ground;
static long long a_lr;
static float a_sink = 0.4f;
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
            KI("mec_diag", d_on); KI("mec_arena_frames", a_frames); KI("mec_arena_ground", a_ground);
            KF("mec_arena_sink", a_sink);
            else if (!strncmp(l, "mec_arena_lr=", 13)) a_lr = strtoll(l + 13, 0, 0);
        }
        fclose(f);
    }
    if (m_debug && !m_log) m_log = fopen("mecanicas.log", "w");
    MLOG("[mec] kaiten=%d speed=%.3f dir=%d diag=%d arena_lr=%#llx frames=%d sink=%.2f ground=%d\n", k_on, k_speed,
         k_dir, d_on, (unsigned long long)a_lr, a_frames, a_sink, a_ground);
}

// Region cache: VirtualQuery costs 15-20 ms per call in the recomp (CLAUDE.md), never per call.
static int vq_cached(uint64_t a, size_t n) {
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
}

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
    if (m_ini_mtime == -2) load_ini();
    int n = 0;
    if (n < max) out[n++] = SEESAW_ANGLE_FN;
    if (n < max) out[n++] = PL_CHANGE_STATE;
    return n;
}

static int player_state(uint64_t *x) {
    uint32_t st = (uint32_t)x[1];
    if (st < 113 || st > 117) return 0;  // (only deaths: every other change goes straight through)
    tick_ini();
    if (!wii_on()) return 0;
    uint64_t pl = x[0], lr = x[30];
    long long off = (long long)(lr - MAIN_BASE);
    if (d_on && d_lines < 60) {
        if (!d_log) d_log = fopen("mods-code\\mecanicas_diag.log", "w");
        if (d_log) {
            SYSTEMTIME t; GetLocalTime(&t);
            fprintf(d_log, "%02d:%02d:%02d death state %u asked from main+%#llx (player %#llx)%s\n", t.wHour,
                    t.wMinute, t.wSecond, st, (unsigned long long)off, (unsigned long long)pl,
                    a_lr && off == a_lr ? " = quicksand caller" : "");
            fflush(d_log); d_lines++;
        }
    }
    if (!a_lr || off != a_lr || (st != 113 && st != 114)) return 0;
    if (!vq_cached(pl, PL_SIZE)) return 0;
    static uint64_t last_pl; static ULONGLONG last_t; static int n;
    ULONGLONG now = GetTickCount64();
    if (pl != last_pl || now - last_t > 150) n = 0;  // (a new stay in the sand)
    last_pl = pl, last_t = now;
    if (++n > a_frames) { MLOG("[mec] quicksand: sunk after %d requests\n", n - 1); n = 0; return 0; }
    volatile float *vy = (volatile float *)(uintptr_t)(pl + PL_VY);
    volatile float *sp = (volatile float *)(uintptr_t)(pl + PL_SPEED);
    if (*vy < -a_sink) *vy = -a_sink;  // (slow sinking; a jump up (vy > 0) is left alone)
    *sp *= 0.85f;
    if (a_ground) ST32(pl + PL_GROUND, LD32(pl + PL_GROUND) | 1);
    if (n == 1) MLOG("[mec] quicksand: Mario %#llx in the sand (death %u skipped)\n", (unsigned long long)pl, st);
    return 1;  // (death skipped this time)
}

EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (addr == PL_CHANGE_STATE) return player_state(x);
    if (addr != SEESAW_ANGLE_FN) return 0;
    tick_ini();
    if (!k_on || !wii_on()) return 0;
    uint64_t ss = x[0];
    if (!vq_cached(ss, SS_SIZE)) return 0;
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
