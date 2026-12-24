// rueda_pagina.c (2026-12-24): "fake second page" for the editor's parts ring (TV mode). PROTOTYPE, NOT TESTED IN
// THE GAME: built from static analysis only (notas/rueda.md, "página falsa"); the descriptor layout and whether the
// ring keeps its list where the descriptor lives must be confirmed first with rueda_trazador.dll.
//
// How it works: the ring has 12 slots and no room for a real second page (the slot enum ends at cChoice12, the
// layout animations have 12 frames). So the same 12 slots are refilled:
//   - Re Pág (PageUp) / Av Pág (PageDown) with the editor window in front switch page 1 / page 2. The ring shows the
//     new page the next time the game fills it (move to the next category with L/R and back, or close and open the
//     ring again): this mod does not know yet the function that redraws the ring.
//   - Page 2 = PAGE2[] below (Ice Flower = Fire Flower with attribute 1, Mini Mushroom = Super Mushroom with
//     attribute 1: no new part IDs, so course files stay valid), then the rest of page 1 in the remaining slots.
//   - Only the Items ring, only with the NSMB Wii variant (estilos_variant() == 1), unless rueda.ini says otherwise.
// Hooks (main+X = guest 0x7000000000 + X):
//   main+0x1915010  UIEditRingIconSetCtrl binds its icons: x0 = set; centre [set+0x2c0], icons count [set+0x2c8],
//                   data [set+0x2d0] (12 max).
//   main+0x19128e0  UIEditRingIconCtrl "set part" (vtable slot +0x330): x0 = icon, x1 = part descriptor (0x20 bytes:
//                   +0 u32 type (EditDB order), +4 u8 flag, +8 u32 style, +0xc attribute block (12 bytes),
//                   +0x18 texture holder). The icon does not keep it: what is placed comes from the list owner. With
//                   mode=inplace (default) the descriptor is rewritten where it lives, so if it is the list's own
//                   record the part placed changes too; the originals are kept and written back on page 1.
//   main+0x1914180, 0x1914470, 0x1914480, 0x1915a00, 0x1915cb0, 0x1916050, 0x1916500, 0x1916720: the ring's state
//                   machines, used only to read the keys while the ring is open (no game change there).
// rueda.ini (mods-code\rueda.ini, optional): enabled=1, only_wii=1, mode=inplace|copy|off, attr_off=12 (byte offset of
// the attribute word in the descriptor; to confirm with the tracer), debug=1.
// Log: mods-code\rueda_pagina.log. No threads.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define G(off) (0x7000000000ull + (off))
#define R32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define R64(a) (*(volatile uint64_t *)(uintptr_t)(a))

#define BIND_FN G(0x1915010)
#define SETPART_FN G(0x19128e0)
static const uint64_t HOOKS[] = {BIND_FN, SETPART_FN, G(0x1914180), G(0x1914470), G(0x1914480),
                                 G(0x1915a00), G(0x1915cb0), G(0x1916050), G(0x1916500), G(0x1916720)};
#define NH (sizeof HOOKS / sizeof HOOKS[0])

// ---- page 2 (EditDB part type, attribute). Add entries here (max 12); the slots after them keep page 1's parts.
typedef struct { uint32_t type, attr; const char *name; } P2;
static const P2 PAGE2[] = {
    {34, 1, "Flor de hielo (FireFlower attr 1)"},
    {33, 1, "Minichampinon (SuperKinoko attr 1)"},
};
#define NP2 (int)(sizeof PAGE2 / sizeof PAGE2[0])
static int is_items_part(uint32_t t) {  // (the Items ring's parts, EditDB order)
    return t == 24 || t == 33 || t == 34 || t == 35 || t == 36 || t == 39 || t == 48 || t == 69 || t == 88 ||
           t == 113;
}

static FILE *lg;
static int cfg_enabled = 1, cfg_only_wii = 1, cfg_mode = 1 /*0 off, 1 inplace, 2 copy*/, cfg_attr_off = 0x0c,
           cfg_debug = 1;
static int page = 1;
static uint64_t sets[8];
static int nsets;
typedef struct { uint64_t addr; uint8_t orig[0x20]; } Saved;
static Saved saved[64];
static int nsaved;
static __attribute__((aligned(16))) uint8_t copybuf[12][0x20];  // (mode=copy: our descriptors; the game reads them here)

