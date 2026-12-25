// rueda_pagina.c (2026-12-25, second version): a second page for the editor's parts ring ("rueda"), NSMB Wii style.
//
// What the tracer log of 2026-12-25 showed (notas/rueda.md, "registro del 25-12"):
//   - The ring is filled by main+0x18e5f20 (editor, icon, category, slot), from the slot loop at main+0x18e5180. It
//     builds a 0x20-byte descriptor ON THE STACK for every slot and calls the icon's vtable +0x178 (main+0x19135a0).
//     main+0x19128e0 ("set part", which the first version hooked) is never called.
//   - The part of each slot comes from a static table in main's read-only data, looked up by
//     main+0x1922b20 (category w0 0..11, slot w1 -> pointer to a u32 part index). main+0x19228e0 is the same for the
//     3D World style (style 4) and main+0x19227b0 for another editor mode ([editor+0x16ec] == 1). The three have 16,
//     16 and 10 callers: the ring, the choice of a slot, the palette... all ask the same function, so changing its
//     answer changes the icon AND what gets placed, together.
//   - Descriptor: +0x00 part index, +0x04 flag (mode == 1), +0x08 style ([editor+0x16c4]), +0x0c [editor+0x16cc],
//     +0x10 [editor+0x16d0], +0x18 texture holder. There is no per-slot attribute: the "shake" variant of a part is
//     not part of the list, so page 2 can only hold existing part indices (see notas/rueda.md).
//
// So this mod hooks main+0x1922b20 and, with page 2 on, the Items category and the NSMB Wii variant, answers with a
// pointer into its own copy of the table, in which some slots are swapped for other parts (rueda.ini page2=...).
// Cost per call: a few compares. No VirtualQuery, no memory scans, no log unless debug=1 (and then at most 300 lines,
// buffered). Keys: Av Pag (Page Down) = page 2, Re Pag (Page Up) = page 1, only while the game's window is in front.
// The ring shows the change at its next fill: open the ring again, or L/R to another category and back.
//
// mods-code\rueda.ini (optional):
//   enabled=1        0 turns the mod off
//   only_wii=1       0 = page 2 in every style that uses the normal table (not 3D World)
//   category=4       the Items category (its parts: 31 32 33 34 35 36 37 101)
//   page2=34,33      part indices for slots 0, 1, ... of page 2 (the other slots keep page 1's part); default: two
//                    stand-ins for the Ice Flower and the Mini Mushroom (Fire Flower and Super Mushroom for now)
//   debug=0          1 = mods-code\rueda_pagina.log: page changes and the first lookups (category, slot, part)
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define G(off) (0x7000000000ull + (off))
#define LIST_FN G(0x1922b20)    // part table lookup, normal styles (w0 category, w1 slot) -> u32*
#define RINGSM_FN G(0x1914470)  // the ring's state machine: called often while it is open (keys are read here)
// (stage 2, 2026-12-25) a placed part's attribute ("the variant when shaken"): main+0xea5e60(part, w1 attribute) is
// the editor's common "change attribute" (reached by the debug command ChangeAttributeOfParts at main+0x194cab0 via
// main+0xf4c280); it calls the part's vtable +0x5f8, whose usual body sets bit 0x4 of the course object's flags when
// the attribute is 1 and the part type allows it (EditDB entry +0x41). The course object of a part is [part+0x320]:
// +0x1c flags, +0x28 s16 course type (20 Super Mushroom, 34 Fire Flower). The Fire Flower and the Super Mushroom do not
// allow it in NSMBU: in the NSMB Wii style this mod sets the bit itself, so the mark is saved with the course (the flags
// field is the course file's own) and read back by hielo.dll / mini.dll in the level (Ice Flower / Mini Mushroom).
#define ATTR_FN G(0xea5e60)
#define PART_DATA 0x320
#define PD_FLAGS 0x1c
#define PD_TYPE 0x28
#define MARK_BIT 0x4u

