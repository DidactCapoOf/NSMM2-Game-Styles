"""NSMB DS backgrounds: NSC (screen map) + NCG (8bpp tiles) + NCL (palette) -> picture. layer(theme name, 'back'|'free')
gives RGBA (palette index 0 clear); picture(name) = free over back over the back's colour 0."""
import glob, sys
import numpy as np
from PIL import Image
import ndspy.lz10
R = '/home/claude/assets/nsmbds/'


BASE = {'free': 256, 'back': 576}
PAL = {'free': 8, 'back': 10}


def ld(p):
    d = open(p, 'rb').read()
    return ndspy.lz10.decompress(d) if d[0] == 0x10 else d


def layer(name, kind, nsc=None):
    g = lambda dr, suf: sorted(glob.glob(f'{R}{dr}/d_2d_*_M_{kind}_{name}_{suf}.bin'))
    ns = [f for suf in ('_UR', '_R', '_SR', '', '_mizu_UR')   # (the theme's own map, not a numbered variant's)
          for f in glob.glob(f'{R}BG_nsc/d_2d_*_M_{kind}_{nsc or name}{suf}_nsc.bin')]
    cg, cl = g('BG_ncg', 'ncg'), g('BG_ncl', 'ncl')
    if not (ns and cg and cl):
        return None
    m = np.frombuffer(ld(ns[0]), '<u2').astype(int); t = np.frombuffer(ld(cg[0]), np.uint8)
    t = t[:len(t) // 64 * 64].reshape(-1, 8, 8).astype(int); c = np.frombuffer(ld(cl[0]), '<u2').astype(int)
    P = np.stack([(c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31], -1).astype(np.uint8)
    W = 64; H = len(m) // W
    base = min(int((m & 1023).min()), 1023); pals = sorted(set((m >> 12).tolist()))
    layer.info = (ns[0].split('/')[-1], len(m), len(t), len(P), base, int((m & 1023).max()), pals)
    im = np.zeros((H * 8, W * 8, 4), np.uint8)
    for i in range(H * W):
        v = m[i]; k = (v & 1023) - BASE[kind]   # (where the game loads each layer's tiles and palettes)
        if not 0 <= k < len(t): continue
        q = t[k]
        if v & 0x400: q = q[:, ::-1]
        if v & 0x800: q = q[::-1]
        pb = (v >> 12) - PAL[kind]
        if pb < 0: continue
        px = np.dstack([P[(pb * 256 + q) % len(P)], np.where(q > 0, 255, 0)])
        im[i // W * 8:i // W * 8 + 8, i % W * 8:i % W * 8 + 8] = px
    return Image.fromarray(im)


if __name__ == '__main__':
    ims = []
    for n in sys.argv[2:]:
        for k in ('back', 'free'):
            im = layer(n, k)
            print(n, k, layer.info if im else None, im and im.size)
            if im: ims.append(im)
    G = Image.new('RGB', (6 * 260, (len(ims) + 5) // 6 * 260), (200, 0, 200))
    for i, im in enumerate(ims):
        im.thumbnail((256, 256)); G.paste(im, (i % 6 * 260, i // 6 * 260), im)
    G.save(sys.argv[1])
