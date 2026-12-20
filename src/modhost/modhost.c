// Mod host: loads gameplay mods from DLLs in <data>\mods-code\, so changing a mod needs no recompile of the game.
//
// Compiled INTO the game code library (gamelib_entry.c includes this file) once. After that:
//   - every .dll in mods-code\ is loaded; a mod exports any of
//       void mod_init(void)                    called once after loading
//       void mod_player_frame(uint64_t player) called once per player update (main+0x158a5c4, before the game's own)
//   - HOT RELOAD: about once a second the folder is checked again. A new or changed .dll is loaded (the old copy of it
//     is unloaded first), a removed one is unloaded. So: replace penguin.dll while the game runs, and it takes effect.
//   - Windows locks a loaded DLL, so each is loaded from a copy in mods-code\.cargados\ (the original stays free to
//     overwrite).
//   - what happened goes to mods-code\modhost.log
//   - CALL HOOKS: the functions listed in probes.txt (patches.py) call modhost_call() at their entry. A mod that exports
//       int mod_hook_list(uint64_t *addrs, int max)              the guest addresses it wants (returns how many)
//       int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) at each of them: x = x0..x30, may be changed;
//                                                                 returning 1 skips the function (x[0] = its result)
//     gets them. PROBE LOG: with mods-code\probe_on.txt holding 1, every call of those functions that comes after
//     1.5 s of silence (or the first one) is written to mods-code\probe.log with the time, to find which functions
//     run when something happens on screen.
// Guest memory is mapped at the guest's own addresses, so a mod reads the player's fields with plain pointers.
#ifdef _WIN32
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define MH_MAX 32
typedef void (*MhInit)(void);
typedef void (*MhPlayerFrame)(uint64_t);
typedef int (*MhHookList)(uint64_t *, int);
typedef int (*MhOnCall)(uint64_t, uint64_t *, uint64_t);
typedef struct {
    char name[MAX_PATH];
    FILETIME mtime;
    HMODULE lib;
    char copy[MAX_PATH];
    MhPlayerFrame player_frame;
    MhOnCall on_call;
    MhHookList hook_list;
    int seen;
} MhMod;

static MhMod mh_mods[MH_MAX];
static int mh_count;
static unsigned mh_tick, mh_loads;
static FILE *mh_log;
volatile int g_modprobe = 1;  // (1 at the start: the first call sets things up)
#include "probe_map.h"
volatile unsigned char g_hkmap[HK2_N];  // (every other function, probes2.txt: one flag each, on while a mod hooks it)
static void mh_rebuild_hooks(void);

#define MHLOG(...) do { if (!mh_log) mh_log = fopen("mods-code\\modhost.log", "a"); \
                        if (mh_log) { fprintf(mh_log, __VA_ARGS__); fflush(mh_log); } } while (0)

static void mh_unload(MhMod *m) {
    if (m->lib) {
        // (other threads may be inside one of its hooks: turn every hook off and give them time to leave first)
        g_modprobe = 0;
        memset((void *)g_hkmap, 0, sizeof g_hkmap);
        m->player_frame = NULL, m->on_call = NULL, m->hook_list = NULL;
        Sleep(100);
        FreeLibrary(m->lib);
        DeleteFileA(m->copy);
        MHLOG("[modhost] unloaded %s\n", m->name);
    }
    m->lib = NULL, m->player_frame = NULL, m->on_call = NULL, m->hook_list = NULL;
}

static void mh_load(MhMod *m) {
    char src[MAX_PATH];
    snprintf(src, sizeof src, "mods-code\\%s", m->name);
    CreateDirectoryA("mods-code\\.cargados", NULL);
    snprintf(m->copy, sizeof m->copy, "mods-code\\.cargados\\%u_%s", ++mh_loads, m->name);
    if (!CopyFileA(src, m->copy, FALSE)) {
        MHLOG("[modhost] could not copy %s (error %lu): not loaded\n", m->name, GetLastError());
        return;
    }
    m->lib = LoadLibraryA(m->copy);
    if (!m->lib) {
        MHLOG("[modhost] could not load %s (error %lu)\n", m->name, GetLastError());
        DeleteFileA(m->copy);
        return;
    }
    m->player_frame = (MhPlayerFrame)(void *)GetProcAddress(m->lib, "mod_player_frame");
    m->on_call = (MhOnCall)(void *)GetProcAddress(m->lib, "mod_on_call");
    m->hook_list = (MhHookList)(void *)GetProcAddress(m->lib, "mod_hook_list");
    MhInit init = (MhInit)(void *)GetProcAddress(m->lib, "mod_init");
    MHLOG("[modhost] loaded %s%s%s\n", m->name, init ? " (init)" : "", m->player_frame ? " (player frame)" : "");
    if (init) init();
}

