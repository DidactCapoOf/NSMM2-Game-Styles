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
#define COMMIT_FN 0x70018de1d0ull  // (the editor reads its requests ([+0x2f0] bits) when idle: x0 the editor)
#define W64(a, v) (*(volatile uint64_t *)(uintptr_t)(a) = (uint64_t)(v))
#define HILITE_FN 0x70018caea0ull
// (2026-12-24, enfoque 3: the editor's side panel and the Game Style menu's NSMBU button show the same texture,
// WU_Lyt_Logo_00 (loaded at boot from StaticModel.pack). With NSMB Wii active texturas.bin writes the Wii logo into it
// again, so the side panel shows NSMB Wii; the menu's NSMBU button is pointed, once, when the menu builds its buttons
// (main+0x8b15f0(holder, tex) from main+0x18c8db4, LR main+0x18c8db8), at NSMB_LogoU_00^c: a copy of NSMBU's own logo
// added to Edit_LeftParts_00's __Combined.bntx (LayoutEdit.pack), so that button always shows NSMBU.)
// (2026-12-25: that copy has no descriptor slot in the log, so it is only used if it ever has one: see logo_scan.)
#define LOGOSET_FN 0x70008b15f0ull
#define LOGOSET_MENU_U_LR 0x70018c8db8ull
#define MENUCLOSE_FN 0x70018c7c10ull  // (the style menu closes: the last thing APPLY_FN calls; x0 the menu)
#define UISTYLE_FN 0x70018f5c20ull    // (the editor's panels take the new style: x0 the editor, x1 -> the style)
#define SELECT_FN 0x70018d8b80ull     // (the selection frame goes to a style's button: x0 the window, w1 the style)
#define FINDSLOT_FN 0x70017b9e10ull   // (a ground/background/block pack is looked for by name in its cache: x0, x1)
#define SKIN_COMMIT_LR 0x7000e3ee20ull  // (SETSTATE_FN from the end of the skin manager's state 8: all loaded, shown)
static const uint64_t HOOKS[] = {HILITE_FN, 0x70018c9280ull, 0x70018c9e30ull, APPLY_FN, FMT_FN, HEAP_FN, SETSTYLE_FN, DIALOG_FN,
                                 COMMIT_FN, LOGOSET_FN, MENUCLOSE_FN, UISTYLE_FN, SELECT_FN, SKINCHK_FN, SETSTATE_FN, FINDSLOT_FN};
// Going to or from an extra style (NSMB Wii/DS, which are NSMBU inside) is done as two real style changes: first to
// 3D World (the game asks "the course will be reset" and clears it, like for 3D World, and everything is unloaded),
// then, by itself, from 3D World to the style asked for, with the variant's files in place (everything loads again).
// (2026-12-25, notas/estilos4.md: WITHOUT CLEARING THE COURSE. The above goes through 3D World only because NSMBU,
// NSMB Wii and NSMB DS are all style 3 and the game does not reload a style that is already loaded. What the code
// says (main.bin): the course is only cleared, and the question only asked, when one of the two styles is 3D World;
// and in the course's own style change (main+0x1037c70) old == new skips the clearing AND the conversion of the
// pieces (main+0x1038790). So with estilos_sin_borrar=1 (smm2mods.ini, the default):
//   1. APPLY_FN sees another "current style" for the length of the call, so the game asks itself for a change 3 -> 3
//      (the editor's state 8, no question); the course keeps its pieces as they are.
//   2. The skin manager (main+0x2869bb8) is made to load SMW first (its own target, +0x54, at its state 2: the course
//      knows nothing of it) and, when SMW is shown, NSMBU again: two ordinary loads. SMW is needed because the
//      ground, the background and the blocks are kept in caches of two (one shown, one loading): the copy on screen
//      can only be thrown away when another one is shown.
//   3. Before NSMBU is loaded, the old WU_ entries of those caches are marked, and each one is thrown away when the
//      game looks for its name: without that the game finds the ground of the other variant there and keeps it (it
//      happened through 3D World too, log of 2026-12-25).
// From SMB1/SMB3/SMW to a variant, or back, one ordinary change is enough (the pieces are converted as always).)
static int opt_keep = 1;     // estilos_sin_borrar
static int keep_bad;         // this session the way above did not work: through 3D World
static int nb;               // 0 none, 1 asked, 2 style set (waiting for the skin manager), 3 loading SMW, 4 SMW shown
                             // (waiting for the screen), 5 loading NSMBU again
static int nb_v, nb_prev, nb_idle, nb_hold;
static ULONGLONG nb_at, nb_t0;
static uint64_t nb_ed;       // the editor whose "current style" is a false one for the length of APPLY_FN
static int fields_v = -1;    // the variant of the WU_ entries in the caches (-1 unknown)
static int stale_n, cap_fixed;  // (see forget_fields: marked entries; a cache left with room for one)
static int applied;          // the variant of the editor's style now (0: the game's own style)
static int pending = -1;     // the variant of the style change under way (-1 none)
static int via3d;            // 1: the change under way is the first step (to 3D World)
static int final_style = -1, final_variant;  // the second step
static int second_ready;     // the first step is done: the second can be asked for
static int seen_commit;
static FILE *lg;
static int variant;              // 0 none, 1 Wii, 2 DS
static uint64_t pane_wii, pane_ds, pane_other[16];
static int n_other;

// (2026-12-24 perf v2: the log had no cap (1.9 MB) and was flushed at every line, also from the game's thread during
// loads: now a file over 8 MB is moved to estilos.old.log when opened, and lines are flushed at most every 500 ms)
static ULONGLONG lg_flushed;
static FILE *lg_open(void) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExA("mods-code\\estilos.log", GetFileExInfoStandard, &fa) && (fa.nFileSizeHigh || fa.nFileSizeLow > (8u << 20)))
        MoveFileExA("mods-code\\estilos.log", "mods-code\\estilos.old.log", MOVEFILE_REPLACE_EXISTING);
    return fopen("mods-code\\estilos.log", "a");
}
#define LOG(...) do { if (!lg) lg = lg_open(); \
                      if (lg) { fprintf(lg, __VA_ARGS__); ULONGLONG lg_t_ = GetTickCount64(); \
                                if (lg_t_ - lg_flushed >= 500) { fflush(lg); lg_flushed = lg_t_; } } } while (0)
#define LOG_FLUSH() do { if (lg) fflush(lg), lg_flushed = GetTickCount64(); } while (0)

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

