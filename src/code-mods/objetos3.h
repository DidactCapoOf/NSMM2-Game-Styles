// objetos3.h: what rueda_pagina.c, hielo.c and mini.c share (objects of stage 3, 2026-12-25; notas/hielo.md, mini.md).
//
// Read in main (v3.0.3), proven by the code itself:
//   - Every actor keeps its creation flags at +0x58 (base constructor main+0x8da380: [param+0x48] -> [actor+0x58]) and
//     its actor id at +0x40. The course's objects are created by main+0xe4f140 with param+0x48 = the course object's
//     flags, so in the level the mark (bit 0x4) is simply [item+0x58] & 4: no search for the course object is needed.
//   - Editor parts: [part+0x320]+0x1c. Bit 0x4 is the "other item" bit of these two parts in the SMB1 style (Superball
//     Flower main+0xed0610, Master Sword main+0xef42e0) and nothing in NSMBU: those functions only look at it when the
//     style is 0. (The Fire Flower's own variant in NSMBU, the one with the mushroom badge, is bits 0xc0000.)
//   - Models: main+0x11d93d0(model set, _, SafeString *resource, SafeString *model, ...) looks the resource up by name in
//     the tree [main+0x2c17578]+0x530e8 for each style prefix; [model set+0x20] = the owner (actor or editor part).
#ifndef OBJETOS3_H
#define OBJETOS3_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#define G(off) (0x7000000000ull + (off))
#ifndef LD32
#define LD8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define LD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define LD64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define ST32(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))
#define ST64(a, v) (*(volatile uint64_t *)(uintptr_t)(a) = (uint64_t)(v))
#endif
#define O3_MARK 0x4u
#define O3_MODEL G(0x11d93d0)
#define O3_STYLE_PTR G(0x2c57d58)
#define O3_SAFESTRING_VT G(0x28522b0)
static int o3_ptr(uint64_t p) { return p >= G(0) && p < 0x7f00000000ull && !(p & 7); }

// VirtualQuery costs 15-20 ms in the recomp: committed regions are remembered for 2 s, and refusals too
static int vq_cached(uint64_t a, size_t n) {
    static uint64_t cb[32], ce[32]; static ULONGLONG ct[32]; static char ok[32]; static unsigned cn;
    ULONGLONG now = GetTickCount64();
    for (unsigned i = 0; i < 32; i++)
        if (a >= cb[i] && a < ce[i] && now - ct[i] < 2000) return ok[i] && a + n <= ce[i];
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi)) return 0;
    uint64_t b = (uint64_t)(uintptr_t)mi.BaseAddress, e = b + mi.RegionSize;
    unsigned k = cn++ % 32;
    cb[k] = b, ce[k] = e, ct[k] = now;
    ok[k] = mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
    return ok[k] && e >= a + n;
}
static int readable(uint64_t a, size_t n) { return a >= G(0) && a < 0x7f00000000ull && vq_cached(a, n); }

// the NSMB Wii variant (estilos.dll: 0 none, 1 Wii, 2 DS). Looked up at every call: estilos.dll can be reloaded
static int o3_wii(void) {
    HMODULE m = GetModuleHandleA("estilos.dll");
    typedef int (*VF)(void);
    VF fn = m ? (VF)(void *)GetProcAddress(m, "estilos_variant") : NULL;
    int v = 0;
    if (fn) v = fn() == 1;
    else {  // (the host loads copies named "<n>_estilos.dll": the name above may not be found)
        static ULONGLONG t; static int fv;
        ULONGLONG now = GetTickCount64();
        if (!t || now - t > 1000) {
            t = now, fv = 0;
            FILE *f = fopen("mods-code\\estilos_estado.txt", "r");
            unsigned long pid = 0; int var = 0;
            if (f) { if (fscanf(f, "%lu %d", &pid, &var) == 2 && pid == GetCurrentProcessId()) fv = var == 1; fclose(f); }
        }
        v = fv;
    }
    if (!v) return 0;
    uint64_t s = LD64(O3_STYLE_PTR), i = o3_ptr(s) ? LD64(s + 0x30) : 0;
    return o3_ptr(i) && LD32(i + 0x1c) == 3;  // (NSMBU inside)
}

