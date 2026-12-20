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
#define HEAP_FN 0x70002786a0ull  // (creates a heap: w0 the size, x1 -> {?, name})
#define SETSTATE_FN 0x70008b9320ull  // (a state machine changes state: x0 the machine, w1 the new state)
#define SKINCHK_FN 0x7000e3d1b0ull
#define SETSTYLE_FN 0x700103ea40ull
#define CHGSTYLE_FN 0x7001037540ull
#define APPLY_FN 0x70018ca930ull  // (a style button: x0 the editor's menu, its [+0x48] the editor; style = id - 0x59)
#define DIALOG_FN 0x70018dec90ull   // (the editor, while the "course will be reset" question is open: x0 the editor)
#define SKINREQ_FN 0x7000e3efb0ull  // (the style's models are asked for: x0 the skin manager)
static const uint64_t HOOKS[] = {0x70018c9280ull, 0x70018c9e30ull, APPLY_FN, FMT_FN, HEAP_FN, SETSTYLE_FN, DIALOG_FN,
                                 SKINREQ_FN};
static int applied;       // the variant the editor's style has now (0: the game's own style)
static int pending = -1;  // the variant of the style change under way (-1 none)
static int faked;         // 1 while the editor's current style is shown to it as 3D World's (4)
static int want_reload;   // the next ask for the style's models must load them again (same skin, other variant)
static DWORD spy_until;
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

// mods\<mod>\redirect.txt: when present, only the files it lists are redirected (enemies and items must also be
// inside the mod's Pack/WU_Model.pack: the game crashes on one that is only a loose file).
static int listed(int v, const char *name) {
    char p[512], line[256];
    snprintf(p, sizeof p, "mods\\%s\\redirect.txt", VAR_DIR[v]);
    FILE *f = fopen(p, "r");
    if (!f) return 1;
    int ok = 0;
    while (!ok && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] && !strcmp(line, name)) ok = 1;
    }
    fclose(f);
    return ok;
}