// (2026-12-25) NSMB DS stage 1: the DS button is on when the DS ground for the grassland is there
static int ds_ready(void) {
    DWORD a = GetFileAttributesA("mods\\nsmb_ds\\romfs\\Model\\WD_Field_plain.Nin_NX_NVN.zs");
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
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
// ---- (2026-12-24 perf v2) every style change rewrote ~30 MB of Field/DV/pack files on the game's thread and ~200 MB
// of music streams on the other, even when they already held those bytes (NSMBU -> 3D World -> Wii, a Play/Make...).
// Now each file written is remembered (mods-code\estilos_firmas.txt: dst, src, sizes and times): when neither file
// changed since, nothing is read or written. A file not in the list is compared once (read, not written if equal).
typedef struct { char dst[160], src[160]; long long ssz, smt, dsz, dmt; } Sig;
static Sig sigs[320];
static int nsig, sig_loaded, sig_dirty, sig_init;
static CRITICAL_SECTION sig_cs;
static long long put_skipped, put_written, put_compared;  // (counters for the log)
#define SIG_FILE "mods-code\\estilos_firmas.txt"
static int fattr(const char *p, long long *sz, long long *mt) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(p, GetFileExInfoStandard, &fa)) return 0;
    *sz = ((long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    *mt = ((long long)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
    return 1;
}
static void sig_lock(void) {
    if (!sig_init) InitializeCriticalSection(&sig_cs), sig_init = 1;  // (first use: mod_init, before any thread)
    EnterCriticalSection(&sig_cs);
    if (!sig_loaded) {
        sig_loaded = 1;
        FILE *f = fopen(SIG_FILE, "r");
        char line[512];
        while (f && nsig < (int)(sizeof sigs / sizeof sigs[0]) && fgets(line, sizeof line, f)) {
            Sig *g = &sigs[nsig];
            if (sscanf(line, "%159[^|]|%159[^|]|%lld|%lld|%lld|%lld", g->dst, g->src, &g->ssz, &g->smt, &g->dsz, &g->dmt) == 6) nsig++;
        }
        if (f) fclose(f);
    }
}
static Sig *sig_find(const char *dst) {
    for (int i = 0; i < nsig; i++) if (!strcmp(sigs[i].dst, dst)) return &sigs[i];
    return NULL;
}
static int sig_same(const char *dst, const char *src) {  // (1: dst holds src's bytes, known without reading)
    long long ssz, smt, dsz, dmt;
    if (!fattr(src, &ssz, &smt) || !fattr(dst, &dsz, &dmt)) return 0;
    sig_lock();
    Sig *g = sig_find(dst);
    int same = g && !strcmp(g->src, src) && g->ssz == ssz && g->smt == smt && g->dsz == dsz && g->dmt == dmt;
    LeaveCriticalSection(&sig_cs);
    return same;
}
static void sig_set(const char *dst, const char *src) {
    long long ssz, smt, dsz, dmt;
    if (strlen(dst) >= 160 || strlen(src) >= 160 || !fattr(src, &ssz, &smt) || !fattr(dst, &dsz, &dmt)) return;
    sig_lock();
    Sig *g = sig_find(dst);
    if (!g && nsig < (int)(sizeof sigs / sizeof sigs[0])) g = &sigs[nsig++], strcpy(g->dst, dst);
    if (g) strcpy(g->src, src), g->ssz = ssz, g->smt = smt, g->dsz = dsz, g->dmt = dmt, sig_dirty = 1;
    LeaveCriticalSection(&sig_cs);
}
static void sig_save(void) {
    sig_lock();
    if (sig_dirty) {
        FILE *f = fopen(SIG_FILE, "w");
        for (int i = 0; f && i < nsig; i++)
            fprintf(f, "%s|%s|%lld|%lld|%lld|%lld\n", sigs[i].dst, sigs[i].src, sigs[i].ssz, sigs[i].smt, sigs[i].dsz, sigs[i].dmt);
        if (f) fclose(f), sig_dirty = 0;
    }
    LeaveCriticalSection(&sig_cs);
}
// does dst already hold src's bytes (+ the padding put_over writes)? read once, nothing written
static int same_bytes(const char *dst, const unsigned char *b, long sn, long dn, int zstd_pad) {
    FILE *f = fopen(dst, "rb");
    if (!f) return 0;
    unsigned char *d = malloc((size_t)(sn + 8 > dn ? dn : sn + 8));
    long want = sn + 8 > dn ? dn : sn + 8;
    int same = d && fread(d, 1, (size_t)want, f) == (size_t)want && !memcmp(d, b, (size_t)sn);
    if (same && sn < dn && zstd_pad == 1) {  // (the skippable frame's header right after the data)
        uint32_t m, k; memcpy(&m, d + sn, 4), memcpy(&k, d + sn + 4, 4);
        same = m == 0x184D2A50u && k == (uint32_t)(dn - sn - 8);
    }
    free(d), fclose(f);
    return same;
}
// writes src's bytes over dst (same size: zstd files are padded with a skippable frame); 1 done
static int put_over(const char *dst, const char *src, int zstd_pad) {
    if (sig_same(dst, src)) { put_skipped++; return 1; }  // (perf v2: already there)
    long dn = fsize(dst), sn = 0;
    if (dn <= 0) return 0;
    unsigned char *b = slurp(src, &sn);
    if (!b) { LOG("[estilos] swap: cannot read %s\n", src); return 0; }
    if (sn != dn && !(zstd_pad && sn + 8 <= dn) && !(zstd_pad == 2 && sn <= dn)) { LOG("[estilos] swap: %s is %ld bytes, %s %ld\n", src, sn, dst, dn); free(b); return 0; }
    put_compared++;
    if (same_bytes(dst, b, sn, dn, zstd_pad)) { free(b); sig_set(dst, src); put_skipped++; return 1; }
    FILE *f = fopen(dst, "r+b");
    if (!f) { LOG("[estilos] swap: cannot write %s (%lu)\n", dst, GetLastError()); free(b); return 0; }
    int ok = fwrite(b, 1, (size_t)sn, f) == (size_t)sn;
    if (ok && sn < dn && zstd_pad == 2) {  // (plain zeros after the data: a music stream's tail is not read)
        static unsigned char z0[65536];
        for (long left = dn - sn; ok && left > 0; left -= 65536)
            ok = fwrite(z0, 1, (size_t)(left < 65536 ? left : 65536), f) == (size_t)(left < 65536 ? left : 65536);
    } else if (ok && sn < dn) {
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
    if (ok) sig_set(dst, src), put_written++;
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
// ---- music (2026-12-20): each world's NSMB Wii music in place of NSMBU's, the same way. A stream file is read from
// the disk while it plays, so its file (made at least as big as both versions: the rest is zeros) is rewritten; the
// first 0.3 s of each one are also kept in the music bank CourseSceneBGM_WU.bars, loaded once at boot from
// StaticHighFreqSound.pack and kept in memory: that copy is found in the game's memory and rewritten too (with
// fuentes\CourseSceneBGM_WU_wii.bars or _orig.bars, the same size). fuentes\musica.txt: "<stream name> <size>".
#define STREAM_DIR "Sound\\Resource\\Stream\\"
static unsigned char *bars_mem[8];  // (every copy of the bank in the game's memory: the pack's and the sound
static int bars_n;                  //  system's own; 2026-12-22: patching only the first left the music garbled)
static long bars_len;
static int find_bars(const unsigned char *a, const unsigned char *b, long len, unsigned char **out, int max) {
    MEMORY_BASIC_INFORMATION mi; int k = 0;
    uint32_t m0; memcpy(&m0, a, 4);
    for (uint64_t ad = 0x7000000000ull; ad < 0x7800000000ull && k < max; ad += mi.RegionSize) {
        if (!VirtualQuery((void *)(uintptr_t)ad, &mi, sizeof mi)) break;
        if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)))
            continue;
        const unsigned char *p = (const unsigned char *)mi.BaseAddress, *end = p + mi.RegionSize;
        for (const unsigned char *q = p; q + len <= end && k < max; q += 4)  // (4-byte aligned at least)
            if (*(const uint32_t *)q == m0 && !memcmp(q, a, 0x40) &&
                (!memcmp(q, a, (size_t)len) || (b && !memcmp(q, b, (size_t)len))))
                out[k++] = (unsigned char *)q;
    }
    return k;
}
static int made_after_start(const char *path) {  // (a file made since the game started is not in its file list yet)
    WIN32_FILE_ATTRIBUTE_DATA fa; FILETIME c, e, k, u;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fa) || !GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 1;
    return CompareFileTime(&fa.ftCreationTime, &c) > 0;
}
static void ps_mus_find(const char *dir);
static int ps_mus_ready(void);
static void ps_mus_write(int v, const char *dir);
static volatile LONG bg_files_only;  // (the game was just started again: its memory is new, only the files count)
static int bg_fonly;                 // (the same, taken by the thread for this turn)
static int music_to(int v, const char *dir) {  // (-> 1: the Wii music asked but the bank is not loaded yet)
    char man[512], dst[512], src[512], line[256];
    snprintf(man, sizeof man, "mods\\%s\\fuentes\\musica.txt", dir);
    FILE *f = fopen(man, "r");
    if (!f) return 0;
    int deferred = 0, fonly = bg_fonly;

    static const char *mk[] = {"Sound", "Sound\\Resource", "Sound\\Resource\\Stream"};
    for (int i = 0; i < 3; i++) {
        snprintf(dst, sizeof dst, "mods\\%s\\romfs\\%s", dir, mk[i]);
        CreateDirectoryA(dst, NULL);
    }
    {   // (the bank: every copy in memory. 2026-12-22: the game keeps two, the pack's and the sound system's own
        // (page-aligned, some bytes changed at load), and plays from the second: only the changed ranges are
        // written now, found by anchors like the textures (fuentes\banco_musica.bin))
        if (!fonly) ps_mus_find(dir);
    }
    if (v && !ps_mus_ready()) {
        { LOG("[estilos] music: the bank is not in memory yet, NSMBU's music kept for now\n"); v = 0; deferred = 1; }
    }
    {   // (any stream file not ready for this start (new, too small, made since): NSMBU's music this time)
        int notready = 0;
        while (fgets(line, sizeof line, f)) {
            char name[160]; long size = 0;
            if (sscanf(line, "%159s %ld", name, &size) != 2) continue;
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\" STREAM_DIR "%s.bwav", dir, name);
            long fs_ = fsize(dst);
            if (fs_ < size || made_after_start(dst)) notready++;
        }
        rewind(f);
        if (v && notready) { LOG("[estilos] music: %d stream files not ready until the next start, NSMBU's music kept\n", notready); v = 0; }
    }
    int n = 0, want = 0, fresh = 0;
    while (fgets(line, sizeof line, f)) {
        char name[160]; long size = 0;
        if (sscanf(line, "%159s %ld", name, &size) != 2) continue;
        snprintf(dst, sizeof dst, "mods\\%s\\romfs\\" STREAM_DIR "%s.bwav", dir, name);
        if (v) snprintf(src, sizeof src, "mods\\%s\\fuentes\\Stream\\%s.bwav", dir, name);
        else snprintf(src, sizeof src, ORIG STREAM_DIR "%s.bwav", name);
        if (fsize(dst) < 0) {  // (made for the next start: NSMBU's stream and zeros up to the size)
            char org[512]; long on = 0;
            snprintf(org, sizeof org, ORIG STREAM_DIR "%s.bwav", name);
            unsigned char *b = slurp(org, &on);
            FILE *o = b ? fopen(dst, "wb") : NULL;
            if (o) {
                fwrite(b, 1, (size_t)on, o);
                static unsigned char z1[65536];
                for (long left = size - on; left > 0; left -= 65536) fwrite(z1, 1, (size_t)(left < 65536 ? left : 65536), o);
                fclose(o);
            }
            free(b);
            fresh++;
            continue;
        }
        if (fsize(dst) < size) {  // (a bigger track than when the file was made: made again, NSMBU's stream and
            char org[512]; long on = 0;  // zeros up to the new size, used from the next start)
            snprintf(org, sizeof org, ORIG STREAM_DIR "%s.bwav", name);
            unsigned char *b = slurp(org, &on);
            FILE *o = b ? fopen(dst, "wb") : NULL;
            if (o) {
                fwrite(b, 1, (size_t)on, o);
                static unsigned char z2[65536];
                for (long left = size - on; left > 0; left -= 65536) fwrite(z2, 1, (size_t)(left < 65536 ? left : 65536), o);
                fclose(o);
            }
            free(b);
            fresh++;
            continue;
        }
        if (made_after_start(dst)) { fresh++; continue; }
        want++, n += put_over(dst, src, 2);
    }
    fclose(f);
    // the bank in memory
    long ol = 0, wl = 0;
    snprintf(src, sizeof src, "mods\\%s\\fuentes\\CourseSceneBGM_WU_orig.bars", dir);
    unsigned char *ob = slurp(src, &ol);
    snprintf(src, sizeof src, "mods\\%s\\fuentes\\CourseSceneBGM_WU_wii.bars", dir);
    unsigned char *wb = slurp(src, &wl);
    if (fresh) LOG("[estilos] music: %d stream files made now, they count from the next start\n", fresh);
    if (!fonly && (!v || (!fresh && n == want))) ps_mus_write(v, dir);
    free(ob), free(wb);
    LOG("[estilos] music of %s written (%d of %d)\n", v ? "NSMB Wii" : "NSMBU", n, want);
    return deferred;
}