static volatile LONG mh_scanning;
static void mh_scan_inner(void);
static void mh_scan(void) {  // (game thread and workers both get here: one at a time, the others skip)
    if (InterlockedExchange(&mh_scanning, 1)) return;
    mh_scan_inner();
    InterlockedExchange(&mh_scanning, 0);
}
static void mh_scan_inner(void) {
    for (int i = 0; i < mh_count; i++) mh_mods[i].seen = 0;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA("mods-code\\*.dll", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            MhMod *m = NULL;
            for (int i = 0; i < mh_count; i++)
                if (!_stricmp(mh_mods[i].name, fd.cFileName)) m = &mh_mods[i];
            if (!m) {
                if (mh_count == MH_MAX) continue;
                m = &mh_mods[mh_count++];
                memset(m, 0, sizeof *m);
                snprintf(m->name, sizeof m->name, "%s", fd.cFileName);
            }
            m->seen = 1;
            if (!m->lib || CompareFileTime(&m->mtime, &fd.ftLastWriteTime)) {
                if (m->lib) MHLOG("[modhost] %s changed: reloading\n", m->name);
                mh_unload(m);
                m->mtime = fd.ftLastWriteTime;
                mh_load(m);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    for (int i = 0; i < mh_count; i++)
        if (!mh_mods[i].seen && mh_mods[i].lib) mh_unload(&mh_mods[i]);
    mh_rebuild_hooks();
}

// ---- call hooks and the probe log
#define HK_N 8192  // (open addressing: guest address -> bit set of the mods that hook it)
static uint64_t hk_addr[HK_N];
static uint32_t hk_mods[HK_N];
static int hk_count, pr_on;
static FILE *pr_log;
static uint64_t pr_t0, mh_last_scan;
#define PR_N (1 << 16)
static uint64_t pr_addr[PR_N], pr_last[PR_N];
static uint32_t pr_calls[PR_N];

static uint32_t hk_slot(uint64_t a) { return (uint32_t)((a >> 2) * 0x9E3779B1u) & (HK_N - 1); }

static void hk2_set(uint64_t a) {
    if (a < 0x7000000000ull || a - 0x7000000000ull > 0xffffffffull) return;
    uint32_t o = (uint32_t)(a - 0x7000000000ull);
    int lo = 0, hi = HK2_N - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (hk2_off[m] == o) { g_hkmap[m] = 1; return; }
        if (hk2_off[m] < o) lo = m + 1; else hi = m - 1;
    }
}

static void mh_rebuild_hooks(void) {
    g_modprobe = 0;
    memset(hk_addr, 0, sizeof hk_addr);
    memset(hk_mods, 0, sizeof hk_mods);
    memset((void *)g_hkmap, 0, sizeof g_hkmap);
    hk_count = 0;
    for (int i = 0; i < mh_count; i++) {
        MhMod *m = &mh_mods[i];
        if (!m->lib || !m->on_call || !m->hook_list) continue;
        uint64_t want[512];
        int n = m->hook_list(want, 512);
        for (int k = 0; k < n && k < 512; k++) {
            uint32_t h = hk_slot(want[k]);
            while (hk_addr[h] && hk_addr[h] != want[k]) h = (h + 1) & (HK_N - 1);
            if (!hk_addr[h]) hk_addr[h] = want[k], hk_count++;
            hk_mods[h] |= 1u << i;
            hk2_set(want[k]);
        }
        MHLOG("[modhost] %s hooks %d function(s)\n", m->name, n);
    }
    FILE *f = fopen("mods-code\\probe_on.txt", "r");
    int c = f ? fgetc(f) : 0;
    if (f) fclose(f);
    if ((c == '1') != pr_on) {
        pr_on = c == '1';
        if (pr_on && !pr_log) pr_log = fopen("mods-code\\probe.log", "a");
        if (pr_log) {
            fprintf(pr_log, "[probe] %s\n", pr_on ? "on" : "off");
            fflush(pr_log);
        }
        MHLOG("[modhost] probe log %s\n", pr_on ? "on" : "off");
    }
    g_modprobe = pr_on || hk_count > 0;
}

static void pr_note(uint64_t a) {
    uint64_t now = GetTickCount64();
    if (!pr_t0) pr_t0 = now;
    uint32_t h = (uint32_t)((a >> 2) * 0x9E3779B1u) & (PR_N - 1);
    for (int k = 0; k < 64 && pr_addr[h] && pr_addr[h] != a; k++) h = (h + 1) & (PR_N - 1);
    if (pr_addr[h] && pr_addr[h] != a) return;  // (table full around there: not logged)
    pr_addr[h] = a;
    pr_calls[h]++;
    if (!pr_last[h] || now - pr_last[h] > 1500) {
        if (pr_log) {
            fprintf(pr_log, "t=%llu main+%#llx calls=%u\n", (unsigned long long)(now - pr_t0),
                    (unsigned long long)(a - 0x7000000000ull), pr_calls[h]);
            fflush(pr_log);
        }
    }
    pr_last[h] = now;
}

int modhost_call(Cpu *c, uint64_t a) {
    uint64_t now = GetTickCount64();
    if (now - mh_last_scan > 1000) {  // (the first call, then about once a second: the mods and the settings again)
        mh_last_scan = now;
        mh_scan();
    }
    if (pr_on) pr_note(a);
    if (!hk_count) return 0;
    uint32_t h = hk_slot(a);
    while (hk_addr[h] && hk_addr[h] != a) h = (h + 1) & (HK_N - 1);
    if (!hk_addr[h]) return 0;
    for (int i = 0; i < mh_count; i++)
        if ((hk_mods[h] >> i & 1) && mh_mods[i].on_call && mh_mods[i].on_call(a, c->x, c->sp)) return 1;
    return 0;
}

void modhost_player_frame(Cpu *c) {
    uint64_t now = GetTickCount64();
    if (now - mh_last_scan > 1000) mh_last_scan = now, mh_scan();  // (about once a second)
    (void)mh_tick;
    for (int i = 0; i < mh_count; i++)
        if (mh_mods[i].player_frame) mh_mods[i].player_frame(c->x[0]);
}
#else
volatile int g_modprobe = 0;
volatile unsigned char g_hkmap[1 << 17];
void modhost_player_frame(Cpu *c) { (void)c; }  // (other systems: no code mods yet)
int modhost_call(Cpu *c, uint64_t a) { (void)c, (void)a; return 0; }
#endif