// the normal styles' tables (main+0x23d822c..; from main+0x1922b20's switch): address and number of slots
static const struct { uint32_t off; int n; } TBL[12] = {
    {0x23d822c, 8}, {0x23d824c, 8}, {0x23d826c, 10}, {0x23d8294, 7}, {0x23d82b0, 8}, {0x23d82d0, 8},
    {0x23d82f0, 7}, {0x23d830c, 7}, {0x23d8328, 6}, {0x23d8340, 9}, {0x23d8364, 7}, {0x23d8380, 7},
};
static const uint32_t ITEMS_EXPECTED[8] = {31, 32, 33, 34, 35, 36, 37, 101};  // (category 4 as read on 2026-12-25)

static uint32_t page2tbl[16];
static int page2n;
static int cfg_enabled = 1, cfg_only_wii = 1, cfg_cat = 4, cfg_debug = 0;
static uint32_t cfg_page2[16] = {34, 33};
static int cfg_np2 = 2;
static int cfg_mark = 1, cfg_flower_id = 34, cfg_mush_id = 20;
static volatile int page = 1;
static int ready;
static FILE *lg;
static int nlog;

static void LOG(const char *f, ...) {
    if (!lg || nlog >= 300) return;
    nlog++;
    va_list a;
    va_start(a, f);
    vfprintf(lg, f, a);
    va_end(a);
}
typedef int (*VF)(void);
static int wii_variant(void) {  // (estilos.dll's estilos_variant(): 0 none, 1 NSMB Wii, 2 NSMB DS)
    // (review 3, 2026-12-25: looked up at every call, never kept: estilos.dll is reloaded while the game runs and may
    // come back at another address; a kept pointer would call into freed code and crash the game)
    HMODULE m = GetModuleHandleA("estilos.dll");
    VF fn = m ? (VF)(void *)GetProcAddress(m, "estilos_variant") : NULL;
    return fn && fn() == 1;
}
static void load_ini(void) {
    FILE *f = fopen("mods-code\\rueda.ini", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "enabled=", 8)) cfg_enabled = atoi(line + 8);
        else if (!strncmp(line, "only_wii=", 9)) cfg_only_wii = atoi(line + 9);
        else if (!strncmp(line, "category=", 9)) cfg_cat = atoi(line + 9);
        else if (!strncmp(line, "debug=", 6)) cfg_debug = atoi(line + 6);
        else if (!strncmp(line, "mark=", 5)) cfg_mark = atoi(line + 5);
        else if (!strncmp(line, "flower_id=", 10)) cfg_flower_id = atoi(line + 10);
        else if (!strncmp(line, "mushroom_id=", 12)) cfg_mush_id = atoi(line + 12);
        else if (!strncmp(line, "page2=", 6)) {
            cfg_np2 = 0;
            for (char *p = line + 6; *p && cfg_np2 < 16;) {
                char *e;
                long v = strtol(p, &e, 0);
                if (e == p) break;
                if (v >= 0 && v < 0x100) cfg_page2[cfg_np2++] = (uint32_t)v;
                p = e;
                while (*p == ',' || *p == ' ') p++;
            }
        }
    }
    fclose(f);
}
static void build_page2(void) {  // (page 1's table for the category, with the first slots swapped)
    ready = 0;
    if (cfg_cat < 0 || cfg_cat > 11) return;
    const volatile uint32_t *orig = (const volatile uint32_t *)(uintptr_t)G(TBL[cfg_cat].off);
    page2n = TBL[cfg_cat].n;
    for (int i = 0; i < page2n; i++) page2tbl[i] = orig[i];
    if (cfg_cat == 4)  // (the table must be the one read on 2026-12-25: another game version keeps the mod off)
        for (int i = 0; i < 8; i++)
            if (page2tbl[i] != ITEMS_EXPECTED[i]) {
                LOG("[rueda] Items table not as expected (slot %d: %u): mod off\n", i, page2tbl[i]);
                return;
            }
    for (int i = 0; i < cfg_np2 && i < page2n; i++) page2tbl[i] = cfg_page2[i];
    ready = 1;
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
        LOG("[rueda] page 2 (Av Pag)\n");
        if (lg) fflush(lg);
    }
    if (up && !prev_up && page != 1) {
        page = 1;
        LOG("[rueda] page 1 (Re Pag)\n");
        if (lg) fflush(lg);
    }
    prev_up = up, prev_dn = dn;
}