// ---- textures loaded once at boot (palette icons, the style logo: StaticModel.pack): fuentes\texturas.bin (tools/
// texpatch.py) holds their NSMBU and NSMB Wii bytes; they are found in the game's memory by a unique anchor and the
// look of the variant is written over them (the recomp uploads textures again when their memory changes).
// The same for the models: WU_Model.pack is read whole at boot and kept in memory (changing its file later did
// nothing: the Super Acorn kept its look, 2026-12-20), so fuentes\modelos.bin (tools/pack_inplace.py: the Wii pack
// with the original's exact layout) is written over that copy, before the style's models are made.
typedef struct { uint8_t *o, *n; uint32_t len, aoff, alen; uint8_t *at[4]; int nat, last; } TexPatch;
typedef struct {
    const char *file, *what;
    TexPatch *tp;
    int ntp, searched;  // (ntp -1: not read yet)
    uint8_t *data;
    int full_max, nfull;  // (full_max > 0: at most that many searches of the whole memory per start of the game)
} PatchSet;
static PatchSet ps_tex = {"texturas.bin", "textures", NULL, -1, 0, NULL};
static PatchSet ps_mod = {"modelos.bin", "models", NULL, -1, 0, NULL};
// (2026-12-25, NSMB DS stage 2: mods\nsmb_ds\fuentes\modelos_ds.bin, tools/ds_enemy.py: the DS enemies (Goomba,
// Piranha Plant) over the same copy of WU_Model.pack. Its "original" bytes are NSMBU's, like modelos.bin's, so the
// Wii set is put back to NSMBU before the DS one is written, and the DS one put back before the Wii one.)
static PatchSet ps_mod_ds = {"modelos_ds.bin", "DS models", NULL, -1, 0, NULL};
static void ps_load(PatchSet *ps, const char *dir) {
    char path[512]; long sz = 0;
    snprintf(path, sizeof path, "mods\\%s\\fuentes\\%s", dir, ps->file);
    ps->data = slurp(path, &sz);
    ps->ntp = 0;
    if (!ps->data || sz < 8 || memcmp(ps->data, "WTEX", 4)) return;
    uint32_t cnt; memcpy(&cnt, ps->data + 4, 4);
    if (cnt > 4096) return;
    ps->tp = calloc(cnt ? cnt : 1, sizeof(TexPatch));
    long o = 8;
    for (uint32_t i = 0; i < cnt && o + 12 <= sz; i++) {
        TexPatch *t = &ps->tp[ps->ntp];
        memcpy(&t->len, ps->data + o, 4), memcpy(&t->aoff, ps->data + o + 4, 4), memcpy(&t->alen, ps->data + o + 8, 4);
        o += 12;
        if (o + 2 * (long)t->len > sz || t->aoff + t->alen > t->len || t->alen < 8) break;
        t->o = ps->data + o, t->n = ps->data + o + t->len, t->nat = 0;
        o += 2 * t->len;
        ps->ntp++;
    }
}
// ---- (2026-12-24 perf v2) the search: it went over all the game's committed memory (several GB, 16 bytes at a
// time) for each set (textures, models, music bank) at every change while one piece was missing, and the models' one
// runs on the game's thread (the 3-8 s freezes Diego saw). Now the 16 MB blocks where copies were found before are
// searched first (the game puts its packs at the same places, also after "Restart the Game"), and the whole memory
// only when fewer copies turn up there than the last full search found.
#define BLK_SHIFT 24
#define BLK_COUNT 2048  // (0x7000000000..0x7800000000 in 16 MB blocks)
static uint16_t hint_blk[256];
static int nhint;
static CRITICAL_SECTION hint_cs;
static int hint_init;
static void hint_add(const uint8_t *a) {
    uint64_t x = (uint64_t)(uintptr_t)a;
    if (x < 0x7000000000ull || x >= 0x7800000000ull) return;
    uint16_t b = (uint16_t)((x - 0x7000000000ull) >> BLK_SHIFT);
    EnterCriticalSection(&hint_cs);
    int have = 0;
    for (int i = 0; i < nhint; i++) have |= hint_blk[i] == b;
    if (!have && nhint < 256) hint_blk[nhint++] = b;
    LeaveCriticalSection(&hint_cs);
}
// (the hints and each set's number of copies are kept in mods-code\estilos_pistas.txt, so the first search after the
// game or this mod starts again can also be a short one)
#define HINT_FILE "mods-code\\estilos_pistas.txt"
static char hint_set[8][24];
static int hint_total[8], nhset;
static int *hint_total_of(const char *what) {
    for (int i = 0; i < nhset; i++) if (!strcmp(hint_set[i], what)) return &hint_total[i];
    if (nhset >= 8 || strlen(what) >= 24) return NULL;
    strcpy(hint_set[nhset], what), hint_total[nhset] = 0;
    return &hint_total[nhset++];
}
static void hint_load(void) {
    FILE *f = fopen(HINT_FILE, "r");
    char line[128], name[64]; int a, b;
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, "H %d", &a) == 1 && a >= 0 && a < BLK_COUNT && nhint < 256) hint_blk[nhint++] = (uint16_t)a;
        else if (sscanf(line, "T %d %63[^\n]", &b, name) == 2) { int *t = hint_total_of(name); if (t) *t = b; }
    }
    if (f) fclose(f);
}
static void hint_save(void) {
    EnterCriticalSection(&hint_cs);
    FILE *f = fopen(HINT_FILE, "w");
    for (int i = 0; f && i < nhint; i++) fprintf(f, "H %d\n", hint_blk[i]);
    for (int i = 0; f && i < nhset; i++) fprintf(f, "T %d %s\n", hint_total[i], hint_set[i]);
    if (f) fclose(f);
    LeaveCriticalSection(&hint_cs);
}
typedef struct { int16_t *head, *next; int found; uint64_t scanned; } Finder;
static void scan_range(PatchSet *ps, Finder *fd, uint64_t lo, uint64_t hi) {
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t a = lo; a < hi; a += mi.RegionSize) {
        if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi) || !mi.RegionSize) break;
        uint8_t *p = (uint8_t *)mi.BaseAddress, *end = p + mi.RegionSize;
        if ((uint64_t)(uintptr_t)p < a) mi.RegionSize -= a - (uint64_t)(uintptr_t)p, p = (uint8_t *)(uintptr_t)a;  // (from a on)
        if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)))
            continue;
        uint8_t *rbase = (uint8_t *)mi.BaseAddress;  // (the copy must lie inside this region)
        uint8_t *qlo = p, *qhi = end;
        if ((uint64_t)(uintptr_t)qhi > hi) qhi = (uint8_t *)(uintptr_t)hi;
        fd->scanned += (uint64_t)(qhi - qlo);
        for (uint8_t *q = (uint8_t *)(((uintptr_t)qlo + 15) & ~(uintptr_t)15); q + 64 <= qhi; q += 16) {
            uint64_t k = *(const uint64_t *)q;
            uint32_t h = (uint32_t)((k ^ (k >> 29) ^ (k >> 47)) & 0xffff);
            for (int j = fd->head[h]; j >= 0; j = fd->next[j]) {
                TexPatch *t = &ps->tp[j >> 1];
                uint8_t *base = q - t->aoff;
                if (base + t->len > end || t->nat >= 4) continue;
                if (memcmp(q, t->o + t->aoff, t->alen) && memcmp(q, t->n + t->aoff, t->alen)) continue;
                if (base < rbase) {  // (the search began inside this region, at a block's start: is base readable?)
                    MEMORY_BASIC_INFORMATION m2;
                    if (!VirtualQuery(base, &m2, sizeof m2) || m2.State != MEM_COMMIT ||
                        (m2.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
                        !(m2.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)) ||
                        (uint8_t *)m2.BaseAddress + m2.RegionSize < q)
                        continue;
                }
                if (memcmp(base, t->o, t->len) && memcmp(base, t->n, t->len)) continue;
                int dup = 0;
                for (int k2 = 0; k2 < t->nat; k2++) dup |= t->at[k2] == base;
                if (!dup) t->at[t->nat++] = base, fd->found++, hint_add(base), hint_add(base + t->len - 1);
            }
        }
        if ((uint64_t)(uintptr_t)end >= hi) break;
    }
}
static void ps_find(PatchSet *ps) {
    // (each patch twice in the table: by its NSMBU anchor and by its Wii one, the memory may hold either look)
    if (!hint_init) InitializeCriticalSection(&hint_cs), hint_init = 1, hint_load();  // (normally done in mod_init)
    Finder fd = {0};
    fd.head = malloc(sizeof(int16_t) * 65536);  // (not static: textures and models may be searched at once)
    fd.next = malloc(sizeof(int16_t) * 2 * ps->ntp);
    if (!fd.next || !fd.head) { free(fd.next), free(fd.head); return; }
    memset(fd.head, -1, sizeof(int16_t) * 65536);
    for (int j = 0; j < 2 * ps->ntp; j++) {
        TexPatch *t = &ps->tp[j >> 1];
        uint64_t k; memcpy(&k, ((j & 1) ? t->n : t->o) + t->aoff, 8);
        uint32_t h = (uint32_t)((k ^ (k >> 29) ^ (k >> 47)) & 0xffff);
        fd.next[j] = fd.head[h], fd.head[h] = (int16_t)j;
    }
    ULONGLONG t0 = GetTickCount64();
    uint8_t *seen = calloc(BLK_COUNT, 1);
    int full = 0, enough = 0, last_any = 0;
    if (seen) {  // first the hinted blocks and their neighbours
        uint16_t hb[256]; int nh;
        EnterCriticalSection(&hint_cs);
        nh = nhint, memcpy(hb, hint_blk, sizeof(uint16_t) * (size_t)nh);
        LeaveCriticalSection(&hint_cs);
        for (int i = 0; i < nh; i++)
            for (int d = -1; d <= 1; d++) {
                int b = hb[i] + d;
                if (b < 0 || b >= BLK_COUNT || seen[b]) continue;
                seen[b] = 1;
                uint64_t lo = 0x7000000000ull + ((uint64_t)b << BLK_SHIFT);
                scan_range(ps, &fd, lo, lo + (1ull << BLK_SHIFT));
            }
        enough = 1;  // (as many copies of every piece as the last full search found, and at least one)
        for (int i = 0; i < ps->ntp; i++) {
            TexPatch *t = &ps->tp[i];
            last_any |= t->last > 0;
            if (t->nat < (t->last > 0 ? t->last : 1)) enough = 0;
        }
        if (!last_any) {  // (no full search since this mod loaded: the total kept in the file)
            EnterCriticalSection(&hint_cs);
            int *tot = hint_total_of(ps->what);
            int want = tot ? *tot : 0;
            LeaveCriticalSection(&hint_cs);
            if (!want || fd.found < want) enough = 0;
        }
    }
    // (2026-12-25, review 3: a block set with a piece that never turns up asked for a full search (0.5-0.8 s, the
    // game's thread) at every load of the blocks: now one per start of the game; another only if it found nothing)
    int full_no = !enough && ps->full_max && ps->nfull >= ps->full_max;
    if (!enough && !full_no) {  // the whole memory, without the blocks already searched
        ps->nfull++;
        full = 1;
        uint64_t a = 0x7000000000ull;
        while (a < 0x7800000000ull) {
            int b = (int)((a - 0x7000000000ull) >> BLK_SHIFT);
            if (seen && seen[b]) { a += 1ull << BLK_SHIFT; continue; }
            uint64_t hi = a + (1ull << BLK_SHIFT);
            while (hi < 0x7800000000ull && !(seen && seen[(hi - 0x7000000000ull) >> BLK_SHIFT])) hi += 1ull << BLK_SHIFT;
            // (one call per run of blocks not searched yet; empty address space is skipped by VirtualQuery's regions)
            scan_range(ps, &fd, a, hi);
            a = hi;
        }
        for (int i = 0; i < ps->ntp; i++) ps->tp[i].last = ps->tp[i].nat;
        EnterCriticalSection(&hint_cs);
        int *tot = hint_total_of(ps->what);
        if (tot) *tot = fd.found;
        LeaveCriticalSection(&hint_cs);
        if (ps->full_max && !fd.found && ps->full_max < 3) ps->full_max++;
    }
    if (full_no) LOG("[estilos] %s: not all in the usual places; no more full searches this time\n", ps->what);
    hint_save();
    free(seen);
    free(fd.next), free(fd.head);
    LOG("[estilos] %s: %d of %d found in memory (%s search, %llu MB in %llu ms)\n", ps->what, fd.found, ps->ntp,
        full ? "full" : "hinted", (unsigned long long)(fd.scanned >> 20), (unsigned long long)(GetTickCount64() - t0));
}
#define LOGO_LEN 30720  // (texturas.bin: the only piece of this size is WU_Lyt_Logo_00, the style logo)
static int logo_u_ok;   // the menu's NSMBU button has a texture of its own (else the shared one stays NSMBU's)
static void ps_to(PatchSet *ps, int v, const char *dir) {
    if (ps->ntp < 0) ps_load(ps, dir);
    if (!ps->ntp) return;
    if (!ps->searched) {  // (searched again at each change until all are found: at boot they are not loaded yet)
        for (int i = 0; i < ps->ntp; i++) ps->tp[i].nat = 0;
        ps_find(ps);
        ps->searched = 1;
        for (int i = 0; i < ps->ntp; i++) if (!ps->tp[i].nat) ps->searched = 0;
    }
    // (a copy found earlier may have been a loading buffer the game has freed since: memory that no longer holds
    // exactly one of the two looks is not ours any more, and writing there broke the game's heap (crash 2026-12-20))
    int n = 0, gone = 0, same = 0;
    ULONGLONG t0 = GetTickCount64();
    // (2026-12-25: VirtualQuery costs 15-20 ms each in the recomp; the committed region it returns is remembered)
    uint8_t *rb = NULL, *re = NULL;
    for (int i = 0; i < ps->ntp; i++)
        for (int k = 0; k < ps->tp[i].nat; k++) {
            TexPatch *t = &ps->tp[i];
            uint8_t *a = t->at[k];
            int alive;
            if (a >= rb && a + t->len <= re) alive = 1;
            else {
                MEMORY_BASIC_INFORMATION mi;  // (a page the game has given back: not read at all)
                alive = VirtualQuery(a, &mi, sizeof mi) && mi.State == MEM_COMMIT &&
                        !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (uint8_t *)mi.BaseAddress + mi.RegionSize >= a + t->len;
                if (alive) rb = (uint8_t *)mi.BaseAddress, re = rb + mi.RegionSize;
            }
            if (!alive || (memcmp(a, t->o, t->len) && memcmp(a, t->n, t->len))) {
                t->at[k--] = t->at[--t->nat], gone++, ps->searched = 0;
                continue;
            }
            const uint8_t *want = v && !(ps == &ps_tex && t->len == LOGO_LEN && !logo_u_ok) ? t->n : t->o;
            if (memcmp(a, want, t->len)) memcpy(a, want, t->len), n++;  // (perf v2: equal already: not written)
            else same++;
        }
    if (gone) LOG("[estilos] %s: %d copies no longer there, left alone\n", ps->what, gone);
    LOG("[estilos] %s of %s written (%d, %d already so, %llu ms)\n", ps->what, v ? (ps == &ps_mod_ds ? "NSMB DS" : "NSMB Wii") : "NSMBU", n, same,
        (unsigned long long)(GetTickCount64() - t0));
}
static void tex_to(int v, const char *dir) { ps_to(&ps_tex, v, dir); }
static PatchSet ps_mus = {"banco_musica.bin", "music bank", NULL, -1, 0, NULL};
static void ps_mus_find(const char *dir) {
    if (ps_mus.ntp < 0) ps_load(&ps_mus, dir);
    if (ps_mus.ntp <= 0) return;
    for (int i = 0; i < ps_mus.ntp; i++) ps_mus.tp[i].nat = 0;
    ps_find(&ps_mus);
    int c[5] = {0};
    for (int i = 0; i < ps_mus.ntp; i++) c[ps_mus.tp[i].nat]++;
    LOG("[estilos] music bank pieces with 0/1/2/3/4 copies: %d %d %d %d %d\n", c[0], c[1], c[2], c[3], c[4]);
}
static int ps_mus_ready(void) {  // (both copies, or after a minute at least one)
    static int calls;
    if (ps_mus.ntp <= 0) return 0;
    int need = 1;  (void)calls;  // (one copy at times: the sound system makes its own from the pack's, 2026-12-22)
    for (int i = 0; i < ps_mus.ntp; i++) if (ps_mus.tp[i].nat < need) return 0;
    calls = 0;
    return 1;
}
static void ps_mus_write(int v, const char *dir) { ps_mus.searched = 1; ps_to(&ps_mus, v, dir); }