static int have_file(int v, const char *name) {  // name: "WW_Field_plain.Nin_NX_NVN.zs"
    if (!listed(v, name)) return 0;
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
    if (strncmp(fmt, "Model/", 6) || 1) return 0;  // (off: the files are swapped in place instead, see swap_to)
    if (!strcmp(fmt, "Model/%s_%s_%s%s.zs")) {  // x2 the style ("WU"), x3 x4 the parts, x5 the extension
        for (int k = 2; k <= 5; k++) if (!is_str(x[k])) return 0;
        if (strcmp((const char *)(uintptr_t)x[2], "WU")) return 0;
        snprintf(name, sizeof name, "%s_%s_%s%s.zs", VAR_PFX[v], (const char *)(uintptr_t)x[3],
                 (const char *)(uintptr_t)x[4], (const char *)(uintptr_t)x[5]);
        if (!have_file(v, name)) return 0;
        // loop guard: during a style change the game asked for the Wii ground again and again without end
        // (2026-12-20, cause not found yet). More than 6 asks for one ground in 3 s: that ground stays NSMBU's
        // for this session.
        static char bad[32][64]; static int nbad; static char last[64]; static DWORD t0; static int n;
        for (int i = 0; i < nbad; i++) if (!strcmp(bad[i], name)) return 0;
        DWORD now = GetTickCount();
        if (strcmp(last, name) || now - t0 > 3000) { snprintf(last, sizeof last, "%s", name); t0 = now; n = 0; }
        if (++n > 6) {
            if (nbad < 32) snprintf(bad[nbad++], 64, "%s", name);
            uint64_t f = x[29], r[4] = {0};
            for (int i = 0; i < 4 && guest_ptr(f); i++) { r[i] = R64(f + 8) - 0x7000000000ull; f = R64(f); }
            LOG("[estilos] %s asked again and again: left as NSMBU's (callers main+%#llx %#llx %#llx %#llx)\n", name,
                (unsigned long long)r[0], (unsigned long long)r[1], (unsigned long long)r[2], (unsigned long long)r[3]);
            return 0;
        }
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


// The style's models (Pack/WU_Model.pack, enemies...) are reloaded only when the loaded skin differs from the chosen
// one: NSMB Wii/DS are NSMBU inside, so going NSMBU <-> Wii kept the old enemies. The loaded skin is
// [*(main+0x2c57098) + 0x460] (written by the reload, main+0xe3d43c): marking it as another one makes the game reload.
static void force_skin_reload(void) {
    uint64_t o = R64(0x7002c57098ull);
    if (!guest_ptr(o)) return;
    uint32_t cur = R32(o + 0x460);
    (void)cur;  // (writing another value here did not make the game reload [2026-12-20]: unused for now)
    LOG("[estilos] skin reload forced (loaded skin %u)\n", cur);
}


// ---- the variant's files, swapped IN PLACE (2026-12-20)
// Loading "WW_..." names (above) made the game ask for the Wii ground again and again during a style change, and the
// Wii enemies added to the model pack did not fit in memory. Now the game keeps loading NSMBU's own names, and the
// files behind them are rewritten when the variant changes: mods\nsmb_wii\romfs\Model\WU_Field_<theme>[_D].zs and
// Pack\WU_Model.pack hold NSMBU's bytes (copied from extracted\romfs) or the Wii ones (Model\WW_Field_*.zs padded with
// a zstd skippable frame to the same size; fuentes\WU_Model_wii.pack, already the same size). The RomFS index is made
// at the game's start with these files' sizes, so the sizes never change; the game keeps them open, so they are
// overwritten in place (never replaced). A file missing at the start is created (from NSMBU's) for the next start.
static const char *const THEME[10] = {"plain", "underground", "castle", "water", "desert", "snow", "athletic", "woods",
                                      "airship", "hauntedhouse"};
#define ORIG "extracted\\romfs\\"

static long fsize(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return n;
}
static unsigned char *slurp(const char *p, long *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = *n > 0 ? malloc((size_t)*n) : NULL;
    if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) free(b), b = NULL;
    fclose(f);
    return b;
}
// writes src's bytes over dst (same size: zstd files are padded with a skippable frame); 1 done
static int put_over(const char *dst, const char *src, int zstd_pad) {
    long dn = fsize(dst), sn = 0;
    if (dn <= 0) return 0;
    unsigned char *b = slurp(src, &sn);
    if (!b) { LOG("[estilos] swap: cannot read %s\n", src); return 0; }
    if (sn != dn && !(zstd_pad && sn + 8 <= dn)) { LOG("[estilos] swap: %s is %ld bytes, %s %ld\n", src, sn, dst, dn); free(b); return 0; }
    FILE *f = fopen(dst, "r+b");
    if (!f) { LOG("[estilos] swap: cannot write %s (%lu)\n", dst, GetLastError()); free(b); return 0; }
    int ok = fwrite(b, 1, (size_t)sn, f) == (size_t)sn;
    if (ok && sn < dn) {
        unsigned char h[8] = {0x50, 0x2a, 0x4d, 0x18};
        uint32_t k = (uint32_t)(dn - sn - 8);
        memcpy(h + 4, &k, 4);
        ok = fwrite(h, 1, 8, f) == 8;
        static unsigned char zero[65536];
        for (long left = dn - sn - 8; ok && left > 0; left -= 65536)
            ok = fwrite(zero, 1, (size_t)(left < 65536 ? left : 65536), f) == (size_t)(left < 65536 ? left : 65536);
    }
    fclose(f);
    free(b);
    return ok;
}
static void copy_new(const char *dst, const char *src) {  // (a missing file: made for the next start)
    long n = 0;
    unsigned char *b = slurp(src, &n);
    if (!b) return;
    FILE *f = fopen(dst, "wb");
    if (f) fwrite(b, 1, (size_t)n, f), fclose(f);
    free(b);
    LOG("[estilos] swap: %s created (used from the next start)\n", dst);
}
static int swapped = -1;  // what the files hold now (-1 unknown)
static void swap_to(int v) {
    if (v == swapped) return;
    char dst[512], src[512];
    int n = 0, want = 0;
    const char *dir = VAR_DIR[v ? v : 1];  // (NSMBU's bytes go back into the Wii mod's files)
    if (!mod_on(dir)) return;
    for (int t = 0; t < 10; t++)
        for (int d = 0; d < 2; d++) {
            const char *sfx = d ? "_D" : "";
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Model\\WU_Field_%s%s.Nin_NX_NVN.zs", dir, THEME[t], sfx);
            char ww[96];
            snprintf(ww, sizeof ww, "WW_Field_%s%s.Nin_NX_NVN.zs", THEME[t], sfx);
            if (v && listed(v, ww)) snprintf(src, sizeof src, "mods\\%s\\romfs\\Model\\%s", dir, ww);
            else snprintf(src, sizeof src, ORIG "Model\\WU_Field_%s%s.Nin_NX_NVN.zs", THEME[t], sfx);
            if (fsize(dst) < 0) {
                snprintf(src, sizeof src, ORIG "Model\\WU_Field_%s%s.Nin_NX_NVN.zs", THEME[t], sfx);
                copy_new(dst, src);
                continue;
            }
            want++, n += put_over(dst, src, 1);
        }
    snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Pack\\WU_Model.pack", dir);
    if (v) snprintf(src, sizeof src, "mods\\%s\\fuentes\\WU_Model.pack", dir);
    else snprintf(src, sizeof src, ORIG "Pack\\WU_Model.pack");
    if (v && fsize(src) < 0) snprintf(src, sizeof src, ORIG "Pack\\WU_Model.pack");
    want++, n += put_over(dst, src, 0);
    swapped = v;
    LOG("[estilos] swap: files of %s written (%d of %d)\n", v == 1 ? "NSMB Wii" : v == 2 ? "NSMB DS" : "NSMBU", n, want);
}

__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    for (unsigned i = 0; i < sizeof HOOKS / sizeof HOOKS[0] && n < max; i++) out[n++] = HOOKS[i];
    return n;
}

