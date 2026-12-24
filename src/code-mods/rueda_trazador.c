// rueda_trazador.c (2026-12-24): TRACE ONLY, changes nothing in the game (every hook returns 0). Step 1 of
// notas/rueda.md: finds which function fills the editor's parts ring (TV mode) and where the list of each category
// lives. Output: mods-code\rueda.log. No threads. Same host API as estilos.c / penguin.c (mod_hook_list,
// mod_init, mod_on_call; x[29] = frame pointer, x[30] = return address).
//
// Static facts (main+X = guest 0x7000000000 + X, notas/rueda.md "página falsa"):
//   main+0x1915010  UIEditRingIconSetCtrl: binds its icons. x0 = set; centre [set+0x2c0]; PtrArray of the 12 ring
//                   icons: count [set+0x2c8], data [set+0x2d0].
//   main+0x19128e0  UIEditRingIconCtrl "set part" (vtable 0x298f160 slot +0x330, only called through the vtable):
//                   x0 = icon, x1 = part descriptor (0x20 bytes):
//                     +0x00 u32 part type (EditDB order, <= 0x80: Coin 24, SuperKinoko 33, FireFlower 34, ...)
//                     +0x04 u8  flag (set: another lookup, main+0x17be660)
//                     +0x08 u32 game style
//                     +0x0c ... (12 bytes) handed to the icon name builder as the variant/attribute block
//                     +0x18 u64 texture holder for main+0x17bdbc0
//                   It does not keep the descriptor in the icon: what is placed when a slot is chosen comes from
//                   the owner of the list. If x1 points into an array with a 0x20 stride, that array IS the list.
//   main+0x19135a0  UIEditRingIconCtrl slot +0x178 (the other user of the icon texture lookup: the centre?).
//   main+0x17bdbc0  icon texture lookup (x1 -> part type, x2 -> style, x3 -> attribute block).
// What to look for in rueda.log:
//   "set part" lines: set/slot, the descriptor's address and words, and the callers (frame chain). The first caller
//   that is not a ring function is the filler; "array" dumps tell whether the descriptor is in a 0x20-byte list.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define G(off) (0x7000000000ull + (off))
#define R64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define R32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define R8(a) (*(volatile uint8_t *)(uintptr_t)(a))

#define BIND_FN G(0x1915010)
#define SETPART_FN G(0x19128e0)
#define ICON178_FN G(0x19135a0)
#define TEXLOOK_FN G(0x17bdbc0)
static const uint64_t HOOKS[] = {
    BIND_FN, SETPART_FN, ICON178_FN, TEXLOOK_FN,
    G(0x18d0ad0),                                                  // creates the 3 RingIconSets
    G(0x1914180), G(0x1914470), G(0x1914480), G(0x1915a00), G(0x1915cb0),
    G(0x1916050), G(0x1916500), G(0x1916720),                      // ring / icon state machines (rate limited)
};
#define NH (sizeof HOOKS / sizeof HOOKS[0])

static FILE *lg;
static ULONGLONG t0;
static uint64_t sets[8];
static int nsets;
static uint64_t arrays_dumped[64];
static int narr;