// ---- (2026-12-25) blocks by theme, as in NSMB Wii: SMM2 has only three block packs (Normal, Dark, Yogan; picked
// by Mush/WU_SceneDB.byml, shared with NSMBU), so snow and underground cannot have packs of their own. With the Wii
// look on, the ? and brick textures of the pack in memory are rewritten when the theme is known (fuentes\
// bloques_nieve.bin: Normal pack -> the Wii's grey snow set Pa0_jyotyu_setsugen; fuentes\bloques_chika.bin: Dark
// pack's yellow ? -> the underground's blue one, Pa0_jyotyu_chika), and put back for any other theme. The theme comes
// from the ground model the game asks for ("Model/..." through FMT_FN); the patches go in 1.5 s after the last block
// animation was loaded (the decompressed bfres must be in memory by then).
static PatchSet ps_snow = {"bloques_nieve.bin", "snow blocks", NULL, -1, 0, NULL, 1, 0};
static PatchSet ps_chika = {"bloques_chika.bin", "underground ? block", NULL, -1, 0, NULL, 1, 0};
static int theme_now = -1;       // 0 other, 1 snow, 2 underground
static ULONGLONG theme_at;       // last ground / block animation load
static int theme_dirty, theme_reload, theme_patched, snow_on, chika_on;
static void theme_track(uint64_t *x) {
    if (!is_str(x[1])) return;
    const char *fmt = (const char *)(uintptr_t)x[1];
    char buf[128];
    const char *nm = NULL;
    if (fmt[0] != 'M' || strncmp(fmt, "Model/", 6)) return;
    if (!strcmp(fmt, "Model/%s%s.zs") && is_str(x[2])) nm = (const char *)(uintptr_t)x[2];
    else if (!strcmp(fmt, "Model/%s_%s_%s%s.zs") && is_str(x[3]) && is_str(x[4]) && !strcmp((const char *)(uintptr_t)x[3], "Field")) {
        snprintf(buf, sizeof buf, "WU_Field_%s", (const char *)(uintptr_t)x[4]);
        nm = buf;
    }
    if (!nm || strncmp(nm, "WU_Field_", 9)) return;
    nm += 9;
    if (!strncmp(nm, "anime_", 6)) {
        if (!strncmp(nm, "anime_block_hatena_", 19) || !strncmp(nm, "anime_block_renga_", 18))
            theme_at = GetTickCount64(), theme_dirty = 1, theme_reload = 1;
        return;
    }
    int t = !strncmp(nm, "snow", 4) ? 1 : !strncmp(nm, "underground", 11) ? 2 : 0;
    theme_at = GetTickCount64(), theme_dirty = 1;
    if (t != theme_now) {
        static int nl;
        if (nl < 60 && ++nl) LOG("[estilos] theme: %s -> %s blocks\n", nm, t == 1 ? "snow" : t == 2 ? "underground" : "usual");
        theme_now = t;
    }
}
static void theme_set(PatchSet *ps, int on, int search) {
    if (ps->ntp < 0) ps_load(ps, VAR_DIR[1]);
    if (ps->ntp <= 0) return;
    if (search) ps->searched = 0;
    else if (!ps->searched) ps->searched = 1;  // (no new load: only the copies already found)
    ps_to(ps, on, VAR_DIR[1]);
}
static void theme_tick(void) {
    if (!theme_dirty || GetTickCount64() - theme_at < 1500) return;
    theme_dirty = 0;
    int search = theme_reload;
    theme_reload = 0;
    if (applied != 1) {  // (NSMBU or another style: any copy we changed goes back to the Wii pack's own look)
        if (theme_patched) theme_set(&ps_snow, 0, 0), theme_set(&ps_chika, 0, 0), theme_patched = 0;
        return;
    }
    // (a set is searched for only when its theme is on: looking for the Dark pack while it is not loaded would mean a
    // full search of the game's memory at every theme change; putting it back uses the copies already found)
    if (theme_now == 1) theme_set(&ps_snow, 1, search), snow_on = 1;
    else if (snow_on) theme_set(&ps_snow, 0, 0), snow_on = 0;
    if (theme_now == 2) theme_set(&ps_chika, 1, search), chika_on = 1;
    else if (chika_on) theme_set(&ps_chika, 0, 0), chika_on = 0;
    theme_patched = snow_on || chika_on;
}

// (the editor sends the Wii/DS button a press of its own when it starts (the ghost press of 2026-12-20, it began a
// style change by itself): presses in the first 1.5 s after the editor starts (its idle step called again after a
// pause) are not the player's)
static ULONGLONG last_commit, quiet_until, last_style_set;
#define menu_armed (GetTickCount64() >= quiet_until)
static int at_boot;     // swap_to is called because the game starts
static int ds_in;       // the DS models may be in the game's memory
static int swapped = -1;  // what the files hold now (-1 unknown)
// the variant the mod's files hold now (so a start of the game in NSMBU writes nothing when they are NSMBU's)
static int mark_read(const char *dir) {
    char p[512]; int v = -1;
    snprintf(p, sizeof p, "mods\\%s\\fuentes\\actual.txt", dir);
    FILE *f = fopen(p, "r");
    if (f) { if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); }
    return v;
}
static void mark_write(const char *dir, int v) {
    char p[512];
    snprintf(p, sizeof p, "mods\\%s\\fuentes\\actual.txt", dir);
    FILE *f = fopen(p, "w");
    if (f) fprintf(f, "%d\n", v), fclose(f);
}
static CRITICAL_SECTION bg_cs;
static int bg_init;
static volatile LONG bg_want = -1, bg_running, bg_retry_v = -1;
static volatile ULONGLONG bg_retry_at;
static const char *bg_dir;
static volatile LONG bg_mem_new;  // (the copies this thread knows (textures, music bank) are of the memory before)
static void ps_forget(PatchSet *ps) {
    for (int i = 0; i < ps->ntp; i++) ps->tp[i].nat = 0, ps->tp[i].last = 0;
    ps->searched = 0, ps->nfull = 0;
    if (ps->full_max) ps->full_max = 1;
}
static DWORD WINAPI bg_main(LPVOID unused) {
    (void)unused;
    for (;;) {
        LONG v = InterlockedExchange(&bg_want, -1);
        if (v < 0) break;
        EnterCriticalSection(&bg_cs);
        ULONGLONG t0 = GetTickCount64();
        long long sk0 = put_skipped, wr0 = put_written;
        if (InterlockedExchange(&bg_mem_new, 0)) ps_forget(&ps_tex), ps_forget(&ps_mus);
        bg_fonly = InterlockedExchange(&bg_files_only, 0) && !v;
        int deferred = music_to((int)v, bg_dir);
        ULONGLONG t1 = GetTickCount64();
        if (!bg_fonly) tex_to((int)v, bg_dir);
        sig_save();
        LOG("[estilos] (own thread) music %llu ms (%lld files rewritten, %lld already so), textures %llu ms\n",
            (unsigned long long)(t1 - t0), put_written - wr0, put_skipped - sk0, (unsigned long long)(GetTickCount64() - t1));
        LOG_FLUSH();
        LeaveCriticalSection(&bg_cs);
        // (at boot the bank is loaded some seconds after this mod: asked again until it is there, 2026-12-22)
        // (asked again 4 s later from a hook of the game, not by sleeping here: a sleeping thread of this DLL
        // crashes the game if the DLL is reloaded meanwhile, review of 2026-12-24)
        static int tries;
        if (deferred && tries++ < 60) {
            bg_retry_at = GetTickCount64() + 4000;
            InterlockedExchange(&bg_retry_v, v);
        } else if (!deferred) tries = 0;
    }
    InterlockedExchange(&bg_running, 0);
    if (bg_want >= 0 && !InterlockedExchange(&bg_running, 1)) {  // (asked again while it was ending)
        HANDLE h = CreateThread(NULL, 0, bg_main, NULL, 0, NULL);
        if (h) CloseHandle(h); else InterlockedExchange(&bg_running, 0);
    }
    return 0;
}
static void bg_start(int v, const char *dir) {
    if (!bg_init) InitializeCriticalSection(&bg_cs), bg_init = 1;
    bg_dir = dir;
    InterlockedExchange(&bg_want, v);
    if (!InterlockedExchange(&bg_running, 1)) {
        HANDLE h = CreateThread(NULL, 0, bg_main, NULL, 0, NULL);
        if (h) { SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(h); }
        else InterlockedExchange(&bg_running, 0);
    }
}