__declspec(dllexport) void mod_init(void) {
    LOG("[estilos] loaded\n");
    swap_to(variant);
}

__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (addr == SETSTYLE_FN) {  // the editor's style change is done (w1 the new style): the variant's files go in
        int st = (int)x[1], v = st == 3 && pending > 0 ? pending : 0;
        LOG("[estilos] style %d set (variant %d)\n", st, v);
        swap_to(v);
        applied = variant = v;
        pending = -1, faked = 0;
        return 0;
    }
    if (addr == SKINREQ_FN) {
        if (want_reload) {  // (NSMBU <-> Wii: the same skin, so the game would keep the loaded models)
            W32(x[0] + 0x54, 0xffffffffu);
            uint64_t o = R64(0x7002c57098ull);
            if (guest_ptr(o)) W32(o + 0x460, 0xffffffffu);
            want_reload = 0;
            LOG("[estilos] the style's models will be loaded again\n");
        }
        return 0;
    }
    if (addr == DIALOG_FN) {  // "No" to the question: the editor's real style comes back
        if (!faked || !guest_ptr(x[0]) || R32(x[0] + 0x2e0) != 1) return 0;
        uint64_t g = R64(0x7002c52c20ull);
        if (!guest_ptr(g)) return 0;
        int n = (int)R32(g + 0x718), five = 0, eight = 0;
        uint64_t arr = R64(g + 0x720);
        for (int i = 0; i < n && i < 64 && guest_ptr(arr); i++) {
            uint64_t e = R64(arr + 8ull * i);
            if (!guest_ptr(e)) continue;
            uint32_t id = R32(e);
            five |= id == 5, eight |= id == 8;
        }
        if (five && !eight) {
            W32(x[0] + 0x16c4, 3);
            faked = 0, pending = -1, want_reload = 0, variant = applied;
            LOG("[estilos] style change cancelled\n");
        }
        return 0;
    }
    if (addr == SETSTATE_FN && GetTickCount() < spy_until && x[30] >= 0x7000f00000ull && x[30] < 0x7001100000ull) {
        LOG("[estilos] state %#llx -> %u (from main+%#llx) vt main+%#llx\n", (unsigned long long)x[0], (unsigned)x[1],
            (unsigned long long)(x[30] - 0x7000000000ull), guest_ptr(x[0]) ? (unsigned long long)(R64(x[0] - 0x10) - 0x7000000000ull) : 0ull);
    }
    if (addr == SETSTATE_FN) {  // (spy: the skin manager's states, to see what starts a reload)
        if (guest_ptr(x[0]) && R64(x[0] - 8) == 0x7002869bb8ull) {
            uint64_t o = x[0] - 8;
            LOG("[estilos] skinmgr %#llx state -> %u (from main+%#llx) target %d flag74 %u\n", (unsigned long long)o,
                (unsigned)x[1], (unsigned long long)(x[30] - 0x7000000000ull), (int)R32(o + 0x54), R32(o + 0x74) & 0xff);
        }
        return 0;
    }
    if (addr == SKINCHK_FN) {
        LOG("[estilos] skin check: flag74 %u target %d loaded %d\n", R32(x[0] + 0x74) & 0xff, (int)R32(x[0] + 0x54),
            guest_ptr(R64(0x7002c57098ull)) ? (int)R32(R64(0x7002c57098ull) + 0x460) : -9);
        return 0;
    }
    if (addr == HEAP_FN) {
        // the style's packs (Pack/WU_Model.pack...) and its decompressed models go to SkinResHeap (260 MB), the
        // models' instances to SkinModelInstanceHeap (256 MB); NSMBU fills them almost completely, so the Wii
        // enemies added to the pack overflow them (alloc null -> crash): both get 64 MB more
        const char *nm = guest_ptr(x[1]) && guest_ptr(R64(x[1] + 8)) ? (const char *)(uintptr_t)R64(x[1] + 8) : "?";
        uint32_t sz = (uint32_t)x[0];
        // (a bigger SkinModelInstanceHeap: the game did not start any more [2026-12-20]; sizes only logged now)
        if (sz >= 0x400000u) LOG("[estilos] heap %s %u MB -> %u MB\n", nm, sz >> 20, (uint32_t)x[0] >> 20);
        return 0;
    }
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
    if (addr == APPLY_FN) {
        // the editor changes style only when the chosen one differs from its current one ([editor+0x16c4]): NSMB
        // Wii/DS are NSMBU (3) inside, so NSMBU <-> Wii did nothing (old enemies kept). When the variant changes, the
        // current one is marked as another style, and the game does a real style change (models reloaded).
        uint32_t id2 = R32(ev + 0x10);
        if (id2 == 0xffffffffu) {  // (the Wii/DS button reaches this one too: same rewrite as below)
            int v = which_pane(R64(ev + 0x08));
            if (v) {
                W32(ev + 0x10, NSMBU_BTN);
                id2 = NSMBU_BTN;
                if (variant != v) LOG("[estilos] %s chosen (as NSMBU) at apply\n", v == 1 ? "NSMB Wii" : "NSMB DS");
                variant = v;
            }
        } else if (id2 >= 0x59 && id2 <= 0x5d && id2 != NSMBU_BTN && R32(ev + 0x14) == 5) {
            variant = 0;
        }
        uint64_t ed = R64(x[0] + 0x48);
        if (id2 >= 0x59 && id2 <= 0x5d || id2 == 0xffffffffu)
            LOG("[estilos] apply id %#x cur %d variant %d applied %d\n", id2, guest_ptr(ed) ? (int)R32(ed + 0x16c4) : -9, variant, applied);
        // An extra style (NSMB Wii/DS) is NSMBU (3) inside. Going to or from one, the editor is shown 3D World (4)
        // as its current style: it asks "the course will be reset" like for 3D World (different mechanics), clears the
        // course on Yes, and does a real style change (the models are loaded again: want_reload). The variant's files
        // go in when the change is done (SETSTYLE_FN); No puts the real style back (DIALOG_FN).
        if (id2 >= 0x59 && id2 <= 0x5d) {
            int target = id2 == NSMBU_BTN ? variant : 0;
            pending = target;
            if (target != applied && id2 != 0x5d && guest_ptr(ed) && R32(ed + 0x16c4) == 3) {
                W32(ed + 0x16c4, 4);
                faked = 1, want_reload = 1;
                LOG("[estilos] style change %d -> %d: asked like 3D World's\n", applied, target);
            }
        }
        return 0;
    }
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
