"""Diagnostic distant view (2026-12-22): every shape of a theme's WU_DV gets one numbered, coloured card, all of them
in a grid over the screen at one distance from the game's camera (dv_wii.CAM_*), so a capture of the game shows which
shapes' materials draw a replaced picture and how. python3 dv_test.py <theme> <depth> -> /tmp/DVTEST_<theme>.zs"""
import sys, struct, colorsys
import numpy as np, zstandard
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, '/home/claude/tools')
import bfres_nx, bntx_any
from sarc import sarc, sarc_rebuild
import dv_wii as D

def build(theme, dist, cols=7, dists=None, colours=None):
    raw = zstandard.ZstdDecompressor().decompress(open(D.GAME + f'WU_DV_{theme}.Nin_NX_NVN.zs', 'rb').read(), max_output_size=1 << 28)
    files = sarc(raw); B = bfres_nx.Bfres(files['output.bfres']); b = B.b
    mo = B.models()[f'WU_DV_{theme}']; shapes = B.shapes(mo); marr = B.q(mo + 0x38)
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]; t = bytearray(b[bo:bo + bs])
    nt = struct.unpack_from('<I', t, 0x24)[0]; tidx = {bntx_any.info(t, i)['name']: i for i in range(nt)}
    names = list(shapes); n = len(names); rows = (n + cols - 1) // cols
    hw = D.TAN_H * dist; hh = hw * 9 / 16
    cw, ch = 2 * hw / cols, 2 * hh / rows
    done = set(); font = ImageFont.load_default()
    for i, nm in enumerate(names):
        sh = shapes[nm]
        mi = struct.unpack_from('<H', b, sh + 0x52)[0]
        tn = B.name(B.q(B.q(marr + 0xA8 * mi + 0x30)))
        ti = tidx[tn]; inf = bntx_any.info(t, ti)
        if tn not in done:
            r, g, bl = colorsys.hsv_to_rgb((i * 0.137) % 1, 0.8, 1)
            im = Image.new('RGBA', (inf['w'], inf['h']), (int(r * 255), int(g * 255), int(bl * 255), 255))
            dr = ImageDraw.Draw(im)
            s = max(1, min(inf['w'], inf['h']) // 16)
            txt = Image.new('L', (16, 9)); ImageDraw.Draw(txt).text((0, -2), f'{i:02d}', fill=255, font=font)
            txt = txt.resize((16 * s, 9 * s), Image.NEAREST)
            im.paste((0, 0, 0, 255), (inf['w'] // 2 - 8 * s, inf['h'] // 2 - 4 * s), txt)
            bntx_any.encode_all_mips(t, ti, np.asarray(im)); done.add(tn)
        c, r_ = i % cols, i // cols
        if dists is not None:  # (each card at its own distance, the same place on the screen)
            dist = dists[i]; hw = D.TAN_H * dist; hh = hw * 9 / 16; cw, ch = 2 * hw / cols, 2 * hh / rows
        x0 = D.CAM_X - hw + c * cw + cw * .06; x1 = x0 + cw * .88
        y1 = D.CAM_Y + hh - r_ * ch - ch * .06; y0 = y1 - ch * .88
        z = D.CAM_Z - dist
        P = np.array([[x0, y1, z], [x1, y1, z], [x0, y0, z], [x1, y0, z]])
        U = np.array([[0, 0], [1, 0], [0, 1], [1, 1.0]])
        col = np.tile(colours[i % len(colours)], (4, 1)) if colours is not None else np.ones((4, 4))
        B.write_shape(sh, {'_p0': P, '_n0': np.tile([0, 0, 1.0], (4, 1)), '_c0': col, '_u0': U}, [0, 2, 1, 1, 2, 3])
        print(f'{i:02d} {nm} ({tn})')
    b[bo:bo + bs] = t
    files['output.bfres'] = bytes(b)
    return zstandard.ZstdCompressor(level=19).compress(sarc_rebuild(raw, files))

if __name__ == '__main__':
    th, dist = sys.argv[1], float(sys.argv[2])
    zs = build(th, dist)
    n = len(open(D.GAME + f'WU_DV_{th}.Nin_NX_NVN.zs', 'rb').read())
    pad = n - len(zs) - 8; assert pad >= 0
    open(f'/tmp/DVTEST_{th}.zs', 'wb').write(zs + struct.pack('<II', 0x184D2A50, pad) + bytes(pad))
    print(len(zs), n)