// (2026-12-22: "Restart the Game" in the recomp's menu (F1 > Quit) starts the game again in the same process: this
// DLL stays loaded with its variant, the files keep the variant's bytes, but the game's memory is new, so the
// textures, the music bank and the models patched in memory are NSMBU's again. Seen when the editor starts: the
// copies of the variant's textures found before no longer hold them -> everything written in memory again.)
static void recheck_memory(void) {
    if (applied == 2) {  // (DS: the Wii textures are NSMBU's on purpose; the DS models are what to look at)
        if (ps_mod_ds.ntp <= 0) return;
        int any = 0, ok = 0;
        for (int i = 0; i < ps_mod_ds.ntp && !ok; i++)
            for (int k = 0; k < ps_mod_ds.tp[i].nat && !ok; k++) {
                MEMORY_BASIC_INFORMATION mi;  // (once per editor start, not per frame)
                uint8_t *a = ps_mod_ds.tp[i].at[k];
                any = 1;
                if (VirtualQuery(a, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
                    (uint8_t *)mi.BaseAddress + mi.RegionSize >= a + ps_mod_ds.tp[i].len && !memcmp(a, ps_mod_ds.tp[i].n, ps_mod_ds.tp[i].len))
                    ok = 1;
            }
        if (ok) return;
        LOG("[estilos] the DS models are not in memory%s: written again\n", any ? " any more" : "");
        ps_mod.searched = 0, ps_mod_ds.searched = 0;
        ps_to(&ps_mod, 0, VAR_DIR[1]);
        ps_to(&ps_mod_ds, 1, VAR_DIR[2]);
        return;
    }
    if (ps_tex.ntp <= 0) return;
    int any = 0, ok = 0;
    for (int i = 0; i < ps_tex.ntp && !ok; i++)
        for (int k = 0; k < ps_tex.tp[i].nat && !ok; k++) {
            MEMORY_BASIC_INFORMATION mi;
            uint8_t *a = ps_tex.tp[i].at[k];
            any = 1;
            if (VirtualQuery(a, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
                !memcmp(a, ps_tex.tp[i].n, ps_tex.tp[i].len))
                ok = 1;
        }
    if (ok || !any) return;   // (never found: nothing to compare; no rewrite of all the music at every editor start)
    LOG("[estilos] the variant's textures are not in memory%s (the game was restarted?): all written again\n",
        any ? " any more" : "");
    ps_tex.searched = 0, ps_mod.searched = 0, ps_mod_ds.searched = 0;
    ULONGLONG t0 = GetTickCount64();
    if (ds_in) ps_to(&ps_mod_ds, 0, VAR_DIR[2]), ds_in = 0;
    ps_to(&ps_mod, applied == 1, VAR_DIR[1]);
    LOG("[estilos] recheck: models again in %llu ms (game's thread)\n", (unsigned long long)(GetTickCount64() - t0));
    bg_start(applied == 1, VAR_DIR[1]);
}

static void swap_to(int v) {
    if (v == swapped) return;
    char dst[512], src[512];
    int n = 0, want = 0;
    ULONGLONG t_start = GetTickCount64(), t_files;
    long long sk0 = put_skipped, wr0 = put_written;
    // (2026-12-25, NSMB DS stage 1: the files the game reads are always the Wii mod's (mods\nsmb_wii\romfs: the only
    // one in mods.ini, and two mods with the same path would fight); the DS ground and blocks come from
    // mods\nsmb_ds\romfs\Model\WD_Field_*.zs and mods\nsmb_ds\fuentes\WU_FieldAnime_*.pack. The Wii-only patches
    // (models, textures, music, backgrounds, fog) are NSMBU's for DS.)
    const char *dir = VAR_DIR[1];
    const char *sdir = VAR_DIR[v ? v : 1];
    const char *spfx = v == 2 ? "WD" : "WW";
    int wv = v == 1;
    if (!mod_on(dir)) return;
    for (int t = 0; t < 10; t++)
        for (int d = 0; d < 2; d++) {
            const char *sfx = d ? "_D" : "";
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Model\\WU_Field_%s%s.Nin_NX_NVN.zs", dir, THEME[t], sfx);
            char ww[96];
            snprintf(ww, sizeof ww, "%s_Field_%s%s.Nin_NX_NVN.zs", spfx, THEME[t], sfx);
            if (v && listed(v, ww)) snprintf(src, sizeof src, "mods\\%s\\romfs\\Model\\%s", sdir, ww);
            if (!v || !listed(v, ww) || fsize(src) < 0)  // (DS: a theme not made yet keeps NSMBU's ground)
                snprintf(src, sizeof src, ORIG "Model\\WU_Field_%s%s.Nin_NX_NVN.zs", THEME[t], sfx);
            if (fsize(dst) < 0) {
                snprintf(src, sizeof src, ORIG "Model\\WU_Field_%s%s.Nin_NX_NVN.zs", THEME[t], sfx);
                copy_new(dst, src);
                continue;
            }
            want++, n += put_over(dst, src, 1);
        }
    // (2026-12-22: the backgrounds, the same way: Model/WU_DV_<theme>[_D][_V] gets mods\<mod>\romfs\Model\WW_DV_...
    // when the mod has one; only the files the mod has are made (from NSMBU's, used from the next start))
    for (int t = 0; t < 10; t++)
        for (int d = 0; d < 4; d++) {
            static const char *const DSFX[4] = {"", "_D", "_V", "_D_V"};
            char ww[128], wd[128];  // (2026-12-25: and the DS's, mods\\nsmb_ds\\romfs\\Model\\WD_DV_...)
            snprintf(ww, sizeof ww, "mods\\%s\\romfs\\Model\\WW_DV_%s%s.Nin_NX_NVN.zs", dir, THEME[t], DSFX[d]);
            snprintf(wd, sizeof wd, "mods\\%s\\romfs\\Model\\WD_DV_%s%s.Nin_NX_NVN.zs", VAR_DIR[2], THEME[t], DSFX[d]);
            int hw = fsize(ww) >= 0, hd = fsize(wd) >= 0;
            if (!hw && !hd) continue;
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Model\\WU_DV_%s%s.Nin_NX_NVN.zs", dir, THEME[t], DSFX[d]);
            if (v == 1 && hw) snprintf(src, sizeof src, "%s", ww);
            else if (v == 2 && hd) snprintf(src, sizeof src, "%s", wd);
            else snprintf(src, sizeof src, ORIG "Model\\WU_DV_%s%s.Nin_NX_NVN.zs", THEME[t], DSFX[d]);
            if (fsize(dst) < 0) {
                snprintf(src, sizeof src, ORIG "Model\\WU_DV_%s%s.Nin_NX_NVN.zs", THEME[t], DSFX[d]);
                copy_new(dst, src);
                continue;
            }
            want++, n += put_over(dst, src, 1);
        }
    // (2026-12-24: the fog of the backgrounds, Env/Cmn_DV.szs: the Wii's without the fog of desert/water/woods)
    {
        char ww[512];
        snprintf(ww, sizeof ww, "mods\\%s\\romfs\\Env\\WW_Cmn_DV.szs", dir);
        // (2026-12-25: read by the game only when it starts, and a start puts every file back to NSMBU's: the unfogged
        // one was never the one read. At a start it is left as the last style used wrote it.)
        if (fsize(ww) >= 0 && !(at_boot && !v)) {
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Env\\Cmn_DV.szs", dir);
            if (v) snprintf(src, sizeof src, "%s", ww);
            else snprintf(src, sizeof src, ORIG "Env\\Cmn_DV.szs");
            if (fsize(dst) < 0) {
                char envdir[512];
                snprintf(envdir, sizeof envdir, "mods\\%s\\romfs\\Env", dir);
                CreateDirectoryA(envdir, NULL);
                copy_new(dst, src);  // (wv: ya el de Wii; se usa desde el siguiente arranque)
            } else
                want++, n += put_over(dst, src, 0);
        }
    }
    static const char *const ANIME[3] = {"Normal", "Dark", "Yogan"};  // (blocks and coins: ? block, brick...)
    for (int k = 0; k < 3; k++) {
        snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Pack\\WU_FieldAnime_%s.pack", dir, ANIME[k]);
        snprintf(src, sizeof src, "mods\\%s\\fuentes\\WU_FieldAnime_%s.pack", sdir, ANIME[k]);
        if (!v || fsize(src) < 0) snprintf(src, sizeof src, ORIG "Pack\\WU_FieldAnime_%s.pack", ANIME[k]);
        if (fsize(dst) < 0) continue;
        want++, n += put_over(dst, src, 0);
    }
    // (the models: written over the copy of WU_Model.pack the game keeps in memory, now, before the style loads
    // them; the file itself stays NSMBU's, read at the next start)
    snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Pack\\WU_Model.pack", dir);
    snprintf(src, sizeof src, ORIG "Pack\\WU_Model.pack");
    t_files = GetTickCount64();
    // (only if they were put there: with the Wii's models in place no DS piece is found, a full search each time)
    if (v != 2 && ds_in && !(bg_files_only && !v)) ps_to(&ps_mod_ds, 0, VAR_DIR[2]);
    if (v != 2) ds_in = 0;  // (DS models back to NSMBU first: see ps_mod_ds)
    if (!(bg_files_only && !v)) ps_to(&ps_mod, wv, dir);
    if (v == 2) ps_to(&ps_mod_ds, 1, VAR_DIR[2]), ds_in = 1;
    // (music and the textures in memory: on a thread of their own, so the game is not held up while 200 MB of
    // music are copied and its memory is searched (held up for seconds at boot, the game crashed 2026-12-20))
    ULONGLONG t_models = GetTickCount64();
    sig_save();
    bg_start(wv, dir);
    swapped = v;
    mark_write(dir, v);
    LOG("[estilos] swap: files of %s written (%d of %d: %lld rewritten, %lld already so) | files %llu ms, models %llu ms "
        "(game's thread)\n", v == 1 ? "NSMB Wii" : v == 2 ? "NSMB DS" : "NSMBU", n, want, put_written - wr0,
        put_skipped - sk0, (unsigned long long)(t_files - t_start), (unsigned long long)(t_models - t_files));
    LOG_FLUSH();
}

__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    for (unsigned i = 0; i < sizeof HOOKS / sizeof HOOKS[0] && n < max; i++) out[n++] = HOOKS[i];
    return n;
}

// (the variant in use survives a reload of this mod while the game runs: kept in a file with the game's process id)
#define STATE_FILE "mods-code\\estilos_estado.txt"
static void save_state(void) {
    FILE *f = fopen(STATE_FILE, "w");
    if (f) fprintf(f, "%lu %d\n", GetCurrentProcessId(), applied), fclose(f);
}
// (2026-12-22 diagnostic: the music stays garbled with the bank patched; is the grassland theme's stream info
// (channel offsets 1257088/2513856 NSMBU, 2373632/4746944 Wii) kept somewhere else, parsed at boot?)
static DWORD WINAPI diag_music(LPVOID u) {
    (void)u;
    static const int waits[] = {20000, 60000, 1, 1};
    for (int w = 0; w < 2; w++) {
    Sleep(waits[w]);
    EnterCriticalSection(&bg_cs);
    ps_mus_find(VAR_DIR[1]);
    LeaveCriticalSection(&bg_cs);
    }
    return 0;
}
static void opt_load(void) {
    const char *e = getenv("RECOMP_MOD_INI");
    FILE *f = fopen(e ? e : "smm2mods.ini", "r");
    char l[512];
    int v = 1;
    while (f && fgets(l, sizeof l, f)) if (!strncmp(l, "estilos_sin_borrar=", 19)) v = atoi(l + 19) != 0;
    if (f) fclose(f);
    if (v != opt_keep) LOG("[estilos] estilos_sin_borrar=%d\n", v);
    if (v && !opt_keep) keep_bad = 0;
    opt_keep = v;
}
static uint64_t menu_win, pane_i[7];
static int win_tries;
static uint64_t logo_u_brti, logo_v_brti[3], hl_slot, hl_orig;
static int logo_tries;
// "Restart the Game" (F1) starts the game again in this same process: this DLL stays, with its variant, but the
// game's memory is new. The first heap the game makes (sead::SystemManagers, once per start: log of 2026-12-25) tells.
static void game_started(void) {
    int dirty = applied || variant || via3d || second_ready || nb || swapped != 0;
    LOG("[estilos] the game starts%s (variant %d applied %d via3d %d pending %d second %d nb %d files %d)\n",
        dirty ? " again: back to NSMBU" : "", variant, applied, via3d, pending, second_ready, nb, swapped);
    pending = -1, via3d = 0, final_style = -1, final_variant = 0, second_ready = 0, seen_commit = 0;
    nb = 0, nb_ed = 0, keep_bad = 0, fields_v = -1, stale_n = 0, cap_fixed = 0;
    last_commit = quiet_until = last_style_set = 0;
    pane_wii = pane_ds = 0, n_other = 0, menu_win = 0, win_tries = 0;
    memset(pane_i, 0, sizeof pane_i);
    logo_u_brti = 0, logo_u_ok = 0, logo_tries = 0, hl_slot = 0;
    memset(logo_v_brti, 0, sizeof logo_v_brti);
    theme_now = -1, theme_dirty = theme_reload = theme_patched = snow_on = chika_on = 0;
    ps_forget(&ps_mod), ps_forget(&ps_mod_ds), ps_forget(&ps_snow), ps_forget(&ps_chika);
    InterlockedExchange(&bg_mem_new, 1);
    InterlockedExchange(&bg_retry_v, -1);
    if (!dirty) return;
    applied = variant = 0;
    if (swapped != 0) {
        InterlockedExchange(&bg_files_only, 1);
        at_boot = 1, ds_in = 0;
        swap_to(0);  // (now, before the game reads its files; the memory needs nothing: it is NSMBU's)
        at_boot = 0;
        if (swapped != 0) InterlockedExchange(&bg_files_only, 0);  // (the mod is off in mods.ini)
    }
    save_state();
}
__declspec(dllexport) void mod_init(void) {
    LOG("[estilos] loaded (estilos4: changes between NSMBU, Wii and DS without clearing the course)\n");
    opt_load();
    if (!hint_init) InitializeCriticalSection(&hint_cs), hint_init = 1, hint_load();
    if (!sig_init) InitializeCriticalSection(&sig_cs), sig_init = 1;
    if (!bg_init) InitializeCriticalSection(&bg_cs), bg_init = 1;
    // (diag_music's thread is no longer started: a thread asleep in this DLL crashes the game when the DLL is
    // reloaded under it, review of 2026-12-24)
    {   // (once: the mod's WU_Model.pack goes back to NSMBU's bytes; the Wii models are now written in memory)
        char mk[256], dst[256];
        snprintf(mk, sizeof mk, "mods\\nsmb_wii\\fuentes\\pack_original.txt");
        snprintf(dst, sizeof dst, "mods\\nsmb_wii\\romfs\\Pack\\WU_Model.pack");
        if (fsize(mk) < 0 && fsize(dst) >= 0 && put_over(dst, ORIG "Pack\\WU_Model.pack", 0)) {
            FILE *f = fopen(mk, "w");
            if (f) fputs("1\n", f), fclose(f);
            LOG("[estilos] WU_Model.pack of the mod: NSMBU's again (models are switched in memory now)\n");
        }
    }
    FILE *f = fopen(STATE_FILE, "r");
    unsigned long pid = 0; int v = 0;
    if (f) {
        if (fscanf(f, "%lu %d", &pid, &v) == 2 && pid == GetCurrentProcessId() && v >= 0 && v <= 2) {
            // (the same process: the DLL changed while the game runs, or the game was restarted from its own menu
            // (F1 > Quit > Restart the Game, 2026-12-22): then the game's memory was wiped and it starts with its own
            // saved style, so the variant must start again too. The game's scene object tells which: it is there
            // while the game runs and not yet at a restart.)
            MEMORY_BASIC_INFORMATION mi;
            int alive = VirtualQuery((void *)(uintptr_t)0x7002c57098ull, &mi, sizeof mi) && mi.State == MEM_COMMIT &&
                        !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && guest_ptr(R64(0x7002c57098ull));
            if (alive) {
                applied = variant = v;
                ds_in = v == 2 ? 1 : 0;
                LOG("[estilos] reloaded while the game runs: variant %d kept\n", v);
            } else
                LOG("[estilos] the game was restarted: variant %d dropped\n", v);
        }
        fclose(f);
    }
    if (mark_read(VAR_DIR[1]) == variant && !variant) {
        swapped = variant;  // (the files are NSMBU's already: nothing to do at the start)
        LOG("[estilos] files are NSMBU's already\n");
        return;
    }
    at_boot = !applied;
    swap_to(variant);
    at_boot = 0;
}


// ---- the menu's NSMBU button keeps NSMBU's logo (2026-12-24, enfoque 3): its own texture NSMB_LogoU_00^c (in the
// menu's own layout, Edit_LeftParts_00), found in memory once and kept while it is still there.
#define R8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define R16(a) (*(volatile uint16_t *)(uintptr_t)(a))
static const char *const LOGO_U = "NSMB_LogoU_00^c", *const LOGO_WU = "WU_Lyt_Logo_00";
static const char *const LOGO_V[3] = {NULL, "NSMB_LogoWii_00^c", "NSMB_LogoDS_00^c"};
static ULONGLONG logo_scan_at;
static int brti_named(uint64_t t, const char *name) {  // (BRTI+0x60: the name, a u16 length then the characters)
    if (!guest_ptr(t) || (t & 7) || memcmp((const void *)(uintptr_t)t, "BRTI", 4)) return 0;
    uint64_t n = R64(t + 0x60);
    size_t l = strlen(name);
    return guest_ptr(n) && R16(n) == l && !memcmp((const void *)(uintptr_t)(n + 2), name, l);
}
// (BRTI+0x90: the texture's descriptor slot; 0 = never registered: a view made from it shows no picture of its own.
// Log of 2026-12-24/25: with NSMB_LogoU_00^c the NSMBU button's texture has slot 0 (the others 0x29d..0x2a1), so
// that button and the panel's logo, which is set from the same object, were not showing it.)
#define SLOT(t) R64((t) + 0x90)
static void logo_scan(void) {  // (the game's thread, when the editor builds its menu: a memory search, once)
    if (logo_u_brti && brti_named(logo_u_brti, LOGO_U)) return;
    logo_u_brti = logo_v_brti[1] = logo_v_brti[2] = 0;
    // (perf v2: a whole-memory search on the game's thread: at most 3 times per start, 5 s and then 60 s apart)
    if (logo_tries >= 3) return;
    if (logo_scan_at && GetTickCount64() - logo_scan_at < (logo_tries >= 2 ? 60000ull : 5000ull)) return;
    logo_scan_at = GetTickCount64();
    logo_tries++;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t a = 0x7000000000ull; a < 0x7800000000ull && !(logo_u_brti && logo_v_brti[1] && logo_v_brti[2]); a += mi.RegionSize) {
        if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi)) break;
        if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)))
            continue;
        const uint8_t *p = (const uint8_t *)mi.BaseAddress, *end = p + mi.RegionSize;
        for (const uint8_t *q = p; q + 0x98 <= end; q += 8) {
            if (*(const uint32_t *)q != 0x49545242u) continue;  // "BRTI"
            uint64_t t = (uint64_t)(uintptr_t)q;
            if (!logo_u_brti && brti_named(t, LOGO_U)) logo_u_brti = t;
            for (int v = 1; v < 3; v++) if (!logo_v_brti[v] && brti_named(t, LOGO_V[v])) logo_v_brti[v] = t;
        }
    }
    LOG("[estilos] own logos: NSMBU %#llx slot %#llx, Wii %#llx slot %#llx, DS %#llx slot %#llx (searched in %llu ms)\n",
        (unsigned long long)logo_u_brti, logo_u_brti ? (unsigned long long)SLOT(logo_u_brti) : 0ull,
        (unsigned long long)logo_v_brti[1], logo_v_brti[1] ? (unsigned long long)SLOT(logo_v_brti[1]) : 0ull,
        (unsigned long long)logo_v_brti[2], logo_v_brti[2] ? (unsigned long long)SLOT(logo_v_brti[2]) : 0ull,
        (unsigned long long)(GetTickCount64() - logo_scan_at));
}

