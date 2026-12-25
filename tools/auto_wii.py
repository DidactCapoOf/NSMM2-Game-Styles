"""Automatic NSMB Wii conversion of every NSMBU ground theme (WU_Field_<theme>[_D]) and the block/coin animation
packs (WU_FieldAnime_<kind>.pack), from the player's own NSMB Wii tilesets. Output: the mod folder nsmb_wii/romfs
(Model/WW_Field_*.zs, Pack/WW_FieldAnime_*.pack) and a comparison sheet per theme.

Ground cells (same positions in every theme): rebuilt from the Wii pieces by quarters (wii_ground.build_cell), with
the open sides of NSMBU's grassland atlas. Slopes keep NSMBU's shape: their surface takes the Wii top tile's colours
and the rest the Wii fill's, matched by brightness. Night/dark (_D) = the day result tinted like NSMBU tints it."""
import os, sys, pickle
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import wii_ground as wg, upscale, field_pack as fp, wii_tex, wii_obj
from sarc import sarc, sarc_rebuild

GAME = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/SMM2Recomp-windows-x86_64/extracted/romfs/'
WIITEX = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/NSMBWii/DATA/files/Stage/Texture/'
OUT = '/mnt/user-data/outputs/subir/mw/romfs/'
WORK = '/home/claude/auto/'
MODEL = '/home/claude/esr/models/realesrgan-x4plus-anime.param'
NOHARA = {('pillar', 'top'): (0, 0), ('pillar', 'mid'): (0, 1), ('pillar', 'bot'): (0, 2),
          ('body', 'top'): (3, 0), ('body', 'mid'): (3, 1), ('body', 'bot'): (3, 2)}
# theme: (Wii tileset, pieces (col,row of the 32 px cells), Wii common tileset for blocks)
THEMES = {
    'plain': ('Pa1_nohara', NOHARA, 'Pa0_jyotyu'),
    'underground': ('Pa1_chika', NOHARA, 'Pa0_jyotyu_chika'),
    'castle': ('Pa1_shiro', NOHARA, 'Pa0_jyotyu_yougan'),
    'water': ('Pa1_suichu', NOHARA, 'Pa0_jyotyu'),
    'desert': ('Pa1_sabaku', NOHARA, 'Pa0_jyotyu'),
    'snow': ('Pa1_setsugen', NOHARA, 'Pa0_jyotyu_setsugen'),
    'athletic': ('Pa1_nohara2', NOHARA, 'Pa0_jyotyu'),
    'woods': ('Pa1_daishizen', NOHARA, 'Pa0_jyotyu'),
    'airship': ('Pa1_hikousen', {('pillar', 'top'): (3, 6), ('pillar', 'mid'): (3, 7), ('pillar', 'bot'): (3, 7),
                                  ('body', 'top'): (3, 6), ('body', 'mid'): (3, 7), ('body', 'bot'): (3, 7)},
                'Pa0_jyotyu'),
    'hauntedhouse': ('Pa1_obake', {('pillar', 'top'): (1, 5), ('pillar', 'mid'): (4, 6), ('pillar', 'bot'): (4, 6),
                                    ('body', 'top'): (1, 5), ('body', 'mid'): (4, 6), ('body', 'bot'): (4, 6)},
                     'Pa0_jyotyu'),
}
ANIME = {'Normal': 'Pa0_jyotyu', 'Dark': 'Pa0_jyotyu_chika', 'Yogan': 'Pa0_jyotyu_yougan'}
SLOPES = [(r, c) for r in range(24, 34) for c in range(4)]
BLOCKS = {1: (16, 1), 2: (17, 1), 4: (18, 1), 5: (22, 1), 7: (30, 0)}  # (4 the used block, 5 the hard one: the Wii's grey stone, 2026-12-22)  # NSMBU row 0 column: Wii common tileset cell


def arc_files(name):
    d = open(WIITEX + name + '.arc', 'rb').read()
    if d[:1] == b'\x11':
        d = wii_tex.lz11(d)
    return wii_tex.u8_files(d)


def tileset(name):
    p = WORK + 'wii/' + name + '.png'
    if os.path.exists(p):
        return Image.open(p).convert('RGBA')
    fs = arc_files(name)
    k = [x for x in fs if x.endswith('_tex.bin.LZ')][0]
    im = wii_tex.tileset_image(wii_tex.lz11(fs[k])).convert('RGBA')
    im.save(p)
    return im


