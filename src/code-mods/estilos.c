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
// (2026-12-24, logo of the editor's side panel: main+0x8b15f0(holder, tex) stores the texture a pane will show
// (tex: the BRTI of a BNTX); the side panel's call (main+0x18102fc, so LR main+0x1810300) passes the logo of the
// editor's style, found by main+0x17bed80 as <prefix>_Lyt_Logo_00 in the logos loaded at boot (StaticModel.pack).
// The menu's five buttons and other screens get the same texture from their own calls: they are left alone.)
#define LOGOSET_FN 0x70008b15f0ull
#define LOGOSET_PANEL_LR 0x7001810300ull
// (2026-12-24 tarde: main+0x6b58d0(dst, TextureView *view, 0) puts a texture view on a pane's texture slot; 101
// callers. Probe + fix for the editor's side panel: its logo is not set through 0x8b15f0 when the style changes (no
// call from 0x1810300, 0x18102a0 never runs), so it must take an existing view (a menu holder's holder+0x308, or the
// BRTI's own view at BRTI+0x88). Calls whose view is one of the 5 boot logos are logged; with Wii/DS active, a call
// with NSMBU's logo from outside the Game Style menu's builder (main+0x18c83a0..0x18c918c) gets the Wii/DS logo's view.)
#define TEXAPPLY_FN 0x70006b58d0ull
#define MENU_BUILD_LO 0x70018c83a0ull
#define MENU_BUILD_HI 0x70018c9190ull
#define LOGO_MGR_G 0x7002e53b18ull  // (global: the manager; [+0x68] the logo set: +0x638 count, +0x640 BRTI *[count])
#define PANELUPD_FN 0x70018102a0ull  // (the side panel's logo update, through a vtable: +0x2cc dirty, +0x2c8 style)
#define LOGOVIEW_FN 0x70008b1610ull  // (builds the pane's view from holder+0x28; the side panel calls it at main+0x1810304)
#define LOGOVIEW_PANEL_LR 0x7001810308ull  // (style menu: puts the cursor on the current style's button)
static const uint64_t HOOKS[] = {HILITE_FN, 0x70018c9280ull, 0x70018c9e30ull, APPLY_FN, FMT_FN, HEAP_FN, SETSTYLE_FN, DIALOG_FN,
                                 COMMIT_FN, LOGOSET_FN, TEXAPPLY_FN};