// ---- resources: the tree of loaded model files, by full name ("WU_...")
static uint64_t o3_resource(const char *full) {
    uint64_t m = LD64(G(0x2c17578));
    if (!o3_ptr(m) || !readable(m + 0x530e8, 8)) return 0;
    uint64_t n = LD64(m + 0x530e8);
    for (int depth = 0; depth < 40 && o3_ptr(n); depth++) {
        if (!readable(n, 0x38)) return 0;
        uint64_t k = LD64(n + 0x28);
        if (!readable(k, 64)) return 0;
        int c = strcmp(full, (const char *)(uintptr_t)k);
        if (!c) return LD64(n + 0x30);
        n = LD64(n + (c < 0 ? 0x8 : 0x10));
    }
    return 0;
}
// its FRES (output.bfres, pointers already set by the game): the archive object keeps a pointer to the SARC
static uint64_t o3_fres_at(uint64_t p) {
    if (!readable(p, 0x40)) return 0;
    if (LD32(p) == 0x53455246) return p;  // 'FRES'
    if (LD32(p) != 0x43524153) return 0;  // 'SARC'
    uint32_t data = LD32(p + 0xc), hl = LD32(p + 4) & 0xffff, n = LD32(p + hl + 4) >> 16;
    for (uint32_t i = 0; i < n && i < 16; i++) {
        uint64_t f = p + data + LD32(p + hl + 0xc + 0x10 * i + 8);
        if (readable(f, 0x100) && LD32(f) == 0x53455246) return f;
    }
    return 0;
}
static uint64_t o3_fres(uint64_t res) {
    if (!readable(res, 0x90)) return 0;
    for (uint32_t o = 0; o < 0x90; o += 8) {
        uint64_t p = LD64(res + o), f;
        if (p < G(0) || p >= 0x7f00000000ull || !readable(p, 0x80)) continue;
        if ((f = o3_fres_at(p))) return f;
        if (o >= 0x60 && o <= 0x78)  // (the archive object itself, one step more)
            for (uint32_t q = 0; q < 0x80; q += 8) {
                uint64_t r = LD64(p + q);
                if (r >= G(0) && r < 0x7f00000000ull && !(r & 3) && (f = o3_fres_at(r))) return f;
            }
    }
    return 0;
}
static int o3_name_is(uint64_t p, const char *s) {  // (a bfres / bntx string: u16 length + characters)
    size_t n = strlen(s);
    uint16_t l;
    if (!readable(p, n + 3)) return 0;
    memcpy(&l, (void *)(uintptr_t)p, 2);
    return l == n && !memcmp((void *)(uintptr_t)(p + 2), s, n + 1);
}
static int o3_first_model_is(uint64_t fres, const char *s) {
    uint64_t d = LD64(fres + 0x30);
    return readable(d, 0x30) && o3_name_is(LD64(d + 0x20), s);
}
// a texture's pixels (first mip) in a FRES's textures.bntx
static uint64_t o3_texture(uint64_t fres, const char *name, uint32_t *size) {
    uint64_t x = LD64(fres + 0xb8), b = readable(x, 16) ? LD64(x) : 0;
    if (!readable(b, 0x40) || LD32(b) != 0x58544e42) return 0;  // 'BNTX'
    uint32_t n = LD32(b + 0x24);
    uint64_t arr = LD64(b + 0x28);
    if (n > 4096 || !readable(arr, 8 * n)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t t = LD64(arr + 8 * i);
        if (!readable(t, 0xa0) || !o3_name_is(LD64(t + 0x60), name)) continue;
        uint64_t mips = LD64(t + 0x70), px = readable(mips, 8) ? LD64(mips) : 0;
        *size = LD32(t + 0x50);
        return readable(px, *size) ? px : 0;
    }
    return 0;
}

