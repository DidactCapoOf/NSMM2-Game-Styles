"""Decode the textures of a Nintendo DS NSBMD / NSBTX (TEX0 block) to PNG files.

usage: python3 ds_tex.py <file.nsbmd|nsbtx|*_LZ.bin> <out_dir>
LZ10/LZ11-compressed files (first byte 0x10/0x11) are decompressed first. Each texture is paired with the palette of
the same name + "_pl" (else the one with the same index, else the first).
"""
import os
import struct
import sys

import ndspy.lz10
from PIL import Image


def bgr555(c, a=255):
    return ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31, a)


def info_list(d, off):
    """A '3D info list': (count, [entry bytes], [names])."""
    count = d[off + 1]
    data = off + 4 + 8 + count * 4  # (the unknown block: an 8-byte header and 4 bytes per entry)
    entry_size = struct.unpack_from('<H', d, data)[0]
    entries = [d[data + 4 + i * entry_size: data + 4 + (i + 1) * entry_size] for i in range(count)]
    names_at = data + 4 + count * entry_size
    names = [d[names_at + 16 * i: names_at + 16 * (i + 1)].split(b'\0')[0].decode('latin1') for i in range(count)]
    return entries, names


def decode(d, tex0, pairs=None):
    """pairs: {texture name: palette name} from the model's materials (else by name, else by index)."""
    tex_info = tex0 + struct.unpack_from('<H', d, tex0 + 0x0E)[0]
    tex_data = tex0 + struct.unpack_from('<I', d, tex0 + 0x14)[0]
    c4_data = tex0 + struct.unpack_from('<I', d, tex0 + 0x24)[0]
    c4_idx = tex0 + struct.unpack_from('<I', d, tex0 + 0x28)[0]
    pal_info = tex0 + struct.unpack_from('<I', d, tex0 + 0x34)[0]
    pal_data = tex0 + struct.unpack_from('<I', d, tex0 + 0x38)[0]
    texes, tnames = info_list(d, tex_info)
    pals, pnames = info_list(d, pal_info) if struct.unpack_from('<I', d, tex0 + 0x30)[0] else ([], [])
    pal_off = {n: pal_data + (struct.unpack_from('<H', e, 0)[0] << 3) for e, n in zip(pals, pnames)}
    out = {}
    for i, (e, name) in enumerate(zip(texes, tnames)):
        off, params = struct.unpack_from('<HH', e, 0)
        off <<= 3
        w, h, fmt, c0 = 8 << ((params >> 4) & 7), 8 << ((params >> 7) & 7), (params >> 10) & 7, (params >> 13) & 1
        pn = name + '_pl' if name + '_pl' in pal_off else (pnames[i] if i < len(pnames) else (pnames[0] if pnames else None))
        pn = pairs[name] if pairs and pairs.get(name) in pal_off else pn
        po = pal_off.get(pn)
        pal = lambda k: struct.unpack_from('<H', d, po + 2 * k)[0] if po is not None and po + 2 * k + 2 <= len(d) else 0
        img = Image.new('RGBA', (w, h))
        px = img.load()
        if fmt == 5:  # 4x4 texel compressed
            base = c4_data + off
            ibase = c4_idx + off // 2
            for b in range((w // 4) * (h // 4)):
                bx, by = (b % (w // 4)) * 4, (b // (w // 4)) * 4
                bits = struct.unpack_from('<I', d, base + 4 * b)[0]
                idx = struct.unpack_from('<H', d, ibase + 2 * b)[0]
                pa, mode = (idx & 0x3fff) * 2, idx >> 14
                c = [bgr555(pal(pa)), bgr555(pal(pa + 1))]
                if mode == 0:
                    c += [bgr555(pal(pa + 2)), (0, 0, 0, 0)]
                elif mode == 1:
                    c += [tuple((c[0][k] + c[1][k]) // 2 for k in range(3)) + (255,), (0, 0, 0, 0)]
                elif mode == 2:
                    c += [bgr555(pal(pa + 2)), bgr555(pal(pa + 3))]
                else:
                    c += [tuple((c[0][k] * 5 + c[1][k] * 3) // 8 for k in range(3)) + (255,),
                          tuple((c[0][k] * 3 + c[1][k] * 5) // 8 for k in range(3)) + (255,)]
                for t in range(16):
                    px[bx + t % 4, by + t // 4] = c[(bits >> (2 * t)) & 3]
        else:
            bpp = {1: 8, 2: 2, 3: 4, 4: 8, 6: 8, 7: 16}.get(fmt)
            if not bpp:
                continue
            for y in range(h):
                for x in range(w):
                    n = y * w + x
                    if bpp == 16:
                        v = struct.unpack_from('<H', d, tex_data + off + 2 * n)[0]
                        px[x, y] = bgr555(v, 255 if v & 0x8000 else 0)
                        continue
                    byte = d[tex_data + off + n * bpp // 8]
                    v = (byte >> ((n * bpp) % 8)) & ((1 << bpp) - 1)
                    if fmt == 1:  # A3I5
                        a = (v >> 5) * 255 // 7
                        px[x, y] = bgr555(pal(v & 31), a * 4 // 4)
                    elif fmt == 6:  # A5I3
                        px[x, y] = bgr555(pal(v & 7), (v >> 3) * 255 // 31)
                    else:
                        px[x, y] = bgr555(pal(v), 0 if (c0 and v == 0) else 255)
        out[name] = img
    return out


def tex0_of(d):
    if d[:4] in (b'BMD0', b'BTX0'):
        nblocks = struct.unpack_from('<H', d, 0x0E)[0]
        for i in range(nblocks):
            o = struct.unpack_from('<I', d, 0x10 + 4 * i)[0]
            if d[o:o + 4] == b'TEX0':
                return o
    return None


def load(path):
    d = open(path, 'rb').read()
    if d[:4] == b'LZ77':  # (some enemy models: the 'LZ77' tag, then LZ10 data)
        d = d[4:]
    if d[0] in (0x10, 0x11) and d[:4] not in (b'BMD0', b'BTX0'):
        d = ndspy.lz10.decompress(d)
    return d


if __name__ == '__main__':
    d = load(sys.argv[1])
    t = tex0_of(d)
    if t is None:
        sys.exit('no TEX0 block')
    os.makedirs(sys.argv[2], exist_ok=True)
    for name, img in decode(d, t).items():
        img.save(os.path.join(sys.argv[2], name + '.png'))
        print(name, img.size)