// ---- the selection frame of the style menu (2026-12-25): the game puts it, when the menu opens and after "No"
// (main+0x18d8b80), on the button with id 0x59 + style: NSMBU's for Wii/DS. Our two buttons are of the same class
// (vtable main+0x29667b0), so the same request is written in theirs. The buttons are found in the window's list.
#define PANE_VT 0x70029667b0ull
static int btn_name(uint64_t o, uint64_t end) {  // -> the n of "L_SkinListBtn_0n" in the object, or -1
    const char *p = (const char *)(uintptr_t)o;
    for (int k = 0; k < 0x400 && o + k + 16 <= end; k++)
        if (p[k] == 'L' && !memcmp(p + k, "L_SkinListBtn_0", 15)) return p[k + 15] >= '0' && p[k + 15] <= '6' ? p[k + 15] - '0' : -1;
    return -1;
}
static void find_buttons(uint64_t win) {
    if (win != menu_win) menu_win = win, win_tries = 0, memset(pane_i, 0, sizeof pane_i);
    if (pane_wii) pane_i[5] = pane_wii;  // (what a press told is sure)
    if (pane_ds) pane_i[6] = pane_ds;
    if (pane_i[3] && pane_i[5] && pane_i[6]) return;
    if (win_tries >= 3) return;
    win_tries++;
    MEMORY_BASIC_INFORMATION mi;  // (at most 3 times per window: the memory its objects are in)
    if (!VirtualQuery((void *)(uintptr_t)win, &mi, sizeof mi) || mi.State != MEM_COMMIT) return;
    uint64_t lo = (uint64_t)(uintptr_t)mi.BaseAddress, hi = lo + mi.RegionSize;
#define INSIDE(a, n) ((a) >= lo && (a) < hi && (a) + (n) <= hi && !((a) & 7))
    uint64_t seed = 0;
    if (INSIDE(pane_wii, 0x400) && R64(pane_wii) == PANE_VT) seed = pane_wii;
    for (int k = 0; !seed && k < 0x1000 && INSIDE(win + k, 8); k += 8) {
        uint64_t q = R64(win + k);
        if (INSIDE(q, 0x400) && R64(q) == PANE_VT) seed = q;
        else if (INSIDE(q - 8, 0x400) && R64(q - 8) == PANE_VT) seed = q - 8;
    }
    int n = 0, found = 0;
    for (int pass = 0; pass < 2 && !found; pass++)
    for (uint64_t nd = seed ? (n = 0, seed + 8) : 0; nd && n < 1024; n++) {  // (node: +0 the one before, +8 the next)
        uint64_t pn = nd - 8;
        if (INSIDE(pn, 0x400) && R64(pn) == PANE_VT) {
            int i = btn_name(pn, hi);
            for (int k = 0x18; pass && i < 0 && k < 0x200; k += 8) {  // (or in an object it points to, as in which_pane)
                uint64_t q = R64(pn + k);
                if (INSIDE(q, 0x20) && q != win) i = btn_name(q, hi);
            }
            if (i >= 0 && !pane_i[i]) pane_i[i] = pn, found++;
        }
        nd = INSIDE(nd + 8, 8) ? R64(nd + 8) : 0;
        if (!INSIDE(nd, 16) || nd == seed + 8) break;
    }
    LOG("[estilos] style menu %#llx: buttons NSMBU %#llx Wii %#llx DS %#llx (%d in the list)\n", (unsigned long long)win,
        (unsigned long long)pane_i[3], (unsigned long long)pane_i[5], (unsigned long long)pane_i[6], n);
}
static void btn_select(uint64_t p, int on) {  // (what main+0x18d8bd0 (on) and main+0x18d8e18 (off) do)
    if (!guest_ptr(p) || R64(p) != PANE_VT) return;
    uint64_t o = R64(p + 0x320);
    if (!guest_ptr(o)) return;
    uint32_t st = R8(o + 0x20) && !R8(o + 0x21) ? R32(o + 0x24) : R32(o + 0x28);
    if (on ? st == 0 : st == 1) W32(p + 0x2e0, (R32(p + 0x2e0) & ~3u) | (on ? 1u : 2u));
    else if (!on) return;
    W32(p + 0x2e0, R32(p + 0x2e0) | 4u);
}