_cache = {}


# The user wants the original pixels, not AI-redrawn ones: the "x4 upscale" is a plain bilinear resize (as the Wii's
# own texture filtering would magnify them).
NO_AI = True
_ESR_RUN = upscale.run  # (the real network, kept for the blocks)


def hq_up(img, n=4):
    """(2026-12-24) Pixel-art scaling (hqx) of the Wii pixels: their own shapes, sharp, nothing redrawn; the alpha
    through the same filter (as grey), so the grass tips keep their outline. Diego, 2026-12-24: the bilinear x4 was
    blurry ("poca resolución")."""
    import hqx
    a = np.asarray(img.convert('RGBA'))
    rgb = Image.fromarray(upscale.bleed(a), 'RGB')
    al = Image.fromarray(a[..., 3], 'L')
    f = {2: hqx.hq2x, 3: hqx.hq3x, 4: hqx.hq4x}[n]
    c = f(rgb).convert('RGBA')
    c.putalpha(f(Image.merge('RGB', (al, al, al))).split()[0])
    return c


if NO_AI:
    upscale.run = lambda model, img: hq_up(img, 4)


def up32(img32):
    """A 32 px Wii cell -> its 24 px tile at 64 px (Real-ESRGAN x4, crop, resize); cached."""
    key = img32.tobytes()
    if key not in _cache:
        _cache[key] = upscale.run(MODEL, img32).crop((16, 16, 112, 112))
    return _cache[key]


def pieces(ts, layout):
    return {k: up32(ts.crop((c * 32, r * 32, c * 32 + 32, r * 32 + 32))) for k, (c, r) in layout.items()}


def lum(a):
    return a[..., 0] * .299 + a[..., 1] * .587 + a[..., 2] * .114


def palette(img, mask=None):
    a = np.asarray(img.convert('RGBA').resize((64, 64))).astype(np.float32)
    m = a[..., 3] > 200 if mask is None else mask
    p = a[m][:, :3]
    return p[np.argsort(lum(p))] if len(p) else np.array([[128, 128, 128]], np.float32)


def remap(t, m, pal):
    q = lum(t[m])
    if not len(q):
        return
    rank = np.argsort(np.argsort(q)) / max(len(q) - 1, 1)
    t[m, :3] = pal[(rank * (len(pal) - 1)).astype(int)]


def ground_plan():
    """The ground cells and their open sides, and the slopes' surface masks, from NSMBU's grassland atlas."""
    plain = Image.open(WORK + 'wu/WU_Field_plain.png').convert('RGBA')
    cells = []
    for r in [7, 8] + list(range(10, 17)) + list(range(24, 33)):
        for c in range(16):
            if r in (7, 8) and not 9 <= c <= 12:  # (rows 7-8: only the start/goal ground)
                continue
            if (r, c) in SLOPES or (r in (24, 25) and c >= 4):
                continue
            cell = plain.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))
            if wg.is_ground(cell):
                f = wg.flags(cell)[1]
                t = np.asarray(cell).astype(np.float32)
                g = wg.green_mask(t)[:22].mean(0)                       # grass along the top, per column
                w = np.convolve((g > .25).astype(np.float32), np.ones(9) / 9, 'same')
                if t[..., 3][:6].mean() / 255 < .8:                      # (an open top: grass all along)
                    w[:] = 1
                gm = wg.green_mask(t)[:22]
                inner = None
                if not f['T'] and gm.mean() > .05:
                    gl, gr = gm[:, :32].mean(), gm[:, 32:].mean()
                    # (Wii's 'il' tile: grass coming in from the right, rounded on its left; 'ir' the other way)
                    inner = 'ir' if gl > gr * 3 + .02 else 'il' if gr > gl * 3 + .02 else None  # (both: leaves hanging from above = fill)
                cells.append((r, c, f, np.clip(w * 1.3, 0, 1), inner))
    surf = {}
    for r, c in SLOPES:
        t = np.asarray(plain.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))).astype(np.float32)
        surf[(r, c)] = wg.green_mask(t)
    tips = []
    for c in range(16):
        t = np.asarray(plain.crop((c * 64, 16 * 64, c * 64 + 64, 17 * 64))).astype(np.float32)
        op = t[..., 3] > 40
        if op.any() and (wg.green_mask(t) & op).sum() > .3 * op.sum():
            tips.append((16, c))
    return cells, surf, tips


