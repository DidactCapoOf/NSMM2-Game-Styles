"""NSMB DS stage 2 (2026-12-25): the three themes whose DS tilesets don't follow the standard object layout.

- woods  <- W_M_jungle: the jungle ground has its own object numbers; the role tiles are given by hand (ROLES_JUNGLE)
  and the usual auto_ds path (8 px quarters, hq4x in a 3x3 block of real neighbours) does the rest.
- castle <- I_M_toride and hauntedhouse <- S_M_obakeyasiki: the DS builds these grounds from whole stone blocks
  (purple 32 px blocks in castles, mossy 16 px blocks in ghost houses), each block outlined on all four sides, so
  any arrangement joins: every ground cell is one whole block (variants by position), scaled to 64 px (hq2x for 32 px,
  hq4x for 16 px). No edge logic is needed and no seams can appear.
Output next to stage 1: /mnt/user-data/outputs/subir/ds2/romfs/Model/WD_Field_<theme>[_D].Nin_NX_NVN.zs."""
import os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import auto_ds as ad, auto_wii as aw, field_pack as fp, wii_ground as wg

OUT = '/mnt/user-data/outputs/subir/ds2/'
ad.OUT = OUT

# jungle: tile numbers in W_M_jungle (see notas/ds.md, etapa 2)
ROLES_JUNGLE = dict(fill=[0, 1, 2, 3, 4], top=[16, 17, 18, 19], left=[6, 7, 8, 9], right=[6, 7, 8, 9],
                    tl=[10], tr=[10], bottom=[20, 21, 22, 23], bl=[24], br=[25])
# castle: purple 2x2 blocks (top-left tile of each 32 px block) ; ghost house: mossy 16 px blocks
BLOCKS32 = {'castle': ('I_M_toride', [38, 6, 64, 66, 76, 74, 44, 42])}
BLOCKS16 = {'hauntedhouse': ('S_M_obakeyasiki', [64, 65, 66, 67])}


def jungle_roles(name):
    sh = ad.sheet_img(name)
    r = {k: [ad.tile(sh, n) for n in v] for k, v in ROLES_JUNGLE.items()}
    for k in ('il', 'ir', 'ibl', 'ibr'):
        r[k] = r['fill'][:1]
    return r


def block_cells(theme):
    if theme in BLOCKS32:
        name, tops = BLOCKS32[theme]
        sh = ad.sheet_img(name)
        bl = [sh.crop(((t % 16) * 16, (t // 16) * 16, (t % 16) * 16 + 32, (t // 16) * 16 + 32)) for t in tops]
        return [aw.hq_up(b, 2) for b in bl]
    name, ts = BLOCKS16[theme]
    sh = ad.sheet_img(name)
    return [aw.hq_up(ad.tile(sh, t), 4) for t in ts]


def convert_blocks(theme, plan):
    cells, surf, tips = plan
    src = Image.open(aw.WORK + f'wu/WU_Field_{theme}.png').convert('RGBA')
    out = src.copy()
    B = block_cells(theme)
    for r, c, f, w, inner in cells:
        b = B[(r * 7 + c * 3) % len(B)]
        cell = Image.new('RGBA', (64, 64), (0, 0, 0, 0)); cell.paste(b.convert('RGBA'), (0, 0))
        out.paste(cell, (c * 64, r * 64))
    a = np.asarray(out).astype(np.float32).copy()
    p = {('body', 'top'): B[0], ('body', 'mid'): B[1 % len(B)]}
    for (r, c), sm in surf.items():
        a[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = aw.slope_cell(
            np.asarray(src.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))).astype(np.float32), p, (r, c))
    for r, c in tips:
        a[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = 0
    out = Image.fromarray(a.astype(np.uint8), 'RGBA')
    jy = ad.sheet_img('jyotyu')
    for col, n in ad.BLOCKS.items():
        cell = Image.new('RGBA', (64, 64), (0, 0, 0, 0))
        cell.paste(ad.block64(n, jy), (0, 0))
        out.paste(cell, (col * 64, 0))
    return src, out


def build(theme, plan):
    if theme == 'woods':
        ad.THEMES['woods'] = 'W_M_jungle'
        old = ad.ds_roles
        ad.ds_roles = jungle_roles
        try:
            src, out = ad.convert_theme(theme, plan)
        finally:
            ad.ds_roles = old
    else:
        src, out = convert_blocks(theme, plan)
    os.makedirs(OUT + 'romfs/Model', exist_ok=True)
    for night in (False, True):
        img = out
        if night:
            _, img, _ = aw.night(theme, src, out)
        sfx = '_D' if night else ''
        ctx, _, inf = fp.load(aw.GAME + f'Model/WU_Field_{theme}{sfx}.Nin_NX_NVN.zs')
        dst = OUT + f'romfs/Model/WD_Field_{theme}{sfx}.Nin_NX_NVN.zs'
        fp.save(ctx, inf, img, dst)
        orig = os.path.getsize(aw.GAME + f'Model/WU_Field_{theme}{sfx}.Nin_NX_NVN.zs')
        assert os.path.getsize(dst) + 8 <= orig, (dst, os.path.getsize(dst), orig)
        img.save(ad.WORK + f'sheets/WD_Field_{theme}{sfx}.png')
    return src, out


if __name__ == '__main__':
    import pickle
    pp = '/home/claude/t4/plan.pkl'
    plan = pickle.load(open(pp, 'rb')) if os.path.exists(pp) else aw.ground_plan()
    os.makedirs(ad.WORK + 'sheets', exist_ok=True)
    for th in sys.argv[1:] or ['woods', 'castle', 'hauntedhouse']:
        try:
            build(th, plan); print(th, 'ok', flush=True)
        except Exception as e:
            import traceback; traceback.print_exc(); print(th, 'ERROR', e)
