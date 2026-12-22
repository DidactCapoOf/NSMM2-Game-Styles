"""NSMB Wii grassland ground for SMM2's NSMBU ground atlas (WU_Field_plain, 64 px cells), from the player's own
NSMB Wii tileset (Pa1_nohara). Each ground cell of the atlas is rebuilt by quarters from the Wii pieces:
top half = grass top if the cell's top is open (else fill), bottom half = bottom edge if open (else fill),
left/right half = the one-wide pillar's side if that side is open (else the wide body). The Wii pieces are
upscaled with Real-ESRGAN first (32 px cell -> 128, its 24 px tile -> 96), then the result is resized to 64."""
import sys
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import upscale

MODEL = '/home/claude/esr/models/realesrgan-x4plus-anime.param'
C = 64
SRC = {('pillar', 'top'): (0, 0), ('pillar', 'mid'): (0, 1), ('pillar', 'bot'): (0, 2),
       ('body', 'top'): (3, 0), ('body', 'mid'): (3, 1), ('body', 'bot'): (3, 2)}


def wii_pieces(tileset):
    out = {}
    for k, (c, r) in SRC.items():
        t = tileset.crop((c * 32, r * 32, c * 32 + 32, r * 32 + 32))
        up = upscale.run(MODEL, t)            # 128 x 128
        out[k] = up.crop((16, 16, 112, 112))  # the 24 px tile, now 96
    return out


def green_mask(t):
    rgb = t[..., :3]
    return (rgb[..., 1] > rgb[..., 0] * 1.15) & (rgb[..., 1] > rgb[..., 2] * 1.3) & (t[..., 3] > 127)


def flags(cell):
    t = np.asarray(cell).astype(np.float32)
    a = t[..., 3] / 255.0
    g = green_mask(t)
    # (NSMBU's grass is dense: a top with grass leaves across it is an open top too)
    # (top and bottom: the middle columns only, so a rounded side edge doesn't count as an open top or bottom;
    # sides: only the earth part, rows 18-58, as the grass leaves overhang the sides at the top)
    top = a[:6, 16:48].mean() < .8 or g[:3, 16:48].mean() > .5
    # (bottom: also open when its very last rows are clearly see-through: a one-block-high platform's rounded
    # underside (cell 13,1 was taken for a plain top corner: grass hanging to the bottom next to a cut one, 2026-12-22))
    bot = a[-6:, 16:48].mean() < .8 or a[-2:, 16:48].mean() < .85
    return a.mean(), dict(T=top, B=bot, L=a[18:58, :6].mean() < .8, R=a[18:58, -6:].mean() < .8)


def is_ground(cell):
    t = np.asarray(cell).astype(np.float32)
    a = t[..., 3] > 127
    if a.mean() < .3:
        return False
    rgb = t[..., :3]
    green = (rgb[..., 1] > rgb[..., 0] * 1.15) & (rgb[..., 1] > rgb[..., 2] * 1.3) & a
    brown = (rgb[..., 0] > rgb[..., 2] * 1.25) & (rgb[..., 0] >= rgb[..., 1] * 0.95) & a
    return (green.mean() + brown.mean()) > .5


def build_cell(p, f):
    out = Image.new('RGBA', (96, 96), (0, 0, 0, 0))
    for half_v, rows in (('top', (0, 48)), ('bot', (48, 96))):
        vrow = ('top' if f['T'] else 'mid') if half_v == 'top' else ('bot' if f['B'] else 'mid')
        for half_h, cols in (('L', (0, 48)), ('R', (48, 96))):
            kind = 'pillar' if f[half_h] else 'body'
            q = p[(kind, vrow)].crop((cols[0], rows[0], cols[1], rows[1]))
            out.paste(q, (cols[0], rows[0]))
    return out.resize((C, C), Image.LANCZOS)


def convert(atlas, tileset, rows=range(10, 17)):
    p = wii_pieces(tileset)
    atlas = atlas.copy()
    done = []
    for r in rows:
        for c in range(atlas.width // C):
            cell = atlas.crop((c * C, r * C, c * C + C, r * C + C))
            if not is_ground(cell):
                continue
            op, f = flags(cell)
            atlas.paste(build_cell(p, f), (c * C, r * C))
            done.append((r, c, ''.join(k for k in 'TBLR' if f[k])))
    return atlas, done