// Going to or from an extra style (NSMB Wii/DS, which are NSMBU inside) is done as two real style changes: first to
// 3D World (the game asks "the course will be reset" and clears it, like for 3D World, and everything is unloaded),
// then, by itself, from 3D World to the style asked for, with the variant's files in place (everything loads again).
static int applied;          // the variant of the editor's style now (0: the game's own style)
static int pending = -1;     // the variant of the style change under way (-1 none)
static int via3d;            // 1: the change under way is the first step (to 3D World)
static int final_style = -1, final_variant;  // the second step
static int second_ready;     // the first step is done: the second can be asked for
static int seen_commit;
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
    if (sn != dn && !(zstd_pad && sn + 8 <= dn) && !(zstd_pad == 2 && sn <= dn)) { LOG("[estilos] swap: %s is %ld bytes, %s %ld\n", src, sn, dst, dn); free(b); return 0; }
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
static int music_to(int v, const char *dir) {  // (-> 1: the Wii music asked but the bank is not loaded yet)
    char man[512], dst[512], src[512], line[256];
    snprintf(man, sizeof man, "mods\\%s\\fuentes\\musica.txt", dir);
    FILE *f = fopen(man, "r");
    if (!f) return 0;
    int deferred = 0;

    static const char *mk[] = {"Sound", "Sound\\Resource", "Sound\\Resource\\Stream"};
    for (int i = 0; i < 3; i++) {
        snprintf(dst, sizeof dst, "mods\\%s\\romfs\\%s", dir, mk[i]);
        CreateDirectoryA(dst, NULL);
    }
    {   // (the bank: every copy in memory. 2026-12-22: the game keeps two, the pack's and the sound system's own
        // (page-aligned, some bytes changed at load), and plays from the second: only the changed ranges are
        // written now, found by anchors like the textures (fuentes\banco_musica.bin))
        ps_mus_find(dir);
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
    if (!v || (!fresh && n == want)) ps_mus_write(v, dir);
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
typedef struct { uint8_t *o, *n; uint32_t len, aoff, alen; uint8_t *at[4]; int nat; } TexPatch;
typedef struct {
    const char *file, *what;
    TexPatch *tp;
    int ntp, searched;  // (ntp -1: not read yet)
    uint8_t *data;
} PatchSet;
static PatchSet ps_tex = {"texturas.bin", "textures", NULL, -1, 0, NULL};
static PatchSet ps_mod = {"modelos.bin", "models", NULL, -1, 0, NULL};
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
static void ps_find(PatchSet *ps) {
    // (each patch twice in the table: by its NSMBU anchor and by its Wii one, the memory may hold either look)
    int16_t *head = malloc(sizeof(int16_t) * 65536);  // (not static: textures and models may be searched at once)
    int16_t *next = malloc(sizeof(int16_t) * 2 * ps->ntp);
    if (!next || !head) { free(next), free(head); return; }
    memset(head, -1, sizeof(int16_t) * 65536);
    for (int j = 0; j < 2 * ps->ntp; j++) {
        TexPatch *t = &ps->tp[j >> 1];
        uint64_t k; memcpy(&k, ((j & 1) ? t->n : t->o) + t->aoff, 8);
        uint32_t h = (uint32_t)((k ^ (k >> 29) ^ (k >> 47)) & 0xffff);
        next[j] = head[h], head[h] = (int16_t)j;
    }
    MEMORY_BASIC_INFORMATION mi;
    int found = 0;
    for (uint64_t a = 0x7000000000ull; a < 0x7800000000ull; a += mi.RegionSize) {
        if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi)) break;
        if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)))
            continue;
        uint8_t *p = (uint8_t *)mi.BaseAddress, *end = p + mi.RegionSize;
        for (uint8_t *q = p; q + 64 <= end; q += 16) {
            uint64_t k = *(const uint64_t *)q;
            uint32_t h = (uint32_t)((k ^ (k >> 29) ^ (k >> 47)) & 0xffff);
            for (int j = head[h]; j >= 0; j = next[j]) {
                TexPatch *t = &ps->tp[j >> 1];
                uint8_t *base = q - t->aoff;
                if (base < p || base + t->len > end || t->nat >= 4) continue;
                if (memcmp(q, t->o + t->aoff, t->alen) && memcmp(q, t->n + t->aoff, t->alen)) continue;
                if (memcmp(base, t->o, t->len) && memcmp(base, t->n, t->len)) continue;
                int dup = 0;
                for (int k2 = 0; k2 < t->nat; k2++) dup |= t->at[k2] == base;
                if (!dup) t->at[t->nat++] = base, found++;
            }
        }
    }
    free(next), free(head);
    LOG("[estilos] %s: %d of %d found in memory\n", ps->what, found, ps->ntp);
}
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
    int n = 0, gone = 0;
    for (int i = 0; i < ps->ntp; i++)
        for (int k = 0; k < ps->tp[i].nat; k++) {
            TexPatch *t = &ps->tp[i];
            uint8_t *a = t->at[k];
            MEMORY_BASIC_INFORMATION mi;  // (a page the game has given back: not read at all)
            int alive = VirtualQuery(a, &mi, sizeof mi) && mi.State == MEM_COMMIT &&
                        !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (uint8_t *)mi.BaseAddress + mi.RegionSize >= a + t->len;
            if (!alive || (memcmp(a, t->o, t->len) && memcmp(a, t->n, t->len))) {
                t->at[k--] = t->at[--t->nat], gone++, ps->searched = 0;
                continue;
            }
            memcpy(a, v ? t->n : t->o, t->len), n++;
        }
    if (gone) LOG("[estilos] %s: %d copies no longer there, left alone\n", ps->what, gone);
    LOG("[estilos] %s of %s written (%d)\n", ps->what, v ? "NSMB Wii" : "NSMBU", n);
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