// ---- objetos3.bin (tools/objetos3_datos.py): textures with what was there before
typedef struct { char res[32], tex[32]; uint32_t size, pad; } O3Ent;
static uint8_t *o3_bin; static uint32_t o3_n;
static const O3Ent *o3_ent(const char *tex) {
    if (!o3_bin) {
        FILE *f = fopen("mods\\nsmb_wii\\fuentes\\objetos3.bin", "rb");
        if (!f) return NULL;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        o3_bin = sz > 8 && sz < (1 << 24) ? malloc((size_t)sz) : NULL;
        if (o3_bin && (fread(o3_bin, 1, (size_t)sz, f) != (size_t)sz || memcmp(o3_bin, "OBJ3", 4))) free(o3_bin), o3_bin = NULL;
        fclose(f);
        if (!o3_bin) return NULL;
        memcpy(&o3_n, o3_bin + 4, 4);
        uint64_t at = 8; uint32_t k = 0;  // (only whole entries)
        for (; k < o3_n && at + sizeof(O3Ent) <= (uint64_t)sz; k++) {
            at += sizeof(O3Ent) + 2ull * ((const O3Ent *)(o3_bin + at))->size;
            if (at > (uint64_t)sz) break;
        }
        o3_n = k;
    }
    const uint8_t *p = o3_bin + 8;
    for (uint32_t i = 0; i < o3_n; i++) {
        const O3Ent *e = (const O3Ent *)p;
        if (!strcmp(e->tex, tex)) return e;
        p += sizeof *e + 2 * (size_t)e->size;
    }
    return NULL;
}
static const uint8_t *o3_old(const O3Ent *e) { return (const uint8_t *)(e + 1); }
static const uint8_t *o3_new(const O3Ent *e) { return (const uint8_t *)(e + 1) + e->size; }
// writes the new (on) or the old (off) look, only over bytes that are exactly the other one. 1 done, 0 already, -1 not these
static int o3_put(uint64_t px, const O3Ent *e, int on) {
    void *p = (void *)(uintptr_t)px;
    const uint8_t *want = on ? o3_new(e) : o3_old(e), *from = on ? o3_old(e) : o3_new(e);
    if (!memcmp(p, want, e->size)) return 0;
    if (memcmp(p, from, e->size)) return -1;
    memcpy(p, want, e->size);
    return 1;
}

// ---- the marked item's own model: called at O3_MODEL. A marked owner of one of the two classes (game item, editor
// part) in the NSMB Wii style gets another resource, if that resource is loaded and holds our model
typedef struct { uint64_t vt; const char *str; } O3Str;
static int o3_model_call(uint64_t *x, uint64_t vt_item, uint64_t vt_edit, const char *host, const char *host_full,
                         const char *model, uint32_t *flags, int *is_edit) {
    static O3Str s;
    if (!o3_ptr(x[0])) return 0;
    uint64_t owner = LD64(x[0] + 0x20);
    if (!o3_ptr(owner)) return 0;
    uint64_t vt = LD64(owner);
    if (vt == vt_item) *flags = LD32(owner + 0x58), *is_edit = 0;
    else if (vt == vt_edit) {
        uint64_t d = LD64(owner + 0x320);
        if (!o3_ptr(d)) return 0;
        *flags = LD32(d + 0x1c), *is_edit = 1;
    } else return 0;
    if (!(*flags & O3_MARK) || !o3_wii()) return 1;  // (one of ours, normal look)
    static uint64_t okres; static ULONGLONG okt;
    uint64_t r = o3_resource(host_full);
    if (!r) return -1;
    if (r != okres || GetTickCount64() - okt > 5000) {
        uint64_t f = o3_fres(r);
        if (!f) return -2;
        if (!o3_first_model_is(f, model)) return -3;
        okres = r, okt = GetTickCount64();
    }
    s.vt = O3_SAFESTRING_VT, s.str = host;
    x[2] = (uint64_t)(uintptr_t)&s;
    return 2;
}
#endif
