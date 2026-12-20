"""Decode the textures of a Wii U8 archive (.arc) holding BRRES files (TEX0 + PLT0) to PNG files.

usage: python3 wii_tex.py <file.arc|file.brres> <out_dir>
Formats: I4, I8, IA4, IA8, RGB565, RGB5A3, RGBA8, CMPR, C4, C8 (palette from the PLT0 of the same name).
"""
import os
import struct
import sys

import numpy as np
from PIL import Image


def u8_files(d):
    """{path: bytes} of a U8 archive."""
    root = struct.unpack_from('>I', d, 4)[0]
    total = struct.unpack_from('>I', d, root + 8)[0]
    strings = root + total * 12
    out, stack = {}, []
    i = 1
    def name(o):
        return d[strings + o:d.index(b'\0', strings + o)].decode('latin1')
    dirs = [(total, '')]
    while i < total:
        while dirs and i >= dirs[-1][0]:
            dirs.pop()
        typ = d[root + i * 12]
        nameoff = struct.unpack_from('>I', d, root + i * 12)[0] & 0xffffff
        a, b = struct.unpack_from('>II', d, root + i * 12 + 4)
        path = (dirs[-1][1] if dirs else '') + '/' + name(nameoff)
        if typ == 1:
            dirs.append((b, path))
        else:
            out[path] = d[a:a + b]
        i += 1
    return out


def brres_entries(d, kind):
    """{name: offset} of the TEX0 / PLT0 sections of a BRRES (from its root index group)."""
    root = struct.unpack_from('>H', d, 0x0C)[0]
    res = {}
    def group(go):
        n = struct.unpack_from('>I', d, go + 4)[0]
        for k in range(1, n + 1):
            e = go + 8 + 16 * k
            no, do = struct.unpack_from('>II', d, e + 8)
            yield d[go + no:d.index(b'\0', go + no)].decode('latin1'), go + do
    for fname, fo in group(root + 8):
        if fname == kind:
            for n, o in group(fo):
                res[n] = o
    return res