// (the editor sends the Wii/DS button a press of its own when it starts (the ghost press of 2026-12-20, it began a
// style change by itself): presses in the first 1.5 s after the editor starts (its idle step called again after a
// pause) are not the player's)
static ULONGLONG last_commit, quiet_until, last_style_set;
#define menu_armed (GetTickCount64() >= quiet_until)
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
static DWORD WINAPI bg_main(LPVOID unused) {
    (void)unused;
    for (;;) {
        LONG v = InterlockedExchange(&bg_want, -1);
        if (v < 0) break;
        EnterCriticalSection(&bg_cs);
        int deferred = music_to((int)v, bg_dir);
        tex_to((int)v, bg_dir);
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
    ps_tex.searched = 0, ps_mod.searched = 0;
    ps_to(&ps_mod, applied, VAR_DIR[applied]);
    bg_start(applied, VAR_DIR[applied]);
}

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
    // (2026-12-22: the backgrounds, the same way: Model/WU_DV_<theme>[_D][_V] gets mods\<mod>\romfs\Model\WW_DV_...
    // when the mod has one; only the files the mod has are made (from NSMBU's, used from the next start))
    for (int t = 0; t < 10; t++)
        for (int d = 0; d < 4; d++) {
            static const char *const DSFX[4] = {"", "_D", "_V", "_D_V"};
            char ww[96];
            snprintf(ww, sizeof ww, "mods\\%s\\romfs\\Model\\WW_DV_%s%s.Nin_NX_NVN.zs", dir, THEME[t], DSFX[d]);
            if (fsize(ww) < 0) continue;
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Model\\WU_DV_%s%s.Nin_NX_NVN.zs", dir, THEME[t], DSFX[d]);
            if (v) snprintf(src, sizeof src, "%s", ww);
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
        if (fsize(ww) >= 0) {
            snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Env\\Cmn_DV.szs", dir);
            if (v) snprintf(src, sizeof src, "%s", ww);
            else snprintf(src, sizeof src, ORIG "Env\\Cmn_DV.szs");
            if (fsize(dst) < 0) {
                char envdir[512];
                snprintf(envdir, sizeof envdir, "mods\\%s\\romfs\\Env", dir);
                CreateDirectoryA(envdir, NULL);
                copy_new(dst, src);  // (v != 0: ya el de Wii; se usa desde el siguiente arranque)
            } else
                want++, n += put_over(dst, src, 0);
        }
    }
    static const char *const ANIME[3] = {"Normal", "Dark", "Yogan"};  // (blocks and coins: ? block, brick...)
    for (int k = 0; k < 3; k++) {
        snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Pack\\WU_FieldAnime_%s.pack", dir, ANIME[k]);
        snprintf(src, sizeof src, "mods\\%s\\fuentes\\WU_FieldAnime_%s.pack", dir, ANIME[k]);
        if (!v || fsize(src) < 0) snprintf(src, sizeof src, ORIG "Pack\\WU_FieldAnime_%s.pack", ANIME[k]);
        if (fsize(dst) < 0) continue;
        want++, n += put_over(dst, src, 0);
    }
    // (the models: written over the copy of WU_Model.pack the game keeps in memory, now, before the style loads
    // them; the file itself stays NSMBU's, read at the next start)
    snprintf(dst, sizeof dst, "mods\\%s\\romfs\\Pack\\WU_Model.pack", dir);
    snprintf(src, sizeof src, ORIG "Pack\\WU_Model.pack");
    ps_to(&ps_mod, v, dir);
    // (music and the textures in memory: on a thread of their own, so the game is not held up while 200 MB of
    // music are copied and its memory is searched (held up for seconds at boot, the game crashed 2026-12-20))
    bg_start(v, dir);
    swapped = v;
    mark_write(dir, v);
    LOG("[estilos] swap: files of %s written (%d of %d)\n", v == 1 ? "NSMB Wii" : v == 2 ? "NSMB DS" : "NSMBU", n, want);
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
__declspec(dllexport) void mod_init(void) {
    LOG("[estilos] loaded\n");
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
                LOG("[estilos] reloaded while the game runs: variant %d kept\n", v);
            } else
                LOG("[estilos] the game was restarted: variant %d dropped\n", v);
        }
        fclose(f);
    }
    if (mark_read(VAR_DIR[variant ? variant : 1]) == variant && !variant) {
        swapped = variant;  // (the files are NSMBU's already: nothing to do at the start)
        LOG("[estilos] files are NSMBU's already\n");
        return;
    }
    swap_to(variant);
}