__declspec(dllexport) int mod_hook_list(uint64_t *out, int max) {
    int n = 0;
    if (n < max) out[n++] = LIST_FN;
    if (n < max) out[n++] = RINGSM_FN;
    if (cfg_mark && n < max) out[n++] = ATTR_FN;  // (called only when a part's attribute changes: no per-frame cost)
    return n;
}
__declspec(dllexport) void mod_init(void) {
    page = 1;
    nlog = 0;
    load_ini();
    if (cfg_debug) {
        lg = fopen("mods-code\\rueda_pagina.log", "w");
        if (lg) setvbuf(lg, NULL, _IOFBF, 1 << 16);
    }
    build_page2();
    LOG("[rueda] pagina v2 loaded: enabled %d only_wii %d category %d, %d part(s) on page 2, table %s\n", cfg_enabled,
        cfg_only_wii, cfg_cat, cfg_np2, ready ? "ok" : "NOT ok (off)");
    if (lg) fflush(lg);
}
__declspec(dllexport) int mod_on_call(uint64_t addr, uint64_t *x, uint64_t sp) {
    (void)sp;
    if (!cfg_enabled || !ready) return 0;
    if (addr == RINGSM_FN) {
        poll_keys();
        return 0;
    }
    if (addr == ATTR_FN) {
        // (the mark: before the game's own code runs, so its undo copy and its redraw see the new flags)
        uint64_t part = x[0];
        if (part < G(0) || part >= 0x7f00000000ull) return 0;
        uint64_t d = *(volatile uint64_t *)(uintptr_t)(part + PART_DATA);
        if (d < G(0) || d >= 0x7f00000000ull) return 0;
        int type = *(volatile int16_t *)(uintptr_t)(d + PD_TYPE);
        uint32_t attr = (uint32_t)x[1];
        if (cfg_debug && nlog < 200) LOG("[rueda] attribute change: part %#llx type %d attr %u flags %08x page %d\n",
                                         (unsigned long long)part, type, attr,
                                         *(volatile uint32_t *)(uintptr_t)(d + PD_FLAGS), page);
        if (!cfg_mark || (type != cfg_flower_id && type != cfg_mush_id)) return 0;
        if (cfg_only_wii && !wii_variant()) return 0;
        volatile uint32_t *fl = (volatile uint32_t *)(uintptr_t)(d + PD_FLAGS);
        uint32_t want = attr ? (*fl | MARK_BIT) : (*fl & ~MARK_BIT);
        if (want != *fl) {
            *fl = want;
            LOG("[rueda] %s %s (part %#llx, flags %08x)\n", type == cfg_flower_id ? "Fire Flower" : "Super Mushroom",
                attr ? "marked: Ice Flower / Mini Mushroom" : "mark removed", (unsigned long long)part, want);
            if (lg) fflush(lg);
        }
        return 0;
    }
    if (addr != LIST_FN) return 0;
    int cat = (int)(uint32_t)x[0], slot = (int)(uint32_t)x[1];
    if (cfg_debug && nlog < 200) LOG("[rueda] lookup cat %d slot %d (lr main+%#llx)\n", cat, slot,
                                     (unsigned long long)(x[30] - G(0)));
    poll_keys();  // (the ring's fill also comes here: a press just before opening it still counts)
    if (page != 2 || cat != cfg_cat) return 0;
    if (cfg_only_wii && !wii_variant()) return 0;
    // (the game clamps the slot to the table's last entry; the same here)
    int s = slot < 0 ? 0 : slot >= page2n ? page2n - 1 : slot;
    x[0] = (uint64_t)(uintptr_t)&page2tbl[s];
    return 1;  // (the function is skipped: its caller reads the part index from our table)
}
