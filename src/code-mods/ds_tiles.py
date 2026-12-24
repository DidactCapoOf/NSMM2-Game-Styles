"""NSMB DS tilesets -> PNG (map16 sheets).

A DS tileset is: NCG (raw 8bpp 8x8 tiles, LZ10), NCL (BGR555 palettes of 256 colours, LZ10) and PNL (map16: 8 bytes per
16x16 metatile, 4 tile entries: bits 0-9 tile, 10 hflip, 11 vflip, 12-15 palette).
Tileset 0 = A_J_jyotyu (common: blocks, coins), tileset 1 = I_M_tikei_<theme> (terrain, PNL d_2d_PA_I_M_<theme>),
tileset 2 = I_M_free_<theme> (extra pieces). Tile numbers in the PNL are global: tileset 0 at 0, tileset 1 at 192,
tileset 2 at 640 (NSMB Editor's offsets); the palette nibble is relative the same way (0 / 2 / 6), but the offsets are
also found from the data (lowest tile/palette used) so a wrong guess does not shift everything.

usage: python3 ds_tiles.py <theme|jyotyu> <out.png> [ROMFS dir]
"""
import os
import struct
import sys

import ndspy.lz10
from PIL import Image

ROM = '/home/claude/assets/nsmbds'


def L(p):
    b = open(p, 'rb').read()
    return ndspy.lz10.decompress(b) if b[:1] == b'\x10' else b


def palettes(ncl):
    out = []
    for p in range(len(ncl) // 512):
        pal = []
        for i in range(256):
            c = struct.unpack_from('<H', ncl, p * 512 + i * 2)[0]
            pal.append(((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31,
                        0 if i == 0 else 255))
        out.append(pal)
    return out


def tile(ncg, idx, pal, hf, vf):
    im = Image.new('RGBA', (8, 8))
    px = im.load()
    base = idx * 64
    if base + 64 > len(ncg):
        return im
    for y in range(8):
        for x in range(8):
            px[x, y] = pal[ncg[base + y * 8 + x]]
    if hf:
        im = im.transpose(Image.FLIP_LEFT_RIGHT)
    if vf:
        im = im.transpose(Image.FLIP_TOP_BOTTOM)
    return im


def files(theme, rom=ROM):
    if theme == 'jyotyu':
        return (L(f'{rom}/BG_ncg/d_2d_A_J_jyotyu_ncg.bin'), L(f'{rom}/BG_ncl/d_2d_A_J_jyotyu_ncl.bin'),
                open(f'{rom}/BG_pnl/d_2d_PA_A_J_jyotyu.bin', 'rb').read(), 0, 0)
    # theme: 'nohara' (I_M) or with its prefix: 'W_M_jungle', 'S_M_obakeyasiki', 'I_S_nohara'
    pre, name = ('I_M', theme)
    for p in ('W_M_', 'S_M_', 'I_S_', 'I_M_'):
        if theme.startswith(p):
            pre, name = p[:-1], theme[len(p):]
    import re
    base = re.sub(r'\d+$', '', name)  # (nohara2 uses nohara's graphics when it has none of its own)
    def pick(kind, n):
        for cand in (n, base, base + '2'):
            q = f'{rom}/BG_{kind}/d_2d_{pre}_tikei_{cand}_{kind}.bin'
            if os.path.exists(q):
                return q
        return None
    ncg = L(pick('ncg', name))
    nclp = pick('ncl', name)
    ncl = L(nclp) if nclp else None
    return ncg, ncl, open(f'{rom}/BG_pnl/d_2d_PA_{pre}_{name}.bin', 'rb').read(), 192, 2


def sheet(theme, rom=ROM, ncl_override=None, cols=16):
    """All three tilesets at their global places: tiles 0-191 jyotyu, 192-639 tikei, 640+ free; palette nibble 0-1
    jyotyu, 2-3 tikei, 4-7 free (4/5: the free palettes, the same as 6/7 seen in other levels)."""
    if theme == 'jyotyu':
        ncg, ncl, pnl, _, _ = files(theme, rom)
        J = (ncg, palettes(ncl))
        T = F = (b'', [])
    else:
        ncg, ncl, pnl, _, _ = files(theme, rom)
        if ncl_override is not None:
            ncl = ncl_override
        jn, jl, _, _, _ = files('jyotyu', rom)
        J = (jn, palettes(jl))
        T = (ncg, palettes(ncl) if ncl else J[1])
        pre, name = ('I_M', theme)
        for p in ('W_M_', 'S_M_', 'I_S_', 'I_M_'):
            if theme.startswith(p):
                pre, name = p[:-1], theme[len(p):]
        fg = f'{rom}/BG_ncg/d_2d_{pre}_free_{name}_ncg.bin'
        fl = f'{rom}/BG_ncl/d_2d_{pre}_free_{name}_ncl.bin'
        F = (L(fg) if os.path.exists(fg) else b'', palettes(L(fl)) if os.path.exists(fl) else T[1])
    n = len(pnl) // 8
    ents = [struct.unpack_from('<4H', pnl, i * 8) for i in range(n)]
    rows = (n + cols - 1) // cols
    out = Image.new('RGBA', (cols * 16, rows * 16))
    for i, es in enumerate(ents):
        for k, e in enumerate(es):
            g, pn = e & 0x3ff, e >> 12
            if g < 192:
                src, t = J, g
            elif g < 640:
                src, t = T, g - 192
            else:
                src, t = F, g - 640
            pals = J[1] if pn < 2 else (T[1] if pn < 4 else F[1])
            if not pals:
                continue
            pal = pals[pn % 2 % len(pals)]
            im = tile(src[0], t, pal, e & 0x400, e & 0x800)
            out.alpha_composite(im, ((i % cols) * 16 + (k & 1) * 8, (i // cols) * 16 + (k >> 1) * 8))
    return out


if __name__ == '__main__':
    theme, outp = sys.argv[1], sys.argv[2]
    rom = sys.argv[3] if len(sys.argv) > 3 else ROM
    sheet(theme, rom).save(outp)
    print(outp)