// ---- the side panel's logo for NSMB Wii/DS (2026-12-24): texturas.bin no longer overwrites WU_Lyt_Logo_00 (that
// texture is shared: the menu's NSMBU button showed the Wii logo too); instead, only the side panel's call gets the
// BRTI of the extra button's own texture (NSMB_LogoWii_00^c / NSMB_LogoDS_00^c, in Edit_LeftParts_00's
// __Combined.bntx, tools/make_skin_buttons.py), found in memory and kept while it is still there.
#define R16(a) (*(volatile uint16_t *)(uintptr_t)(a))
static const char *const LOGO_NAME[3] = {"WU_Lyt_Logo_00", "NSMB_LogoWii_00^c", "NSMB_LogoDS_00^c"};
static uint64_t logo_brti[3];
static ULONGLONG logo_scan_at;
static int brti_named(uint64_t t, const char *name) {  // (BRTI+0x60: the name, a u16 length then the characters)
    if (!guest_ptr(t) || (t & 7) || memcmp((const void *)(uintptr_t)t, "BRTI", 4)) return 0;
    uint64_t n = R64(t + 0x60);
    size_t l = strlen(name);
    return guest_ptr(n) && R16(n) == l && !memcmp((const void *)(uintptr_t)(n + 2), name, l);
}
static void logo_scan(void) {  // (the game's thread, during a style change's loading: about a second, once)
    MEMORY_BASIC_INFORMATION mi;
    int found = 0;
    for (uint64_t a = 0x7000000000ull; a < 0x7800000000ull && found < 2; a += mi.RegionSize) {
        if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi)) break;
        if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)))
            continue;
        const uint8_t *p = (const uint8_t *)mi.BaseAddress, *end = p + mi.RegionSize;
        for (const uint8_t *q = p; q + 0x68 <= end; q += 8) {
            if (*(const uint32_t *)q != 0x49545242u) continue;  // "BRTI"
            uint64_t t = (uint64_t)(uintptr_t)q;
            for (int v = 1; v <= 2; v++)
                if (!logo_brti[v] && brti_named(t, LOGO_NAME[v])) logo_brti[v] = t, found++;
        }
    }
    LOG("[estilos] logo textures: Wii %#llx DS %#llx\n", (unsigned long long)logo_brti[1], (unsigned long long)logo_brti[2]);
}
static uint64_t logo_for(int v) {
    if (v < 1 || v > 2) return 0;
    if (logo_brti[v] && !brti_named(logo_brti[v], LOGO_NAME[v])) logo_brti[v] = 0;  // (the layout was unloaded)
    if (!logo_brti[v] && GetTickCount64() - logo_scan_at > 5000) {  // (not found: not searched again at once)
        logo_scan_at = GetTickCount64();
        logo_scan();
    }
    return logo_brti[v];
}

