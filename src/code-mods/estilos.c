// Estilos NSMB Wii / NSMB DS: makes the two extra Game Style buttons (mods\nsmb_estilos: L_SkinListBtn_05 / _06) work.
//
// How the editor handles a style button [obs 2026-12-19, spy3]: the window posts an event to its handlers
// (main+0x18c9280, 0x18c9e30, 0x18ca930; x1 = the event): +0x08 the pressed pane, +0x10 the button's index in the
// window's table (L_SkinListBtn_00..04 = 0x59..0x5d; NSMBU 0x5c), -1 for a pane the table doesn't have (ours).
// Here: an event -1 from one of our two panes becomes NSMBU's (0x5c), so the game changes the style itself, and the
// chosen variant is kept (estilos_variant(): 0 none, 1 NSMB Wii, 2 NSMB DS) for the other mods.
// Log: mods-code\estilos.log
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define R64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define R32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define W32(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))
#define NSMBU_BTN 0x5c

#define FMT_FN 0x7000283100ull  // (SafeString printf: x0 the string, x1 the format, x2.. the arguments)
static const uint64_t HOOKS[] = {0x70018c9280ull, 0x70018c9e30ull, 0x70018ca930ull, FMT_FN};
static FILE *lg;
static int variant;              // 0 none, 1 Wii, 2 DS
static uint64_t pane_wii, pane_ds, pane_other[16];
static int n_other;

#define LOG(...) do { if (!lg) lg = fopen("mods-code\\estilos.log", "a"); \
                      if (lg) { fprintf(lg, __VA_ARGS__); fflush(lg); } } while (0)

static int guest_ptr(uint64_t p) { return p >= 0x7000000000ull && p < 0x7fffffffffffull; }

static int name_in(uint64_t obj) {
    const char *p = (const char *)(uintptr_t)obj;
    for (int k = 0; k + 16 <= 0x400; k++)
        if (p[k] == 'L' && !memcmp(p + k, "L_SkinListBtn_0", 15)) return p[k + 15] == '5' ? 1 : p[k + 15] == '6' ? 2 : -1;
    return 0;
}

// which of our panes is this (1 Wii, 2 DS, 0 neither): its name somewhere in its first 0x400 bytes
static int which_pane(uint64_t pane) {
    if (!guest_ptr(pane)) return 0;
    if (pane == pane_wii) return 1;
    if (pane == pane_ds) return 2;
    for (int i = 0; i < n_other; i++)
        if (pane_other[i] == pane) return 0;
    // the name is in the pane object or one pointer away from it (the event carries the button's controller)
    int found = name_in(pane);
    for (int k = 0; !found && k < 0x200; k += 8) {
        uint64_t q = R64(pane + k);
        if (guest_ptr(q) && (q & 7) == 0) found = name_in(q);
    }
    if (found == 1) {
        pane_wii = pane;
        LOG("[estilos] the NSMB Wii button is pane %#llx\n", (unsigned long long)pane);
    } else if (found == 2) {
        pane_ds = pane;
        LOG("[estilos] the NSMB DS button is pane %#llx\n", (unsigned long long)pane);
    } else {
        if (n_other < 16) pane_other[n_other++] = pane;
        LOG("[estilos] unknown button %#llx (name %s)\n", (unsigned long long)pane, found < 0 ? "another style" : "not found");
        found = 0;
    }
    return found;
}

__declspec(dllexport) int estilos_variant(void) { return variant; }
static int guest_ptr(uint64_t p);

// ---- own files for the variant: while NSMB Wii (DS) is chosen, a model the game opens as Model/WU_<rest> is opened as
// Model/WW_<rest> (WD_<rest>) when the mod nsmb_wii (nsmb_ds) has that file and is on in mods\mods.ini. Only the file's
// path changes: the names inside stay WU_..., so the game finds its model and textures in it as usual.
static const char *const VAR_DIR[3] = {NULL, "nsmb_wii", "nsmb_ds"};
static const char *const VAR_PFX[3] = {NULL, "WW", "WD"};

static int mod_on(const char *id) {
    FILE *f = fopen("mods\\mods.ini", "r");
    if (!f) return 0;
    char line[256];
    size_t n = strlen(id);
    int on = 0;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, id, n) && line[n] == '=' && line[n + 1] == '1') on = 1;
    fclose(f);
    return on;
}

static int have_file(int v, const char *name) {  // name: "WW_Field_plain.Nin_NX_NVN.zs"
    char p[512];
    snprintf(p, sizeof p, "mods\\%s\\romfs\\Model\\%s", VAR_DIR[v], name);
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) && mod_on(VAR_DIR[v]);
}

static char ring[64][256];
static volatile LONG ring_i;

static int is_str(uint64_t p) { return guest_ptr(p) || (p > 0x10000 && p < 0x7fffffffffffull); }