static int readable(uint64_t p, size_t n) {
    if (p < 0x7000000000ull || p >= 0x7fffffffffffull) return 0;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)(uintptr_t)p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
    return p + n <= (uint64_t)(uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static void LOG(const char *f, ...) {
    if (!lg) return;
    va_list a;
    va_start(a, f);
    vfprintf(lg, f, a);
    va_end(a);
    fflush(lg);
}
static const char *part_name(uint32_t t) {  // (EditDB order, the Items ones and a few others)
    switch (t) {
    case 24: return "Coin";
    case 33: return "SuperKinoko";
    case 34: return "FireFlower";
    case 35: return "SuperStar";
    case 36: return "1upKinoko";
    case 39: return "SpecialItem";
    case 48: return "KutsuKuribo";
    case 69: return "PinkCoin";
    case 88: return "Coin10";
    case 113: return "SpecialItemExtra";
    default: return "";
    }
}
// the slot of an icon: set index and position in its PtrArray (-1 for the centre), or 0 if unknown
static int icon_slot(uint64_t ic, int *set, int *slot) {
    for (int s = 0; s < nsets; s++) {
        uint64_t st = sets[s];
        if (!readable(st, 0x2d8)) continue;
        if (R64(st + 0x2c0) == ic) { *set = s; *slot = -1; return 1; }
        int n = (int)R32(st + 0x2c8);
        uint64_t d = R64(st + 0x2d0);
        if (n < 0 || n > 13 || !readable(d, 8ull * n)) continue;
        for (int i = 0; i < n; i++)
            if (R64(d + 8ull * i) == ic) { *set = s; *slot = i; return 1; }
    }
    return 0;
}
static void callers(const uint64_t *x, char *out, size_t cap) {
    uint64_t f = x[29];
    int k = snprintf(out, cap, "lr main+%#llx", (unsigned long long)(x[30] - G(0)));
    for (int i = 0; i < 5 && readable(f, 16) && k < (int)cap - 24; i++) {
        uint64_t r = R64(f + 8);
        if (r < G(0) || r > G(0x4000000)) break;
        k += snprintf(out + k, cap - k, " < %#llx", (unsigned long long)(r - G(0)));
        f = R64(f);
    }
}
static void desc_line(uint64_t d, char *out, size_t cap) {
    if (!readable(d, 0x20)) { snprintf(out, cap, "(unreadable)"); return; }
    uint32_t w[8];
    for (int i = 0; i < 8; i++) w[i] = R32(d + 4ull * i);
    snprintf(out, cap, "type %u %s | flag %u | style %u | +0c %08x %08x %08x | +18 %08x%08x", w[0],
             part_name(w[0]), w[1] & 0xff, w[2], w[3], w[4], w[5], w[7], w[6]);
}
static void dump_array(uint64_t d) {  // (once per base: the 0x20-byte records around the descriptor)
    for (int i = 0; i < narr; i++)
        if (d >= arrays_dumped[i] && d < arrays_dumped[i] + 0x200) return;
    if (narr < 64) arrays_dumped[narr++] = d - 0x40;
    LOG("  array around %#llx (stride 0x20; a list if the types are the category's parts):\n", (unsigned long long)d);
    for (int k = -2; k < 14; k++) {
        uint64_t e = d + 0x20ll * k;
        char b[200];
        desc_line(e, b, sizeof b);
        LOG("    [%+3d] %#llx: %s\n", k, (unsigned long long)e, b);
    }
}

__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    for (unsigned i = 0; i < NH && n < max; i++) out[n++] = HOOKS[i];
    return n;
}
__declspec(dllexport) void mod_init(void) {
    lg = fopen("mods-code\\rueda.log", "a");
    t0 = GetTickCount64();
    nsets = narr = 0;
    LOG("[rueda] trazador loaded (trace only, changes nothing)\n");
}
__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    ULONGLONG t = GetTickCount64() - t0;
    char cb[200];
    if (addr == BIND_FN) {
        int known = 0;
        for (int s = 0; s < nsets; s++) known |= sets[s] == x[0];
        if (!known && nsets < 8 && readable(x[0], 0x2d8)) {
            sets[nsets++] = x[0];
            callers(x, cb, sizeof cb);
            LOG("t=%llu [rueda] RingIconSet %d = %#llx (%s)\n", t, nsets - 1, (unsigned long long)x[0], cb);
        }
        return 0;
    }
    if (addr == SETPART_FN) {
        static unsigned n;
        if (n++ > 3000) return 0;
        int s = -9, i = -9;
        int ok = icon_slot(x[0], &s, &i);
        char d[200];
        desc_line(x[1], d, sizeof d);
        callers(x, cb, sizeof cb);
        LOG("t=%llu set part: icon %#llx set %d slot %d%s | desc %#llx: %s | %s\n", t, (unsigned long long)x[0],
            s, i, ok ? "" : " (not a bound ring icon)", (unsigned long long)x[1], d, cb);
        dump_array(x[1]);
        return 0;
    }
    if (addr == ICON178_FN) {
        static unsigned n;
        if (n++ > 500) return 0;
        int s = -9, i = -9;
        icon_slot(x[0], &s, &i);
        char d[200];
        desc_line(x[1], d, sizeof d);
        callers(x, cb, sizeof cb);
        LOG("t=%llu icon+0x178: icon %#llx set %d slot %d | x1 %#llx: %s | %s\n", t, (unsigned long long)x[0], s, i,
            (unsigned long long)x[1], d, cb);
        return 0;
    }
    if (addr == TEXLOOK_FN) {
        static unsigned n;
        if (n++ > 400) return 0;
        uint32_t ty = readable(x[1], 4) ? R32(x[1]) : 0xffffffffu, st = readable(x[2], 4) ? R32(x[2]) : 0xffffffffu;
        callers(x, cb, sizeof cb);
        LOG("t=%llu icon texture: type %u %s style %u attr@%#llx | %s\n", t, ty, part_name(ty), st,
            (unsigned long long)x[3], cb);
        return 0;
    }
    // the ring's state machines: at most 40 lines a second in all, so the log stays readable
    static ULONGLONG sec;
    static int ns;
    if (t / 1000 != sec) sec = t / 1000, ns = 0;
    if (ns++ < 40)
        LOG("t=%llu main+%#llx x0=%llx w1=%d w2=%d\n", t, (unsigned long long)(addr - G(0)), (unsigned long long)x[0],
            (int)(uint32_t)x[1], (int)(uint32_t)x[2]);
    return 0;
}