// ---- (2026-12-24 perf) calls per second of each hook, every 10 s in mods-code\\perf.log (Diego: red Koopas, 35 fps)
static volatile LONG64 perf_n[16];
static ULONGLONG perf_t0;
static void perf_count(uint64_t addr) {
    unsigned n = sizeof HOOKS / sizeof HOOKS[0];
    for (unsigned i = 0; i < n && i < 16; i++) if (HOOKS[i] == addr) { perf_n[i]++; break; }
    ULONGLONG now = GetTickCount64();
    if (!perf_t0) { perf_t0 = now; return; }
    if (now - perf_t0 < 10000) return;
    double s = (now - perf_t0) / 1000.0;
    FILE *f = fopen("mods-code\\perf.log", "a");
    if (f) {
        fprintf(f, "[estilos] calls/s:");
        for (unsigned i = 0; i < n && i < 16; i++) fprintf(f, "  main+%#llx %.0f", (unsigned long long)(HOOKS[i] - 0x7000000000ull), perf_n[i] / s);
        fprintf(f, "\n");
        fclose(f);
    }
    for (int i = 0; i < 16; i++) perf_n[i] = 0;
    perf_t0 = now;
}
__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    perf_count(addr);
    if (bg_retry_v >= 0 && GetTickCount64() >= bg_retry_at) {  // (the music bank asked for again, see bg_main)
        LONG v = InterlockedExchange(&bg_retry_v, -1);
        if (v >= 0 && bg_dir) bg_start((int)v, bg_dir);
    }
    (void)sp;
    if (addr == TEXAPPLY_FN) {
        uint64_t view = x[1];
        if (!guest_ptr(view) || (view & 7)) return 0;
        uint64_t mgr = R64(LOGO_MGR_G);
        if (!guest_ptr(mgr)) return 0;
        uint64_t set = R64(mgr + 0x68);
        if (!guest_ptr(set)) return 0;
        uint32_t cnt = R32(set + 0x638);
        uint64_t arr = R64(set + 0x640);
        if (cnt > 8 || !guest_ptr(arr)) return 0;
        static int logged_set;
        if (!logged_set) {
            logged_set = 1;
            for (uint32_t i = 0; i < cnt; i++) {
                uint64_t b = R64(arr + 8 * i);
                char nm[40] = "?";
                uint64_t n = guest_ptr(b) ? R64(b + 0x60) : 0;
                if (guest_ptr(n) && R16(n) < 39) memcpy(nm, (const void *)(uintptr_t)(n + 2), R16(n)), nm[R16(n)] = 0;
                LOG("[estilos] logo set %u: BRTI %#llx '%s' view %#llx\n", i, (unsigned long long)b, nm,
                    (unsigned long long)(guest_ptr(b) ? R64(b + 0x88) : 0));
            }
        }
        int k = -1, kind = 0;
        uint64_t hold = view - 0x308;
        int hold_ok = guest_ptr(hold);
        if (hold_ok && (view & 0xfff) < 0x308) {  // (holder+0x28 on another page than the view: is it readable?)
            MEMORY_BASIC_INFORMATION mi;
            hold_ok = VirtualQuery((void *)(uintptr_t)(hold + 0x28), &mi, sizeof mi) && mi.State == MEM_COMMIT &&
                      !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        }
        for (uint32_t i = 0; i < cnt && k < 0; i++) {
            uint64_t b = R64(arr + 8 * i);
            if (!guest_ptr(b)) continue;
            if (view == R64(b + 0x88)) k = (int)i, kind = 1;                       // (the BRTI's own view)
            else if (hold_ok && R64(hold + 0x28) == b) k = (int)i, kind = 2;  // (a holder's view)
        }
        if (k < 0) return 0;
        uint64_t lr = x[30];
        int in_menu = lr >= MENU_BUILD_LO && lr < MENU_BUILD_HI;
        int v = pending >= 0 ? pending : applied;
        static int na;
        if (na < 60 && ++na)
            LOG("[estilos] pane view: lr main+%#llx dst %#llx view %#llx = logo %d (%s)%s, variant %d\n",
                (unsigned long long)(lr - 0x7000000000ull), (unsigned long long)x[0], (unsigned long long)view, k,
                kind == 1 ? "BRTI's view" : "holder", in_menu ? " [menu]" : "", v);
        if (k != 3 || in_menu || v < 1 || v > 2) return 0;
        uint64_t t = logo_for(v);
        uint64_t wv = guest_ptr(t) ? R64(t + 0x88) : 0;
        static int nf;
        if (nf < 20 && ++nf)
            LOG("[estilos] side panel: NSMBU's logo view %#llx -> %s view %#llx (BRTI %#llx)\n", (unsigned long long)view,
                v == 1 ? "Wii" : "DS", (unsigned long long)wv, (unsigned long long)t);
        if (guest_ptr(wv)) x[1] = wv;
        return 0;
    }
    if (addr == PANELUPD_FN) {
        static int np, nq;
        if (nq < 3 && ++nq) LOG("[estilos] side panel update called (obj %#llx)\n", (unsigned long long)x[0]);
        if (guest_ptr(x[0]) && *(volatile uint8_t *)(uintptr_t)(x[0] + 0x2cc) && np < 20 && ++np)
            LOG("[estilos] side panel update: style %d, holder %#llx\n", (int)R32(x[0] + 0x2c8), (unsigned long long)R64(x[0] + 0x2e8));
        return 0;
    }
    if (addr == LOGOVIEW_FN) {  // (2026-12-24: LOGOSET_FN is a 6-instruction leaf the host never reports; this one is)
        static int nv;
        if (x[30] != LOGOVIEW_PANEL_LR || !guest_ptr(x[0])) return 0;
        uint64_t tex = R64(x[0] + 0x28);
        int v = pending >= 0 ? pending : applied;
        if (!v || !brti_named(tex, LOGO_NAME[0])) {
            if (nv < 20 && ++nv) LOG("[estilos] side panel logo %#llx (variant %d): left\n", (unsigned long long)tex, v);
            return 0;
        }
        uint64_t t = logo_for(v);
        if (nv < 20 && ++nv) LOG("[estilos] side panel logo: NSMBU's %#llx -> %s %#llx\n", (unsigned long long)tex,
                                 v == 1 ? "Wii" : "DS", (unsigned long long)t);
        if (t) *(volatile uint64_t *)(uintptr_t)(x[0] + 0x28) = t;
        return 0;
    }
    if (addr == LOGOSET_FN) {  // (a pane's texture is set: only the side panel's, with NSMBU's logo, is changed)
        static int nall;
        if (x[30] != 0x7001901eb4ull && nall < 40 && ++nall) {
            char nm[40] = "?";
            uint64_t t = x[1];
            uint32_t mg = guest_ptr(t) ? R32(t) : 0;
            uint64_t n = guest_ptr(t) ? R64(t + 0x60) : 0;
            if (guest_ptr(n) && R16(n) < 39) memcpy(nm, (const void *)(uintptr_t)(n + 2), R16(n)), nm[R16(n)] = 0;
            LOG("[estilos] logo set: lr main+%#llx tex %#llx magic %08x name '%s' nsmbu %d\n",
                (unsigned long long)(x[30] - 0x7000000000ull), (unsigned long long)t, mg, nm, brti_named(t, LOGO_NAME[0]));
        }
        if (x[30] != LOGOSET_PANEL_LR) return 0;
        int v = pending >= 0 ? pending : applied;  // (during step 2 the variant is still pending)
        static int nl;
        if (!v || !brti_named(x[1], LOGO_NAME[0])) {
            if (nl < 20 && ++nl) LOG("[estilos] side panel logo %#llx (variant %d): left\n", (unsigned long long)x[1], v);
            return 0;
        }
        uint64_t t = logo_for(v);
        if (nl < 20 && ++nl) LOG("[estilos] side panel logo: NSMBU's %#llx -> %s %#llx\n", (unsigned long long)x[1],
                               v == 1 ? "Wii" : "DS", (unsigned long long)t);
        if (t) x[1] = t;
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
            if (v == 2) return 0;
            if (v && !menu_armed && applied == v) return 0;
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
        if (id2 >= 0x59 && id2 <= 0x5d) {
            int target = id2 == NSMBU_BTN ? variant : 0;
            uint32_t cur = guest_ptr(ed) ? R32(ed + 0x16c4) : 0;
            pending = target, via3d = 0, second_ready = 0;
            if (target != applied && id2 != 0x5d && cur != 4) {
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
        if (v == 2) {  // (NSMB DS is not made yet: its button does nothing; pressed by chance it took the Wii's models away)
            static int nds;
            if (nds++ < 10) LOG("[estilos] DS press ignored (not ready)\n");
            return 0;
        }
        // (2026-12-24 15:48: only when that style is already the current one: the editor's own press at its start
        // is on the current style's button; a press on NSMB Wii from another style is the player's, even at once
        // (Diego's three presses from SMW, right after coming back from Play, were all dropped))
        if (v && !menu_armed && applied == v) {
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
        if (variant) LOG("[estilos] a normal style button (%#x): variant off\n", id);
        variant = 0;
    }
    return 0;
}