// ---- the caches of the ground, the background and the blocks (scene +0x28, +0x190, +0x2f8): two entries of 0x68
// bytes each ({heap, name}), a ring: +0 the entries, +8 how many fit, +0xc the oldest, +0x10 how many there are. The
// game looks for the name (main+0x17b9e10); not found, it throws the oldest away if both are taken, and loads
// (main+0x17ba3c0). The other variant's entries have the same names: they are marked here (first letter in lower case,
// so they are not found; the game itself empties the name when it throws one away).
static void forget_fields(void) {
    uint64_t sc = R64(0x7002c57098ull);
    static const int C[3] = {0x28, 0x190, 0x2f8};
    if (!guest_ptr(sc)) return;
    for (int c = 0; c < 3; c++) {
        uint64_t b = sc + C[c], sl = R64(b);
        uint32_t cap = R32(b + 8);
        if (!guest_ptr(sl) || !cap || cap > 4) continue;
        for (uint32_t i = 0; i < cap; i++) {
            uint64_t e = sl + 0x68ull * i, nm = R64(e + 0x10);
            if (!guest_ptr(R64(e)) || !guest_ptr(nm)) continue;
            char *t = (char *)(uintptr_t)nm;
            if (strncmp(t, "WU_", 3) && strncmp(t, "Pack/WU_", 8)) continue;
            LOG("[estilos] cache +%#x: \"%.63s\" (state %u) is of the other variant\n", C[c], t, R32(e + 0x60));
            if (R32(e + 0x60) == 2) t[0] |= 0x20, stale_n++;  // (2 = loaded; one still loading is left alone)
        }
    }
}
// (at FINDSLOT_FN: the name asked for has a marked entry: it is made the oldest, with no room for another, so that the
// game throws it away before it loads the same file again: two copies of one file at once would mix up)
static void find_slot(uint64_t b, uint64_t str) {
    if (cap_fixed > 0 && guest_ptr(b) && R32(b + 8) == 1) W32(b + 8, 2), cap_fixed--;  // (loaded: room for two again)
    if (!stale_n || !guest_ptr(b) || !str) return;
    uint64_t sl = R64(b), q = R64(str + 8);
    uint32_t cap = R32(b + 8), head = R32(b + 0xc), cnt = R32(b + 0x10);
    if (!guest_ptr(sl) || cap != 2 || !q) return;
    const char *want = (const char *)(uintptr_t)q;
    for (uint32_t i = 0; i < cap; i++) {
        uint64_t nm = R64(sl + 0x68ull * i + 0x10);
        if (!guest_ptr(nm)) continue;
        char *t = (char *)(uintptr_t)nm;
        if (!t[0] || !(t[0] & 0x20) || t[0] != (want[0] | 0x20) || want[0] == t[0] || strcmp(t + 1, want + 1)) continue;
        int how = 0;
        if (cnt == 2) how = i == head ? 1 : (W32(b + 0xc, i), 2);
        else if (cnt == 1 && head == 0 && i == 0) W32(b + 8, 1), cap_fixed++, how = 3;
        LOG("[estilos] cache: \"%.63s\" of the other variant thrown away (%d of 2, way %d)\n", want, (int)cnt, how);
        if (how) t[0] = 0, stale_n--;
        return;
    }
}
static int screen_busy(void) {  // (the ground, the blocks or the background just loaded are not on screen yet)
    uint64_t f = R64(0x7002a8d580ull), a = R64(0x7002a5cbe0ull), d = R64(0x7002a59130ull);
    return (guest_ptr(f) && R8(f + 0x278) ? 1 : 0) | (guest_ptr(a) && R8(a + 0x251) ? 2 : 0) | (guest_ptr(d) && R8(d + 0x210) ? 4 : 0);
}
// (the new way did not get to its end: the old one, through 3D World, with its question)
static void keep_failed(uint64_t ed, const char *why) {
    LOG("[estilos] change without clearing: NOT done (%s, step %d): through 3D World from now on\n", why, nb);
    if (nb >= 2) applied = nb_prev;  // (what is on screen, if the player says No)
    nb = 0, keep_bad = 1;
    final_style = 3, final_variant = nb_v, via3d = 1, pending = nb_v;
    W32(ed + 0x16c8, 4);
    W64(ed + 0x2f0, R64(ed + 0x2f0) | 0x10000);
    LOG_FLUSH();
}