static void LOG(const char *f, ...) {
    if (!lg) return;
    va_list a;
    va_start(a, f);
    vfprintf(lg, f, a);
    va_end(a);
    fflush(lg);
}
static int readable(uint64_t p, size_t n, int write) {
    if (p < 0x7000000000ull || p >= 0x7fffffffffffull) return 0;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)(uintptr_t)p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
    if (write && !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)))
        return 0;
    return p + n <= (uint64_t)(uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static int wii_variant(void) {  // (estilos.dll's estilos_variant(); else its state file "pid variant")
    HMODULE m = GetModuleHandleA("estilos.dll");
    if (m) {
        typedef int (*VF)(void);
        VF f = (VF)(void *)GetProcAddress(m, "estilos_variant");
        if (f) return f();
    }
    FILE *fp = fopen("mods-code\\estilos_estado.txt", "r");
    unsigned long pid = 0;
    int v = 0;
    if (fp) {
        if (fscanf(fp, "%lu %d", &pid, &v) != 2 || pid != GetCurrentProcessId()) v = 0;
        fclose(fp);
    }
    return v;
}
static void load_ini(void) {
    FILE *f = fopen("mods-code\\rueda.ini", "r");
    if (!f) return;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "enabled=", 8)) cfg_enabled = atoi(line + 8);
        else if (!strncmp(line, "only_wii=", 9)) cfg_only_wii = atoi(line + 9);
        else if (!strncmp(line, "attr_off=", 9)) cfg_attr_off = (int)strtol(line + 9, NULL, 0);
        else if (!strncmp(line, "debug=", 6)) cfg_debug = atoi(line + 6);
        else if (!strncmp(line, "mode=", 5))
            cfg_mode = !strncmp(line + 5, "copy", 4) ? 2 : !strncmp(line + 5, "off", 3) ? 0 : 1;
    }
    fclose(f);
    if (cfg_attr_off < 0x0c || cfg_attr_off > 0x14 || (cfg_attr_off & 3)) cfg_attr_off = 0x0c;
}
static int icon_slot(uint64_t ic, int *set, int *slot) {
    for (int s = 0; s < nsets; s++) {
        uint64_t st = sets[s];
        if (!readable(st, 0x2d8, 0)) continue;
        int n = (int)R32(st + 0x2c8);
        uint64_t d = R64(st + 0x2d0);
        if (n < 0 || n > 13 || !readable(d, 8ull * n, 0)) continue;
        for (int i = 0; i < n; i++)
            if (R64(d + 8ull * i) == ic) { *set = s; *slot = i; return 1; }
    }
    return 0;
}
static Saved *find_saved(uint64_t a) {
    for (int i = 0; i < nsaved; i++)
        if (saved[i].addr == a) return &saved[i];
    return NULL;
}
static void restore_all(const char *why) {  // (page 1: every rewritten descriptor gets its own bytes back)
    int n = 0;
    for (int i = 0; i < nsaved; i++)
        if (readable(saved[i].addr, 0x20, 1)) memcpy((void *)(uintptr_t)saved[i].addr, saved[i].orig, 0x20), n++;
    if (nsaved) LOG("[rueda] page 1 (%s): %d of %d descriptors written back\n", why, n, nsaved);
    nsaved = 0;
}
static void poll_keys(void) {  // (only while the game's window is in front: the keys are the PC's own)
    static int prev_up, prev_dn;
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    int mine = pid == GetCurrentProcessId();
    int up = mine && (GetAsyncKeyState(VK_PRIOR) & 0x8000), dn = mine && (GetAsyncKeyState(VK_NEXT) & 0x8000);
    if (dn && !prev_dn && page != 2) {
        page = 2;
        LOG("[rueda] page 2 (Av Pag): shown at the ring's next fill (L/R to another category and back)\n");
    }
    if (up && !prev_up && page != 1) {
        page = 1;
        restore_all("Re Pag");
    }
    prev_up = up, prev_dn = dn;
}

__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    for (unsigned i = 0; i < NH && n < max; i++) out[n++] = HOOKS[i];
    return n;
}
__declspec(dllexport) void mod_init(void) {
    lg = fopen("mods-code\\rueda_pagina.log", "a");
    nsets = nsaved = 0;
    page = 1;
    load_ini();
    LOG("[rueda] pagina loaded: enabled %d only_wii %d mode %d attr_off %#x, %d parts on page 2\n", cfg_enabled,
        cfg_only_wii, cfg_mode, cfg_attr_off, NP2);
}
__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (!cfg_enabled || !cfg_mode) return 0;
    if (addr == BIND_FN) {
        int known = 0;
        for (int s = 0; s < nsets; s++) known |= sets[s] == x[0];
        if (!known && nsets < 8 && readable(x[0], 0x2d8, 0)) sets[nsets++] = x[0];
        return 0;
    }
    poll_keys();
    if (addr != SETPART_FN) return 0;
    if (page != 2 || (cfg_only_wii && wii_variant() != 1)) return 0;
    uint64_t d = x[1];
    int s = -1, i = -1;
    if (!icon_slot(x[0], &s, &i) || i < 0 || i >= NP2 || !readable(d, 0x20, cfg_mode == 1)) return 0;
    Saved *sv = find_saved(d);
    uint32_t orig_type = sv ? *(uint32_t *)sv->orig : R32(d);
    if (!is_items_part(orig_type)) return 0;  // (another category's ring: left alone)
    uint8_t nd[0x20];
    memcpy(nd, sv ? sv->orig : (const uint8_t *)(uintptr_t)d, 0x20);  // (style, flag and texture holder kept)
    *(uint32_t *)(nd + 0) = PAGE2[i].type;
    nd[4] = 0;
    *(uint32_t *)(nd + cfg_attr_off) = PAGE2[i].attr;
    if (cfg_mode == 1) {
        if (!sv && nsaved < 64) {
            saved[nsaved].addr = d;
            memcpy(saved[nsaved].orig, (const void *)(uintptr_t)d, 0x20);
            nsaved++;
        }
        memcpy((void *)(uintptr_t)d, nd, 0x20);
    } else {
        memcpy(copybuf[i], nd, 0x20);
        x[1] = (uint64_t)(uintptr_t)copybuf[i];
    }
    static unsigned n;
    if (cfg_debug && n++ < 60)
        LOG("[rueda] set %d slot %d: type %u -> %s (desc %#llx, %s)\n", s, i, orig_type, PAGE2[i].name,
            (unsigned long long)d, cfg_mode == 1 ? "in place" : "copy");
    return 0;
}