_TOP = {}


def slope_cell(t, p, rc):
    """A slope cell drawn again: NSMBU's surface line (the top of its solid part, smoothed), the Wii top tile's
    surface band sheared to follow it, the Wii fill below, cut by NSMBU's own outline below the surface."""
    al = t[..., 3] > 128
    H = 64
    surf = np.full(H, H, np.float32)
    for x in range(H):
        ys = np.nonzero(al[:, x])[0]
        if len(ys):
            # (the leaves stick out above the ground: the surface is where the column becomes mostly solid)
            col = al[:, x].astype(np.float32)
            run = np.convolve(col, np.ones(10) / 10, 'full')[9:]
            ok = np.nonzero(run > .9)[0]
            surf[x] = ok[0] if len(ok) else ys[0]
    have = surf < H
    if not have.any():
        return t
    xs = np.arange(H)
    k = 11
    sm = surf.copy()
    for x in range(H):
        lo, hi = max(0, x - k // 2), min(H, x + k // 2 + 1)
        v = surf[lo:hi][have[lo:hi]]
        sm[x] = np.median(v) if len(v) else H
    top = np.asarray(p[('body', 'top')].convert('RGBA').resize((64, 64), Image.LANCZOS)).astype(np.float32)
    fill = np.asarray(p[('body', 'mid')].convert('RGBA').resize((64, 64), Image.LANCZOS)).astype(np.float32)
    # the Wii top tile's own surface row (first mostly solid row)
    tr = np.nonzero((top[..., 3] > 128).mean(1) > .6)[0]
    t0 = int(tr[0]) if len(tr) else 0
    out = np.zeros_like(t)
    lift = 6  # (Wii grass rises a little above the walking line)
    for x in range(H):
        if not have[x] or sm[x] >= H:
            continue
        for y in range(H):
            d = y - (sm[x] - lift)
            if d < 0:
                continue
            ty = int(d) + t0
            if ty < 40:
                px = top[ty, x]
            else:
                px = fill[(int(d) + t0) % 64, x]
            # below the surface keep NSMBU's outline (the slope's underside), above it only the Wii top
            if y > sm[x] + 4 and not al[y, x]:
                continue
            out[y, x] = px
    return out


ROLES = ['top', 'fill', 'bottom', 'left', 'right', 'tl', 'tr', 'bl', 'br', 'il', 'ir', 'ibl', 'ibr']  # objects 0..12


def wii_roles(tsname):
    """{role: [24 px tiles]} from the tileset's own object table (objects 0-8: top, fill, bottom, left, right,
    corners; several tiles = the variants the game cycles through)."""
    fs = arc_files(tsname)
    k = [x for x in fs if 'BG_unt' in x and x.endswith('.bin') and not x.endswith('_hd.bin')][0]
    objs = wii_obj.parse(fs[k], fs[k[:-4] + '_hd.bin'])
    ts = tileset(tsname)
    out = {}
    for i, role in enumerate(ROLES):
        tiles = [t for r in objs[i]['rows'] for t in r if t[0] != 'slope']
        out[role] = [ts.crop(((tn % 32) * 32 + 4, (tn // 32) * 32 + 4, (tn % 32) * 32 + 28, (tn // 32) * 32 + 28))
                     for _, tn, _ in tiles]
    return out


def cell24(roles, f, var):
    """A 24 px Wii cell for NSMBU open sides f: each 12 px quarter from the tile whose role fits that quarter. A
    side that is open owns its half and the opposite half too when that one is closed (a top cell is the whole top
    tile, grass tips included; a one-block-high platform is the top tile's upper half over the bottom tile's lower)."""
    if f['T'] and f['B']:
        # (a one-block-high platform: the bottom tile's dirt and edge, under the whole top tile's grass, tips
        # included; built by halves it cut the grass in a straight line, 2026-12-22)
        base = cell24(roles, dict(f, T=False), var)
        top = cell24(roles, dict(f, B=False), var)
        t = np.asarray(top).copy(); b = np.asarray(base).copy()
        g = wg.green_mask(t.astype(np.float32))
        keep = np.zeros((24, 24), bool); keep[:12] = True
        keep |= g
        b[keep] = t[keep]
        return Image.fromarray(b, 'RGBA')
    out = Image.new('RGBA', (24, 24), (0, 0, 0, 0))
    for qy in (0, 1):
        v = ('t' if f['T'] else 'b' if f['B'] else None) if qy == 0 else ('b' if f['B'] else 't' if f['T'] else None)
        for qx in (0, 1):
            h = ('l' if f['L'] else 'r' if f['R'] else None) if qx == 0 else ('r' if f['R'] else 'l' if f['L'] else None)
            if v and h:
                role = v + h
            elif v:
                role = {'t': 'top', 'b': 'bottom'}[v]
            elif h:
                role = {'l': 'left', 'r': 'right'}[h]
            else:
                role = 'fill'
            lst = roles[role]
            t = lst[var % len(lst)]
            out.paste(t.crop((qx * 12, qy * 12, qx * 12 + 12, qy * 12 + 12)), (qx * 12, qy * 12))
    return out


_up24 = {}


def up_cell(c24):
    """24 px cell -> 64 px: Real-ESRGAN x4 with the cell's own edges as context, then 96 -> 64."""
    key = c24.tobytes()
    if key not in _up24:
        a = np.asarray(c24)
        pad = np.pad(a, ((4, 4), (4, 4), (0, 0)), mode='edge')
        u = upscale.run(MODEL, Image.fromarray(pad, 'RGBA')).crop((16, 16, 112, 112))
        _up24[key] = u.resize((64, 64), Image.LANCZOS)
    return _up24[key]


_upctx = {}


def up_ctx(c24, roles, f, var, side=None):
    """24 px cell -> 64 px, scaled inside a 3x3 block of the Wii cells that normally sit around it (across a closed
    side: the neighbour of the same row/column type, e.g. top next to top, fill under top; nothing past an open
    side), hq3x, centre 72 px -> 64. (2026-12-24: the old context, the same cell left and right and plain fill above
    and below, plus the bilinear x4, left a light line at every cell edge: Diego's "mal continuados".)"""
    key = (c24.tobytes(), f['T'], f['B'], f['L'], f['R'], var % 12,
           None if side is None else tuple(None if v is None else v.tobytes() for v in side))
    if key not in _upctx:
        m = Image.new('RGBA', (72, 72), (0, 0, 0, 0))
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if (dx == -1 and f['L']) or (dx == 1 and f['R']) or (dy == -1 and f['T']) or (dy == 1 and f['B']):
                    continue
                if dx == 0 and dy == 0:
                    c = c24
                elif side is not None and dy == 0 and side[(dx + 1) // 2] is not None:
                    c = side[(dx + 1) // 2]  # (v3: the real neighbour beside a pillar's foot: grass, not bare fill)
                else:
                    g = dict(f)
                    if dx:
                        g['L'] = g['R'] = False
                    if dy:
                        g['T'] = g['B'] = False
                    c = cell24(roles, g, var + dx + dy)
                m.alpha_composite(c.convert('RGBA'), ((dx + 1) * 24, (dy + 1) * 24))
        u = hq_up(m, 3)  # 216 x 216
        cell = u.crop((72, 72, 144, 144)).resize((64, 64), Image.LANCZOS)
        if SHARPEN:  # (v3: the game shows these 64 px cells 1.5-2.3x bigger; a light unsharp mask on the colour
            from PIL import ImageFilter  # keeps the Wii's edges crisp after that magnification)
            a = cell.split()[3]
            cell = cell.convert('RGB').filter(ImageFilter.UnsharpMask(*SHARPEN)).convert('RGBA')
            cell.putalpha(a)
        _upctx[key] = cell
    return _upctx[key]


SHARPEN = (1.2, 90, 2)  # (radius, percent, threshold) or None


# ---- (v3, 2026-12-24 noche) Diego 19:06: "las texturas no coinciden bien". Where a pillar or a block stands on the
# ground, the cells under its edges got the Wii's inner-corner grass (round, puffy tufts, tiles 50/51), unlike the
# spiky grass of the top cells beside them: the ground's grass line looked cut into separate pieces at every pillar
# foot. Now those cells take the top tile's own grass, continuous with their neighbours, and end (where the grass
# runs under a wider block) with the round end of the Wii's corner tile, as a platform's end does.
INNER_T_GRASS = True
# ---- (v4, 2026-12-24 noche) Diego 19:30 with v3: "siento que están mal las texturas de los suelos". Compared with
# the Wii's own tiles in the same scene (t4/cmp.py): the v3 cell under one side of a pillar (top grass + the corner's
# round end) cut the grass with a straight vertical line in the middle of the cell, and under a wide pillar it read as
# grass running behind the pillar with a bare patch in the middle (that middle cell is plain fill, the same as any
# cell deep in the ground: SMM2 can't tell them apart). The Wii itself puts its inner-corner tile there (fill dirt and
# a round tuft touching the grass side), as does NSMBU (leaves tucked on the open side): back to the Wii's own tile.
# Under a one-block-wide pillar (grass on both sides) the v3 cell stays: the top tile's grass across, seamless.
INNER_WII_SINGLE = True


def inner_grass(c24, roles, want):
    """want: ['ir'] grass comes in from the left (it ends inside, on the right), ['il'] from the right, both: the
    top tile's grass across the whole cell (under a one-block-wide pillar). The top tile's own dirt goes under its
    grass (same layers as the top cells beside it); where the grass ends, the corner tile's round end."""
    b = np.asarray(c24.convert('RGBA')).copy()
    top = np.asarray(roles['top'][0].convert('RGBA'))
    op = top[..., 3] > 128
    tm = wg.green_mask(top.astype(np.float32))
    dirt = top.copy()  # (the top tile with its grass pixels replaced by the dirt just below them, per column)
    for x in range(24):
        ys = np.nonzero(op[:, x] & ~tm[:, x])[0]
        if len(ys):
            dirt[:ys[0], x] = top[ys[0], x]
            dirt[tm[:, x], x] = top[ys[0], x]
    if len(want) == 2:
        b[op] = top[op]
        b[~op] = dirt[~op]
        return Image.fromarray(b, 'RGBA')
    k = want[0]
    cap = np.asarray(roles['tr' if k == 'ir' else 'tl'][0].convert('RGBA'))
    cm = wg.green_mask(cap.astype(np.float32))
    side = np.zeros((24, 24), bool)
    if k == 'ir':
        side[:, :12] = True   # (left half: the top tile as it is; right half: its dirt and the corner's grass end)
    else:
        side[:, 12:] = True
    b[side] = top[side]
    b[side & ~op] = dirt[side & ~op]
    b[~side] = dirt[~side]
    cm &= ~side
    b[cm] = cap[cm]
    return Image.fromarray(b, 'RGBA')


def convert_theme(theme, plan):
    tsname, layout, common = THEMES[theme]
    cells, surf, tips = plan
    p = pieces(tileset(tsname), layout)
    src = Image.open(WORK + f'wu/WU_Field_{theme}.png').convert('RGBA')
    out = src.copy()
    roles = wii_roles(tsname) if layout is NOHARA else None
    # (v3: the top tile's grass at pillar feet only where the theme's top is grass: plain, water, athletic, woods;
    # stone, sand and snow keep their own inner-corner tiles)
    v3 = bool(roles) and INNER_T_GRASS and wg.green_mask(
        np.asarray(roles['top'][0].convert('RGBA')).astype(np.float32)).mean() > .05
    if roles:  # (the slopes and pipes below take the real top and fill tiles too)
        p = dict(p)
        p[('body', 'top')] = up_cell(roles['top'][0]).resize((96, 96), Image.LANCZOS)
        p[('body', 'mid')] = up_cell(roles['fill'][0]).resize((96, 96), Image.LANCZOS)
    for r, c, f, w, inner in cells:
        if roles:
            # (the Wii way: a closed cell is fill, or one of the inner-corner tiles where NSMBU shows grass inside)
            # (closed cells are plain fill: NSMBU's grass inside them is its junctions, which Wii doesn't draw)
            c24 = roles[inner][0] if inner and not any(f.values()) else cell24(roles, f, c + r)
            # (2026-12-22: an inner corner that is also a wall's edge or bottom (open L/R/B), and a wall's foot with
            # steps on both sides: the Wii inner tiles' grass laid over the cell, where it was left out and the
            # step's grass ended in a straight cut against the wall)
            if not f['T']:
                t = np.asarray(src.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))).astype(np.float32)
                gm = wg.green_mask(t)[:24]
                gl, gr = gm[:, :32].mean(), gm[:, 32:].mean()
                want = []
                if any(f.values()) and inner:
                    want = [inner]
                elif not inner and gl > .1 and gr > .1:
                    want = ['ir', 'il']
                if v3 and inner and not any(f.values()) and not INNER_WII_SINGLE:  # (a closed inner cell: fill + the top's grass)
                    c24 = cell24(roles, f, c + r)
                    want = [inner]
                if want and v3 and (len(want) == 2 or not INNER_WII_SINGLE):
                    c24 = inner_grass(c24, roles, want)
                    gfill = inner_grass(cell24(roles, dict(T=False, B=False, L=False, R=False), c + r), roles,
                                        ['ir', 'il'])
                    side = [gfill if (len(want) == 2 or want[0] == 'ir') else None,
                            gfill if (len(want) == 2 or want[0] == 'il') else None]
                    side = [None if f['L'] else side[0], None if f['R'] else side[1]]
                    out.paste(up_ctx(c24, roles, f, c + r, side), (c * 64, r * 64))
                    continue
                elif want:
                    b = np.asarray(c24.convert('RGBA')).copy()
                    for k in want:
                        g = np.asarray(roles[k][0].convert('RGBA'))
                        m = wg.green_mask(g.astype(np.float32))
                        if len(want) == 2:  # (steps on both sides: each one's grass on its own half)
                            if k == 'ir': m[:, 12:] = False
                            else: m[:, :12] = False
                        b[m] = g[m]
                    c24 = Image.fromarray(b, 'RGBA')
            out.paste(up_ctx(c24, roles, f, c + r), (c * 64, r * 64))
            continue
        else:
            top = np.asarray(wg.build_cell(p, dict(f, T=True))).astype(np.float32)
            mid = np.asarray(wg.build_cell(p, dict(f, T=False))).astype(np.float32)
        k = w[None, :, None]
        out.paste(Image.fromarray((top * k + mid * (1 - k)).astype(np.uint8), 'RGBA'), (c * 64, r * 64))
    a = np.asarray(out).astype(np.float32).copy()
    tt = np.asarray(p[('body', 'top')].convert('RGBA').resize((64, 64))).astype(np.float32)
    tm = (tt[..., 3] > 200); tm[24:] = False  # (the surface band of the Wii top tile)
    ptop, pfill = palette(p[('body', 'top')], tm), palette(p[('body', 'mid')])
    for (r, c), sm in surf.items():
        a[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = slope_cell(
            np.asarray(src.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))).astype(np.float32), p, (r, c))
    for r, c in tips:
        a[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = 0
    out = Image.fromarray(a.astype(np.uint8), 'RGBA')
    cts = tileset(common)
    out = pipes(out, tileset('Pa0_jyotyu'))
    for col, (cc, rr) in BLOCKS.items():
        cell = Image.new('RGBA', (64, 64), (0, 0, 0, 0))
        raw = cts.crop((cc * 32, rr * 32, cc * 32 + 32, rr * 32 + 32))
        cell.paste(block_hd(raw) if col != 7 else up32(raw).resize((64, 64), Image.LANCZOS), (0, 0))
        out.paste(cell, (col * 64, 0))
    return src, out


def night(theme, day_src, day_out):
    nsrc = Image.open(WORK + f'wu/WU_Field_{theme}_D.png').convert('RGBA')
    d = np.asarray(day_src).astype(np.float32); n = np.asarray(nsrc).astype(np.float32)
    w = np.asarray(day_out).astype(np.float32)
    m = (d[..., 3] > 200) & (n[..., 3] > 200)
    ratio = np.array([n[..., i][m].mean() / max(d[..., i][m].mean(), 1) for i in range(3)])
    ch = np.abs(w - d).sum(-1) > 0
    o = n.copy()
    o[ch, :3] = np.clip(w[ch, :3] * ratio, 0, 255); o[ch, 3] = w[ch, 3]
    return nsrc, Image.fromarray(o.astype(np.uint8), 'RGBA'), ratio


def sheet(rows_imgs, path):
    rows = [0, 11, 12, 13, 14, 15, 24, 26, 28, 30]
    W = 1024
    S = Image.new('RGBA', (W * len(rows_imgs) + 20 * (len(rows_imgs) - 1), 64 * len(rows)), (30, 30, 30, 255))
    for i, im in enumerate(rows_imgs):
        bg = Image.new('RGBA', (W, 64 * len(rows)), (110, 170, 230, 255))
        for j, r in enumerate(rows):
            bg.alpha_composite(im.crop((0, r * 64, W, r * 64 + 64)), (0, j * 64))
        S.paste(bg, (i * (W + 20), 0))
    S = S.convert('RGB')
    S.resize((S.width // 2, S.height // 2), Image.LANCZOS).save(path)


def block_hd(cell32):
    """(2026-12-24) Diego: the ? and brick blocks "se ven feos" (the sharp 24 px look, block_px). The Wii tile drawn
    again at SMM2's size by Real-ESRGAN (anime model), its own 4 px border as context: the same block, clean edges."""
    c = _ESR_RUN(MODEL, cell32.convert('RGBA')).crop((16, 16, 112, 112)).resize((64, 64), Image.LANCZOS)
    # (64 colours, no dithering: looks the same, and the block packs must stay within NSMBU's file size: estilos.dll
    # copies them over only at exactly the original size, zero-padded; the network's fine noise made them too big)
    a = c.split()[3]
    c = c.convert('RGB').quantize(64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert('RGBA')
    c.putalpha(a)
    return c


def block_px(cell32):
    """The look the user chose on 2026-12-22 (option 2): the Wii tile's own 24 pixels, sharp (nearest x8, then
    averaged down to 64), its own corners, nothing rounded."""
    c = cell32.convert('RGBA').crop((4, 4, 28, 28)).resize((192, 192), Image.NEAREST)
    return c.resize((64, 64), Image.BOX)


def block_look(c64):
    """The look the user chose for Wii blocks (option 2, 2026-12-20): rounded corners, the full cell."""
    from PIL import ImageDraw
    c = c64.convert('RGBA').resize((64, 64), Image.LANCZOS)
    m = Image.new('L', (64, 64), 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, 63, 63), 10, fill=255)
    c.putalpha(Image.fromarray(np.minimum(np.asarray(c.split()[3]), np.asarray(m))))
    return c


def anime_frames(common):
    fs = arc_files(common)
    hat = wii_tex.tileset_image(fs['/BG_tex/hatena_anime.bin'], 32).convert('RGBA')
    blk = wii_tex.tileset_image(fs['/BG_tex/block_anime.bin'], 32).convert('RGBA')
    H = [block_hd(hat.crop((0, k * 32, 32, k * 32 + 32))) for k in range(16)]
    nb = blk.height // 32
    B = [block_hd(blk.crop((0, k * 32, 32, k * 32 + 32))) for k in range(nb)]
    ts = tileset(common)
    coin = up32(ts.crop((30 * 32, 0, 31 * 32, 32))).resize((64, 64), Image.LANCZOS)
    a = np.asarray(coin)[..., 3] > 40; ys, xs = np.nonzero(a)
    coin = coin.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    return H, B, coin


def coin_frames(texs, coin):
    out = []
    for im, _ in texs:
        a = np.asarray(im)[..., 3] > 40; ys, xs = np.nonzero(a)
        w = xs.max() - xs.min() + 1; h = ys.max() - ys.min() + 1; cx = (xs.max() + xs.min() + 1) / 2
        c = coin.resize((max(2, int(w)), int(h)), Image.LANCZOS)
        f = Image.new('RGBA', (64, 64), (0, 0, 0, 0)); f.alpha_composite(c, (int(round(cx - w / 2)), int(ys.min())))
        out.append(f)
    return out


def build_anime_pack(kind):
    raw = open(GAME + f'Pack/WU_FieldAnime_{kind}.pack', 'rb').read()
    f = sarc(raw)
    H, B, coin = anime_frames(ANIME[kind])
    n = 0
    for key in list(f):
        name = key.split('/')[-1]
        for nm in ('block_hatena', 'block_renga', 'coin'):
            if name.startswith(f'WU_Field_anime_{nm}_') and name[len(f'WU_Field_anime_{nm}_'):][:1].isalpha() \
                    and len(name.split('.')[0]) == len(f'WU_Field_anime_{nm}_') + 1:
                ctx, texs = fp.load_bytes(f[key])
                if nm == 'block_hatena':
                    fr = H
                elif nm == 'block_renga':
                    fr = [B[k * len(B) // 16] for k in range(16)]
                else:
                    fr = coin_frames(texs, coin)
                # keep NSMBU's tint of this pack (dark / lava): match brightness ranks onto the Wii frame's colours
                new = {}
                for i in range(len(texs)):
                    new[i] = fr[i % len(fr)]
                f[key] = fp.save_multi(ctx, texs, new)
                n += 1
    os.makedirs(OUT + 'Pack', exist_ok=True)
    open(OUT + f'Pack/WW_FieldAnime_{kind}.pack', 'wb').write(sarc_rebuild(raw, f))
    return n


def main(themes=None):
    os.makedirs(OUT + 'Model', exist_ok=True); os.makedirs(WORK + 'sheets', exist_ok=True)
    plan = ground_plan()
    log = []
    for theme in themes or THEMES:
        try:
            src, out = convert_theme(theme, plan)
            ctx, _, inf = fp.load(GAME + f'Model/WU_Field_{theme}.Nin_NX_NVN.zs')
            fp.save(ctx, inf, out, OUT + f'Model/WW_Field_{theme}.Nin_NX_NVN.zs')
            nsrc, nout, ratio = night(theme, src, out)
            ctx, _, inf = fp.load(GAME + f'Model/WU_Field_{theme}_D.Nin_NX_NVN.zs')
            fp.save(ctx, inf, nout, OUT + f'Model/WW_Field_{theme}_D.Nin_NX_NVN.zs')
            sheet([src, out, nout], WORK + f'sheets/{theme}.png')
            log.append(f'{theme}: ok')
        except Exception as e:
            log.append(f'{theme}: ERROR {e!r}')
        print(log[-1], flush=True)
    for kind in ANIME:
        try:
            log.append(f'anime {kind}: {build_anime_pack(kind)} models')
        except Exception as e:
            log.append(f'anime {kind}: ERROR {e!r}')
        print(log[-1], flush=True)
    return log



# ---- pipes: NSMBU's green pipe in the atlas (horizontal 704..896 x 0..128, vertical 896..1024 x 0..192) drawn again
# from the Wii common tileset's green pipe (vertical: lip cells (0,3)(1,3), body (0,4)(1,4)).
def wii_pipe_vertical(cts, w=128, h=192):
    """Wii green pipe at Wii resolution (48 x 72: lip, body, lip upside down), upscaled to w x h."""
    def tile(c, r):
        return cts.crop((c * 32 + 4, r * 32 + 4, c * 32 + 28, r * 32 + 28))
    comp = Image.new('RGBA', (48, 72), (0, 0, 0, 0))
    lip = Image.new('RGBA', (48, 24)); lip.paste(tile(0, 3), (0, 0)); lip.paste(tile(1, 3), (24, 0))
    body = Image.new('RGBA', (48, 24)); body.paste(tile(2, 5), (0, 0)); body.paste(tile(3, 5), (24, 0))
    comp.paste(lip, (0, 0)); comp.paste(body, (0, 24)); comp.paste(lip.transpose(Image.FLIP_TOP_BOTTOM), (0, 48))
    pad = Image.new('RGBA', (64, 88), (0, 0, 0, 0)); pad.paste(comp, (8, 8))
    upi = upscale.run(MODEL, pad).crop((32, 32, 32 + 192, 32 + 288))
    return upi.resize((w, h), Image.LANCZOS)


def pipes(out, cts):
    v = wii_pipe_vertical(cts)
    out.paste(v, (896, 0))
    hz = wii_pipe_vertical(cts, 128, 192).transpose(Image.ROTATE_90)  # 192 x 128
    out.paste(hz, (704, 0))
    return out


if __name__ == '__main__':
    main(sys.argv[1:] or None)