__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    if (addr == SETSTATE_FN) {  // (every state machine of the game: nothing else here)
        if (nb < 3 || x[30] != SKIN_COMMIT_LR || (uint32_t)x[1] != 0 || !guest_ptr(x[0]) || R64(x[0] - 8) != 0x7002869bb8ull) return 0;
        if (nb == 3) {  // SMW is loaded: not finished yet (0), back to the check of what to load (2)
            x[1] = 2;
            nb = 4, nb_hold = 0, nb_at = GetTickCount64();
            LOG("[estilos] step 1 of 2 done: SMW loaded in between (%llu ms)\n", (unsigned long long)(nb_at - nb_t0));
        } else if (nb == 5) {
            nb = 0;
            LOG("[estilos] change without clearing: DONE, variant %d, %llu ms in all\n", applied, (unsigned long long)(GetTickCount64() - nb_t0));
            LOG_FLUSH();
        }
        return 0;
    }
    if (addr == FINDSLOT_FN) { find_slot(x[0], x[1]); return 0; }
    if (hl_slot) W64(hl_slot, hl_orig), hl_slot = 0;  // (the menu's own object back in its place, see HILITE_FN)
    if (bg_retry_v >= 0 && GetTickCount64() >= bg_retry_at) {  // (the music bank asked for again, see bg_main)
        LONG v = InterlockedExchange(&bg_retry_v, -1);
        if (v >= 0 && bg_dir) bg_start((int)v, bg_dir);
    }
    (void)sp;
    theme_tick();  // (2026-12-25: blocks by theme, see theme_track)
    if (addr == LOGOSET_FN) {  // (a pane's texture is set: only the menu's NSMBU button, given WU_Lyt_Logo_00)
        if (x[30] != LOGOSET_MENU_U_LR || !brti_named(x[1], LOGO_WU)) return 0;
        logo_scan();
        // (2026-12-25: only with a descriptor slot; without one the button keeps the shared logo, which then stays
        // NSMBU's also with NSMB Wii on: see LOGO_LEN in ps_to)
        logo_u_ok = logo_u_brti && SLOT(logo_u_brti);
        static int nl;
        if (nl < 20 && ++nl) LOG("[estilos] menu's NSMBU button: %s slot %#llx %s\n", LOGO_WU, (unsigned long long)SLOT(x[1]),
                                 logo_u_ok ? "-> its own" : "kept (its own has no slot)");
        if (logo_u_ok) x[1] = logo_u_brti;
        return 0;
    }
    if (addr == SETSTYLE_FN) {  // a style change is done (w1 the new style)
        int st = (int)x[1];
        if (via3d && st == 4) {  // (the first step: the second one is asked for when the editor is ready)
            LOG("[estilos] step 1 done (3D World): next %d variant %d\n", final_style, final_variant);
            swap_to(0);
            applied = 0, via3d = 0, second_ready = 1;
            last_style_set = GetTickCount64();
            save_state();
            return 0;
        }
        if (nb) nb = nb == 1 && st == 3 ? 2 : 0, nb_at = GetTickCount64(), nb_idle = 0;
        int v = st == 3 && pending > 0 ? pending : 0;
        LOG("[estilos] style %d set (variant %d)\n", st, v);
        last_style_set = GetTickCount64();
        swap_to(v);
        applied = variant = v;
        save_state();
        pending = -1;
        return 0;
    }
    if (addr == COMMIT_FN) {
        if (!seen_commit) { seen_commit = 1; LOG("[estilos] editor style steps hooked\n"); }
        {
            ULONGLONG now = GetTickCount64();
            // (the editor starts, or comes back after a while, e.g. from playing; not after a style change's short
            // pause: a player's quick press right after one was taken for the ghost, 2026-12-20)
            if (!last_commit || now - last_commit > 3000) {
                // (right after a style change the player often opens the menu again at once: a short window then, so
                // a quick press on NSMB Wii from another style is not taken for the ghost, 2026-12-22)
                int after_change = last_style_set && now - last_style_set < 20000;
                quiet_until = now + (after_change ? 1500 : 6000);
                LOG("[estilos] editor (re)started at %llu ms%s\n", now, after_change ? " (after a style change)" : "");
                if (applied && !after_change) recheck_memory();
            }
            last_commit = now;
        }
        if (nb_ed) {  // (never expected: MENUCLOSE_FN did it)
            if (R32(nb_ed + 0x16c4) == 2) W32(nb_ed + 0x16c4, 3);
            LOG("[estilos] the editor's style put back late\n");
            nb_ed = 0;
        }
        // (the editor is idle again: a change without clearing that is still under way did not work)
        if (nb && guest_ptr(x[0]) && R32(x[0] + 0x16c4) == 3 && ++nb_idle > 60 && GetTickCount64() - nb_at > 3000)
            keep_failed(x[0], nb == 1 ? "the editor did not take the request" : "the models were not asked for");
        if (!second_ready || !guest_ptr(x[0])) return 0;
        // (set right before the editor reads its requests: set earlier, the end of step 1 dropped it)
        if (R32(x[0] + 0x16c4) != 4 || ++second_ready < 10) return 0;
        second_ready = 0;
        pending = final_variant;
        swap_to(final_style == 3 ? final_variant : 0);  // (before the game loads the style's files)
        W32(x[0] + 0x16c8, (uint32_t)final_style);
        W64(x[0] + 0x2f0, R64(x[0] + 0x2f0) | 0x10000);
        LOG("[estilos] step 2 asked: style %d variant %d\n", final_style, final_variant);
        return 0;
    }
    if (addr == DIALOG_FN) {  // "No" to the question of the first step: nothing changes
        if (!via3d || !guest_ptr(x[0]) || R32(x[0] + 0x2e0) != 1) return 0;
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
            via3d = 0, final_style = -1, pending = -1, variant = applied;
            LOG("[estilos] style change cancelled\n");
            swap_to(applied);  // (nothing to do, except after a change without clearing that failed)
        }
        return 0;
    }
    if (addr == MENUCLOSE_FN) {
        if (nb_ed) {  // (the end of APPLY_FN: the editor's current style is NSMBU again)
            W32(nb_ed + 0x16c4, 3);
            LOG("[estilos] change asked without 3D World: next %d, request bits %#llx\n", (int)R32(nb_ed + 0x16c8),
                (unsigned long long)R64(nb_ed + 0x2f0));
            nb_ed = 0;
        }
        return 0;
    }
    if (addr == UISTYLE_FN) {  // (the panels do nothing when the style is the same: they are told it was SMW's)
        if (nb == 2 && guest_ptr(x[0]) && guest_ptr(x[1]) && R32(x[1]) == 3 && R32(x[0] + 0x16c4) == 3) W32(x[0] + 0x16c4, 2);
        return 0;
    }
    if (addr == SELECT_FN) {
        int st = (int)x[1], i = st == 3 && applied ? 4 + applied : st;
        if (!guest_ptr(x[0]) || st < 0 || st > 4) return 0;
        find_buttons(x[0]);
        int ours = i >= 5 && pane_i[i];
        if (ours) btn_select(pane_i[3], 0);
        for (int k = 5; k <= 6; k++) if (k != i) btn_select(pane_i[k], 0);
        static int nl;
        if (nl < 30 && ++nl) LOG("[estilos] menu's frame: style %d variant %d -> button %d%s\n", st, applied, ours ? i : st,
                                 i >= 5 && !ours ? " (ours not found)" : "");
        if (!ours) return 0;
        btn_select(pane_i[i], 1);
        return 1;
    }
    if (addr == SKINCHK_FN) {  // (the skin manager, state 2: is the style asked for (+0x54) the one loaded?)
        uint64_t m = x[0], sc = R64(0x7002c57098ull);
        if (!guest_ptr(m) || !guest_ptr(sc) || !R8(m + 0x74)) return 0;
        int want = (int)R32(m + 0x54), have = (int)R32(sc + 0x460);
        if (nb == 2) {
            if (want == 3 && have == 3) {
                W32(m + 0x54, 2);
                nb = 3;
                LOG("[estilos] step 1 of 2: SMW's models in between (the course stays NSMBU's)\n");
                return 0;
            }
            nb = 0;  // (something else was loaded: an ordinary load is enough)
        } else if (nb == 4) {
            // (the ground on screen must be SMW's before NSMBU's old one is thrown away)
            int busy = screen_busy();
            if ((busy || ++nb_hold < 30) && GetTickCount64() - nb_at < 3000) { x[0] = 0; return 1; }
            W32(m + 0x54, 3);
            want = 3, nb = 5;
            LOG("[estilos] step 2 of 2: NSMBU's models again, variant %d (waited %llu ms%s)\n", applied,
                (unsigned long long)(GetTickCount64() - nb_at), busy ? ", STILL BUSY: the ground is not reloaded" : "");
            if (busy) { LOG("[estilos] busy %d\n", busy); fields_v = -1; return 0; }
        }
        if (want == 3 && have != 3) {
            if (fields_v != swapped && have >= 0) forget_fields();  // (have -1: a scene that starts, nothing old)
            fields_v = swapped;
        }
        return 0;
    }
    if (addr == HEAP_FN) {
        // the style's packs (Pack/WU_Model.pack...) and its decompressed models go to SkinResHeap (260 MB), the
        // models' instances to SkinModelInstanceHeap (256 MB); NSMBU fills them almost completely, so the Wii
        // enemies added to the pack overflow them (alloc null -> crash): both get 64 MB more
        const char *nm = guest_ptr(x[1]) && guest_ptr(R64(x[1] + 8)) ? (const char *)(uintptr_t)R64(x[1] + 8) : "?";
        uint32_t sz = (uint32_t)x[0];
        if (!strcmp(nm, "sead::SystemManagers")) game_started();
        // (a bigger SkinModelInstanceHeap: the game did not start any more [2026-12-20]; sizes only logged now)
        if (sz >= 0x400000u) LOG("[estilos] heap %s %u MB -> %u MB\n", nm, sz >> 20, (uint32_t)x[0] >> 20);
        return 0;
    }
    if (addr == FMT_FN) {
        theme_track(x);  // (2026-12-25: blocks by theme)
        static volatile LONG seen;
        if (!redirect(x) && variant && is_str(x[1]) && (!strncmp((const char *)(uintptr_t)x[1], "Model/", 6) ||
                                                         !strncmp((const char *)(uintptr_t)x[1], "Pack/", 5)) &&
            is_str(x[2]) && InterlockedIncrement(&seen) < 400)
            LOG("[estilos] (as is) %s  %s\n", (const char *)(uintptr_t)x[1], (const char *)(uintptr_t)x[2]);
        return 0;
    }
    if (addr == HILITE_FN) {
        uint64_t m = x[0];
        if (!guest_ptr(m)) return 0;

        uint32_t n = R32(m + 0x2a0);
        uint64_t a = R64(m + 0x2a8);
        static int dumped;
        if (dumped++ < 6 && guest_ptr(a) && n <= 8)
            for (uint32_t i = 0; i < n; i++) {
                uint64_t t = R64(a + 8 * i), b = guest_ptr(R64(m + 0x2b8)) ? R64(R64(m + 0x2b8) + 8 * i) : 0;
                LOG("[estilos] cursor target %u: %#llx  h %016llx %08x %08x | button %#llx\n", i, (unsigned long long)t,
                    guest_ptr(t) ? (unsigned long long)R64(t + 8) : 0ull, guest_ptr(t) ? R32(t + 0x10) : 0,
                    guest_ptr(t) ? R32(t + 0x18) : 0, (unsigned long long)b);
            }
        if (dumped < 7) LOG("[estilos] cursor to current style (variant %d), wii pane %#llx ds %#llx\n", variant,
                            (unsigned long long)pane_wii, (unsigned long long)pane_ds);
        // (not skipped for Wii/DS: this call also refreshes the editor's style button, which kept 3D World's logo)
        // (2026-12-25: that is all it does: the "targets" are the textures of the 5 logos ({vtable, slot, size}), and
        // the one of the current style is set in the panel. For Wii/DS a copy with our logo's slot takes the place of
        // NSMBU's for the length of this call; the copy is never freed: the panel may keep pointing at it.)
        logo_scan();
        if (applied && n == 5 && guest_ptr(a) && guest_ptr(R64(a + 24)) && guest_ptr(R64(m + 0x48)) &&
            R32(R64(m + 0x48) + 0x16c4) == 3) {
            static uint64_t *ti[3];
            uint64_t sl = logo_v_brti[applied] ? SLOT(logo_v_brti[applied]) : 0;
            if (sl && !ti[applied]) ti[applied] = calloc(4, 8);
            if (sl && ti[applied]) {
                memcpy(ti[applied], (const void *)(uintptr_t)R64(a + 24), 32);
                ti[applied][1] = sl & 0xffffffffull;
                hl_slot = a + 24, hl_orig = R64(a + 24);
                W64(hl_slot, (uint64_t)(uintptr_t)ti[applied]);
            }
            LOG("[estilos] panel's logo: variant %d, slot %#llx%s\n", applied, (unsigned long long)sl, sl ? "" : " (none: NSMBU's logo)");
        }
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
            if (v == 2 && !ds_ready()) return 0;
            {   // (2026-12-25: and only when the editor really is in NSMBU's slot: after a restart it can open in 3D World)
                uint64_t e0 = R64(x[0] + 0x48);
                if (v && !menu_armed && applied == v && !(guest_ptr(e0) && R32(e0 + 0x16c4) != 3)) return 0;
            }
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
        if ((id2 >= 0x59 && id2 <= 0x5d) || id2 == 0xffffffffu)
            LOG("[estilos] apply id %#x cur %d variant %d applied %d\n", id2, guest_ptr(ed) ? (int)R32(ed + 0x16c4) : -9, variant, applied);
        if (id2 >= 0x59 && id2 <= 0x5d) {
            int target = id2 == NSMBU_BTN ? variant : 0;
            uint32_t cur = guest_ptr(ed) ? R32(ed + 0x16c4) : 0;
            pending = target, via3d = 0, second_ready = 0, nb = 0;
            opt_load();
            if (opt_keep && !keep_bad && target != applied && id2 != 0x5d && cur != 4) {
                if (cur == 3 && id2 == NSMBU_BTN) {
                    nb = 1, nb_v = target, nb_prev = applied, nb_idle = 0, nb_t0 = nb_at = GetTickCount64();
                    nb_ed = ed;
                    W32(ed + 0x16c4, 2);  // (until MENUCLOSE_FN: the game only asks for a change to another style)
                }
                LOG("[estilos] style change %d (variant %d) -> %d (variant %d): without 3D World%s\n", (int)cur, applied,
                    (int)id2 - 0x59, target, nb ? ", the course as it is" : ", one ordinary change");
            } else if (target != applied && id2 != 0x5d && cur != 4) {
                // first step: a real change to 3D World (question, course cleared); the second step comes after
                final_style = (int)id2 - 0x59, final_variant = target, via3d = 1;
                W32(ev + 0x10, 0x5d);
                LOG("[estilos] style change %d (variant %d) -> %d (variant %d): through 3D World\n", (int)cur, applied,
                    final_style, target);
            }
        }
        return 0;
    }
    uint32_t id = R32(ev + 0x10);
    if (id == 0xffffffffu) {
        int v = which_pane(R64(ev + 0x08));
        if (v) {  // (2026-12-22: the pane and its parent, at every Wii/DS event, real or ghost: what tells them apart)
            static int nd;
            uint64_t pn = R64(ev + 0x08);
            if (nd++ < 40 && guest_ptr(pn)) {
                char hx[0xc0 * 2 + 1], hp[0xc0 * 2 + 1];
                for (int k = 0; k < 0xc0; k++) sprintf(hx + 2 * k, "%02x", ((uint8_t *)(uintptr_t)pn)[k]);
                uint64_t par = R64(pn + 0x18);
                hp[0] = 0;
                if (guest_ptr(par)) for (int k = 0; k < 0xc0; k++) sprintf(hp + 2 * k, "%02x", ((uint8_t *)(uintptr_t)par)[k]);
                const uint32_t *e = (const uint32_t *)(uintptr_t)ev;
                LOG("[estilos] (%llu ms, %s) %s ev %08x %08x %08x %08x %08x %08x %08x %08x\n   pane %s\n   parent %s\n",
                    GetTickCount64(), menu_armed ? "taken" : "quiet window", v == 1 ? "Wii" : "DS", e[0], e[1], e[2], e[3],
                    e[4], e[5], e[6], e[7], hx, hp);
            }
        }
        if (v == 2 && !ds_ready()) {  // (2026-12-25: works when mods\nsmb_ds has the DS ground; else as before)
            static int nds;
            if (nds++ < 10) LOG("[estilos] DS press ignored (no mods\\nsmb_ds\\romfs\\Model\\WD_Field_plain)\n");
            return 0;
        }
        // (2026-12-24 15:48: only when that style is already the current one: the editor's own press at its start
        // is on the current style's button; a press on NSMB Wii from another style is the player's, even at once
        // (Diego's three presses from SMW, right after coming back from Play, were all dropped))
        // (2026-12-25 17:56: the game was restarted and the editor opened in 3D World with "applied" still Wii: five of
        // Diego's presses on NSMB Wii were dropped. The editor's current style decides now.)
        uint64_t ed0 = guest_ptr(x[0]) ? R64(x[0] + 0x48) : 0;
        int other = guest_ptr(ed0) && R32(ed0 + 0x16c4) != 3;
        if (v && !menu_armed && applied == v && !other) {
            static int ng;
            if (ng++ < 20) LOG("[estilos] %s press ignored at %llu ms: the editor's own, at its start\n",
                               v == 1 ? "Wii" : "DS", (unsigned long long)GetTickCount64());
            return 0;
        }
        if (v) {  // (spy: what tells a press in the open menu from a tap where the closed menu's button was)
            const uint32_t *e = (const uint32_t *)(uintptr_t)ev;
            uint64_t pn = R64(ev + 0x08);
            LOG("[estilos] (%llu ms) %s event at main+%#llx: ev %08x %08x %08x %08x %08x %08x %08x %08x | pane+0x50.. %016llx %016llx\n",
                GetTickCount64(), v == 1 ? "Wii" : "DS", (unsigned long long)(addr - 0x7000000000ull), e[0], e[1], e[2], e[3], e[4], e[5], e[6],
                e[7], (unsigned long long)R64(pn + 0x50), (unsigned long long)R64(pn + 0x58));
            if (guest_ptr(x[0]) && guest_ptr(R64(x[0] + 0x2b8)) && guest_ptr(R64(R64(x[0] + 0x2b8) + 8 * 3))) {
                // (the NSMBU button's own object, to find what tells an open menu: a closed one's buttons take no
                // presses, the Wii/DS panes do — the user's clicks on the screen, 2026-12-22)
                uint64_t bt = R64(R64(x[0] + 0x2b8) + 8 * 3);
                char hx[0x490 * 2 + 1];
                for (int k = 0; k < 0x490; k++) sprintf(hx + 2 * k, "%02x", ((uint8_t *)(uintptr_t)bt)[k]);
                LOG("[estilos]   NSMBU button %#llx: %s\n", (unsigned long long)bt, hx);
            }
            if (guest_ptr(x[0])) {  // (the menu's state, to tell a real press from the one the editor sends at its start)
                uint64_t m = x[0];
                LOG("[estilos]   menu %#llx: +280 %08x +288 %016llx +290 %08x +298 %08x +29c %08x +2e0 %08x +2e8 %08x\n",
                    (unsigned long long)m, R32(m + 0x280), (unsigned long long)R64(m + 0x288), R32(m + 0x290),
                    R32(m + 0x298), R32(m + 0x29c), R32(m + 0x2e0), R32(m + 0x2e8));
            }
            W32(ev + 0x10, NSMBU_BTN);
            if (variant != v) LOG("[estilos] %s chosen (as NSMBU) at main+%#llx\n", v == 1 ? "NSMB Wii" : "NSMB DS",
                                  (unsigned long long)(addr - 0x7000000000ull));
            variant = v;
        }
    } else if (id >= 0x59 && id <= 0x5d && R32(ev + 0x14) == 5 && !which_pane(R64(ev + 0x08))) {
        // (a normal style button, its first event; not our own event, already rewritten to 0x5c by another of the
        // three handlers: it still carries the Wii/DS pane, and taking it for NSMBU's would turn the variant off)
        static int seen_btn;
        if (seen_btn++ < 6) LOG("[estilos] style button %#x event: ev+8 %#llx\n", id, (unsigned long long)R64(ev + 8));
        if (menu_win && guest_ptr(R64(ev + 8)) && R64(R64(ev + 8)) == PANE_VT) pane_i[id - 0x59] = R64(ev + 8);
        if (variant) LOG("[estilos] a normal style button (%#x): variant off\n", id);
        variant = 0;
    }
    return 0;
}