static int redirect(uint64_t *x) {
    int v = variant;
    if (!v || !is_str(x[1])) return 0;
    const char *fmt = (const char *)(uintptr_t)x[1];
    char name[300];
    // the block/coin animations come from Pack/WU_FieldAnime_<kind>.pack only (a Model/ path outside it crashes):
    // the whole pack is swapped for Pack/WW_FieldAnime_<kind>.pack (same names inside, Wii pictures)
    if (!strcmp(fmt, "Pack/%s_FieldAnime_%s.pack")) {
        // (off: the game swaps this pack in place when the style/theme changes, and a swap between our pack and
        // NSMBU's crashed it twice [2026-12-19]; the animated blocks stay NSMBU's until that is handled)
        if (1) return 0;
        if (!is_str(x[2]) || !is_str(x[3]) || strcmp((const char *)(uintptr_t)x[2], "WU")) return 0;
        char p[512];
        snprintf(name, sizeof name, "%s_FieldAnime_%s.pack", VAR_PFX[v], (const char *)(uintptr_t)x[3]);
        snprintf(p, sizeof p, "mods\\%s\\romfs\\Pack\\%s", VAR_DIR[v], name);
        DWORD a = GetFileAttributesA(p);
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY) || !mod_on(VAR_DIR[v])) return 0;
        x[2] = (uint64_t)(uintptr_t)VAR_PFX[v];
        LOG("[estilos] Pack/%s\n", name);
        return 1;
    }
    if (strncmp(fmt, "Model/", 6)) return 0;
    if (!strcmp(fmt, "Model/%s_%s_%s%s.zs")) {  // x2 the style ("WU"), x3 x4 the parts, x5 the extension
        for (int k = 2; k <= 5; k++) if (!is_str(x[k])) return 0;
        if (strcmp((const char *)(uintptr_t)x[2], "WU")) return 0;
        snprintf(name, sizeof name, "%s_%s_%s%s.zs", VAR_PFX[v], (const char *)(uintptr_t)x[3],
                 (const char *)(uintptr_t)x[4], (const char *)(uintptr_t)x[5]);
        if (!have_file(v, name)) return 0;
        x[2] = (uint64_t)(uintptr_t)VAR_PFX[v];
    } else if (!strcmp(fmt, "Model/%s%s.zs")) {  // x2 the name ("WU_..."), x3 the extension
        if (!is_str(x[2]) || !is_str(x[3])) return 0;
        const char *n = (const char *)(uintptr_t)x[2];
        if (strncmp(n, "WU_", 3) || strstr(n, "_anime_")) return 0;  // (anime: only from its pack, see below)
        snprintf(name, sizeof name, "%s_%s%s.zs", VAR_PFX[v], n + 3, (const char *)(uintptr_t)x[3]);
        if (!have_file(v, name)) return 0;
        char *r = ring[InterlockedIncrement(&ring_i) & 63];
        snprintf(r, sizeof ring[0], "%s_%s", VAR_PFX[v], n + 3);
        x[2] = (uint64_t)(uintptr_t)r;
    } else {
        return 0;
    }
    LOG("[estilos] Model/%s\n", name);
    return 1;
}


__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    for (unsigned i = 0; i < sizeof HOOKS / sizeof HOOKS[0] && n < max; i++) out[n++] = HOOKS[i];
    return n;
}

__declspec(dllexport) void mod_init(void) { LOG("[estilos] loaded\n"); }

__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (addr == FMT_FN) {
        static volatile LONG seen;
        if (!redirect(x) && variant && is_str(x[1]) && (!strncmp((const char *)(uintptr_t)x[1], "Model/", 6) ||
                                                         !strncmp((const char *)(uintptr_t)x[1], "Pack/", 5)) &&
            is_str(x[2]) && InterlockedIncrement(&seen) < 400)
            LOG("[estilos] (as is) %s  %s\n", (const char *)(uintptr_t)x[1], (const char *)(uintptr_t)x[2]);
        return 0;
    }
    uint64_t ev = x[1];
    if (!guest_ptr(ev)) return 0;
    uint32_t id = R32(ev + 0x10);
    if (id == 0xffffffffu) {
        int v = which_pane(R64(ev + 0x08));
        if (v) {
            W32(ev + 0x10, NSMBU_BTN);
            if (variant != v) LOG("[estilos] %s chosen (as NSMBU) at main+%#llx\n", v == 1 ? "NSMB Wii" : "NSMB DS",
                                  (unsigned long long)(addr - 0x7000000000ull));
            variant = v;
        }
    } else if (id >= 0x59 && id <= 0x5d && R32(ev + 0x14) == 5) {  // (a normal style button, its first event)
        if (variant) LOG("[estilos] a normal style button (%#x): variant off\n", id);
        variant = 0;
    }
    return 0;
}
