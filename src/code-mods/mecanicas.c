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
//
// Settings in smm2mods.ini (read again when the file changes):
//   mec_kaiten=1            rotating seesaw in the Wii style (default 1; 0 = SMM2 seesaw)
//   mec_kaiten_speed=0.5    degrees per frame (the Wii's lift_zen_kaiten: about half a degree)
//   mec_kaiten_dir=1        1 counter-clockwise, -1 clockwise
//   mec_debug=0             1: mecanicas.log in the game folder (capped at 400 lines)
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

static int k_on = 1, k_dir = 1, m_debug;
static float k_speed = 0.5f;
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
        }
        fclose(f);
    }
    if (m_debug && !m_log) m_log = fopen("mecanicas.log", "w");
    MLOG("[mec] kaiten=%d speed=%.3f dir=%d\n", k_on, k_speed, k_dir);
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
    return n;
}

EXPORT int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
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
