"""NSMB DS backgrounds in SMM2's distant view (WD_DV_<theme>), with dv_flat's one-material mode: the DS's two layers
(ds_bg.py) in one picture, repeated sideways. usage: python3 ds_dv.py [theme ...]"""
import os, struct, sys
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import dv_flat as F, dv_wii as D, ds_bg, auto_wii as aw

F.MAT_AVOID = F.MAT_AVOID | {'hapa_kage'}   # (plain's leaf shadow: a fixed colour, the texture is only its alpha)
THEMES = {'plain': 'nohara', 'underground': 'chika2', 'desert': 'sabaku', 'snow': 'setsugen', 'water': 'suichu',
          'athletic': 'kumo', 'woods': 'jungle', 'castle': 'toride', 'hauntedhouse': 'obakeyasiki', 'airship': 'yougan'}
OUT = '/mnt/user-data/outputs/subir/ds3/romfs/Model/'
SHOWN = 320   # (DS pixels of the 512 kept, from the bottom: a screen is 192)


def picture(theme):
    b, f = ds_bg.layer(THEMES[theme], 'back'), ds_bg.layer(THEMES[theme], 'free')
    a = np.asarray(b).copy()
    for y in range(1, a.shape[0]):   # (rows with no tiles: the colour above them)
        m = a[y, :, 3] == 0
        a[y, m] = a[y - 1, m]
    im = Image.fromarray(a); im.alpha_composite(f)
    return im.crop((0, im.height - SHOWN, im.width, im.height)).convert('RGBA')


def build(theme):
    im = picture(theme); a = np.asarray(im)
    top, low = a[:2, :, :3].mean((0, 1)), a[-2:, :, :3].mean((0, 1))
    u = D.WII_W / 256.0   # (a DS screen = a Wii screen wide)
    w, h = im.width * u, im.height * u
    y0 = D.WII_CY - 96 * u; y1 = y0 + h
    P = np.array([[0, y1, 0], [w, y1, 0], [0, y0, 0], [w, y1, 0], [w, y0, 0], [0, y0, 0]], np.float32)
    U = np.array([[0, 0], [1, 0], [0, 1], [1, 0], [1, 1], [0, 1]], np.float32)
    F.group_meshes = lambda ids: ({0: [('ds', P, U, np.ones((6, 4), np.float32))]}, {'ds': im})
    F.TINT.clear(); F.MAT_MODE.add(theme); F.ENV_NOFOG.add(theme); F.BASE[theme] = (tuple(top), tuple(low))
    return F.build(theme, None)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):   # (nothing left from an earlier run)
        if f.startswith('WD_DV_') and not sys.argv[1:]: os.remove(OUT + f)
    for th in sys.argv[1:] or THEMES:
        zs, log = build(th); size = os.path.getsize(D.GAME + f'WU_DV_{th}.Nin_NX_NVN.zs')
        ok = F.MAT_USED[0] is not None
        print(th, 'OK' if ok else 'NO HOST', len(zs), 'of', size, '|'.join(log))
        ok = ok and any('one picture' in l for l in log)
        if ok and len(zs) + 8 <= size:
            open(OUT + f'WD_DV_{th}.Nin_NX_NVN.zs', 'wb').write(zs)