def rgb5a3(v):
    if v & 0x8000:
        return ((v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31, 255)
    return ((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12 & 7) * 255 // 7)


def rgb565(v):
    return ((v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255)


BLOCK = {0: (8, 8, 4), 1: (8, 4, 8), 2: (8, 4, 8), 3: (4, 4, 16), 4: (4, 4, 16), 5: (4, 4, 16), 6: (4, 4, 32),
         8: (8, 8, 4), 9: (8, 4, 8), 14: (8, 8, 4)}


def decode_tex(d, o, pal=None):
    w, h = struct.unpack_from('>HH', d, o + 0x1C)
    fmt = struct.unpack_from('>I', d, o + 0x20)[0]
    data = o + struct.unpack_from('>I', d, o + 0x10)[0]
    bw, bh, bpp = BLOCK[fmt]
    px = np.zeros((h + bh, w + bw, 4), np.uint8)
    p = data
    for by in range(0, h, bh):
        for bx in range(0, w, bw):
            if fmt == 14:  # CMPR: 2x2 sub-blocks of DXT1
                for sb in range(4):
                    c0, c1, bits = struct.unpack_from('>HHI', d, p)
                    p += 8
                    a, b = rgb565(c0), rgb565(c1)
                    if c0 > c1:
                        cols = [a, b, tuple((2 * a[k] + b[k]) // 3 for k in range(3)) + (255,),
                                tuple((a[k] + 2 * b[k]) // 3 for k in range(3)) + (255,)]
                    else:
                        cols = [a, b, tuple((a[k] + b[k]) // 2 for k in range(3)) + (255,), (0, 0, 0, 0)]
                    sx, sy = bx + (sb & 1) * 4, by + (sb >> 1) * 4
                    for t in range(16):
                        px[sy + t // 4, sx + t % 4] = cols[(bits >> (30 - 2 * t)) & 3]
                continue
            if fmt == 6:  # RGBA8: AR then GB planes
                for t in range(16):
                    a_, r = d[p + 2 * t], d[p + 2 * t + 1]
                    g, b = d[p + 32 + 2 * t], d[p + 32 + 2 * t + 1]
                    px[by + t // 4, bx + t % 4] = (r, g, b, a_)
                p += 64
                continue
            for t in range(bw * bh):
                x, y = bx + t % bw, by + t // bw
                if bpp == 4:
                    v = (d[p + t // 2] >> (4 if t % 2 == 0 else 0)) & 15
                elif bpp == 8:
                    v = d[p + t]
                else:
                    v = struct.unpack_from('>H', d, p + 2 * t)[0]
                if fmt == 0:
                    px[y, x] = (v * 17,) * 3 + (255,)
                elif fmt == 1:
                    px[y, x] = (v,) * 3 + (255,)
                elif fmt == 2:
                    px[y, x] = ((v & 15) * 17,) * 3 + ((v >> 4) * 17,)
                elif fmt == 3:
                    px[y, x] = (v & 255,) * 3 + (v >> 8,)
                elif fmt == 4:
                    px[y, x] = rgb565(v)
                elif fmt == 5:
                    px[y, x] = rgb5a3(v)
                elif fmt in (8, 9):
                    px[y, x] = pal[v] if pal and v < len(pal) else (255, 0, 255, 255)
            p += bw * bh * bpp // 8
    return Image.fromarray(px[:h, :w], 'RGBA')


def decode_pal(d, o):
    fmt = struct.unpack_from('>I', d, o + 0x18)[0]
    n = struct.unpack_from('>H', d, o + 0x1C)[0]
    data = o + struct.unpack_from('>I', d, o + 0x10)[0]
    f = {0: lambda v: (v & 255,) * 3 + (v >> 8,), 1: rgb565, 2: rgb5a3}[fmt]
    return [f(struct.unpack_from('>H', d, data + 2 * i)[0]) for i in range(n)]


def brres_textures(d):
    texs, pals = brres_entries(d, 'Textures(NW4R)'), brres_entries(d, 'Palettes(NW4R)')
    out = {}
    for n, o in texs.items():
        pal = decode_pal(d, pals[n]) if n in pals else None
        try:
            out[n] = decode_tex(d, o, pal)
        except KeyError:
            pass
    return out


if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    os.makedirs(sys.argv[2], exist_ok=True)
    files = u8_files(d) if d[:4] == b'\x55\xaa\x38\x2d' else {'x.brres': d}
    for path, data in files.items():
        if data[:4] != b'bres':
            continue
        for n, img in brres_textures(data).items():
            img.save(os.path.join(sys.argv[2], n + '.png'))
            print(path, n, img.size)


def lz11(d):
    """Nintendo LZ11 (first byte 0x11) decompression."""
    size = d[1] | d[2] << 8 | d[3] << 16
    p, out = 4, bytearray()
    if size == 0:
        size = struct.unpack_from('<I', d, 4)[0]
        p = 8
    while len(out) < size:
        flags = d[p]
        p += 1
        for bit in range(8):
            if len(out) >= size:
                break
            if not flags & (0x80 >> bit):
                out.append(d[p])
                p += 1
                continue
            b0 = d[p]
            ind = b0 >> 4
            if ind == 0:
                n = ((b0 & 15) << 4 | d[p + 1] >> 4) + 0x11
                disp = ((d[p + 1] & 15) << 8 | d[p + 2]) + 1
                p += 3
            elif ind == 1:
                n = ((b0 & 15) << 12 | d[p + 1] << 4 | d[p + 2] >> 4) + 0x111
                disp = ((d[p + 2] & 15) << 8 | d[p + 3]) + 1
                p += 4
            else:
                n = ind + 1
                disp = ((b0 & 15) << 8 | d[p + 1]) + 1
                p += 2
            for _ in range(n):
                out.append(out[-disp])
    return bytes(out)


def tileset_image(raw, w=1024):
    """An NSMBW tileset texture (RGB5A3, 4x4 blocks) of the decompressed size."""
    h = len(raw) // 2 // w
    fake = bytearray(0x40) + raw
    struct.pack_into('>I', fake, 0x10, 0x40)
    struct.pack_into('>HH', fake, 0x1C, w, h)
    struct.pack_into('>I', fake, 0x20, 5)
    return decode_tex(bytes(fake), 0)
