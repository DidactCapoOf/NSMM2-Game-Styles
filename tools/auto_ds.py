"""NSMB DS conversion of the NSMBU ground themes (WU_Field_<theme>[_D]) and the block/coin packs
(WU_FieldAnime_<kind>.pack), from the DS ROM unpacked in /home/claude/assets/nsmbds (tilesets made by ds_tiles.py in
/home/claude/extraido_ds/tilesets). Output: /mnt/user-data/outputs/subir/ds1/ -> mods\\nsmb_ds\\romfs\\Model\\
WD_Field_*.zs and mods\\nsmb_ds\\fuentes\\WU_FieldAnime_*.pack (estilos_ds.c copies them over the files the game reads).

Same rules as auto_wii.py (its ground plan, slopes, night tint and sheets are reused), but the DS tiles are 16 px:
a cell is built by 8 px quarters from the role tiles of the tileset's own standard objects (0-5 fill, 6 left edge,
7 top-left, 8 right edge, 9 top-right, 10 top, 11 bottom, 12/13 bottom corners, 14-17 inner corners), scaled in a
3x3 block of its real neighbours with hq4x: 48 px -> 192, the centre 64 px is the cell, exactly (no resize, so the DS
pixels stay sharp and the cells join without lines: terreno.md v2/v3)."""
import os, sys, struct
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import wii_ground as wg, field_pack as fp
from sarc import sarc, sarc_rebuild
import auto_wii as aw   # (ground_plan, slope_cell, night, sheet: the same SMM2 rules as for the Wii)

ROM = '/home/claude/assets/nsmbds'
TS = '/home/claude/extraido_ds/tilesets/'
GAME = aw.GAME
OUT = '/mnt/user-data/outputs/subir/ds1/'
WORK = '/home/claude/ds_work/'
T = 16

# SMM2 theme -> DS tileset (notas/ds.md). The DS has no airship: the volcano (lava) tileset, the closest look.
THEMES = {
    'plain': 'I_M_nohara',
    'underground': 'I_M_chika2',
    'desert': 'I_M_sabaku',
    'snow': 'I_M_setsugen',
    'water': 'W_M_suichu',
    'athletic': 'I_M_kumo',
    'airship': 'W_M_yougan',
    # (woods: W_M_jungle; castle: I_M_toride; ghost house: S_M_obakeyasiki. Their objects follow other layouts than
    # the standard one: they need a role table of their own (a later stage). Until then those themes keep NSMBU's
    # ground in the DS style: estilos_ds.c uses NSMBU's file when a WD_Field file is missing.)
}
# NSMBU row-0 column -> DS jyotyu tile (diseno.md: 1 brick, 2 ?, 5 used, 6 hard, 7 coin; 3 hidden and 4 note stay
# NSMBU's). Brick and ? = frame 0 of the pack, so the static and animated blocks match.
BLOCKS = {1: 80, 2: 64, 5: 24, 6: 25, 7: 34}
HATENA = list(range(64, 80))                     # ? block animation (16 frames)
RENGA = list(range(80, 96))                      # brick (16 frames)


def sheet_img(name):
    return Image.open(TS + name + '.png').convert('RGBA')


def tile(sh, n):
    return sh.crop(((n % 16) * T, (n // 16) * T, (n % 16) * T + T, (n // 16) * T + T))


def objects(name):
    hd = open(f'{ROM}/BG_unt/{name}_hd.bin', 'rb').read()
    unt = open(f'{ROM}/BG_unt/{name}.bin', 'rb').read()
    out = []
    for i in range(len(hd) // 4):
        off, w, h = struct.unpack_from('<HBB', hd, i * 4)
        p, rows, row = off, [], []
        while p < len(unt):
            b = unt[p]
            if b == 0xFF:
                break
            if b == 0xFE:
                rows.append(row); row = []; p += 1; continue
            if b & 0x80:
                p += 1; continue
            row.append((b, unt[p + 1], unt[p + 2])); p += 3
        if row:
            rows.append(row)
        out.append([t[1] for r in rows for t in r if t[2] == 1])
    return out


def green(a):
    return wg.green_mask(np.asarray(a.convert('RGBA')).astype(np.float32))


def ds_roles(name):
    """{role: [16 px tiles]} from the tileset's standard objects."""
    sh = sheet_img(name)
    o = objects(name)
    R = lambda idx: [tile(sh, n) for i in idx for n in o[i]]
    roles = dict(fill=R(range(6)), left=R([6]), tl=R([7]), right=R([8]), tr=R([9]), top=R([10]), bottom=R([11]),
                 bl=R([12]), br=R([13]))
    # (inner corners, objects 14-17 in an order that changes between tilesets: the two with grass along the top are
    # il/ir, by the side the grass comes from)
    inner = [(i, tile(sh, o[i][0])) for i in range(14, 18) if i < len(o) and o[i]]
    def score(t):
        g = green(t)[:8]
        return g.mean(), g[:, :8].mean(), g[:, 8:].mean()
    gr = sorted(inner, key=lambda it: -score(it[1])[0])
    tops = gr[:2]
    for i, t in tops:
        s, l, r = score(t)
        roles['ir' if l >= r else 'il'] = [t]
    for k in ('il', 'ir'):
        roles.setdefault(k, roles['fill'][:1])
    rest = [t for i, t in inner if all(i != j for j, _ in tops)]
    roles['ibl'] = rest[:1] or roles['fill'][:1]
    roles['ibr'] = rest[1:2] or roles['fill'][:1]
    return roles


def cell16(roles, f, var):
    """aw.cell24 at 16 px: each 8 px quarter from the tile whose role fits it."""
    if f['T'] and f['B']:
        base = cell16(roles, dict(f, T=False), var)
        top = cell16(roles, dict(f, B=False), var)
        t = np.asarray(top).copy(); b = np.asarray(base).copy()
        keep = np.zeros((T, T), bool); keep[:T // 2] = True
        keep |= wg.green_mask(t.astype(np.float32))
        b[keep] = t[keep]
        return Image.fromarray(b, 'RGBA')
    out = Image.new('RGBA', (T, T), (0, 0, 0, 0))
    h2 = T // 2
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
            out.paste(t.crop((qx * h2, qy * h2, qx * h2 + h2, qy * h2 + h2)), (qx * h2, qy * h2))
    return out


def hq4(img):
    return aw.hq_up(img, 4)


_ctx = {}


def up_ctx16(c16, roles, f, var, side=None):
    """16 px cell -> 64 px in a 3x3 block of its usual neighbours (aw.up_ctx's rule), hq4x, the centre exactly."""
    key = (c16.tobytes(), f['T'], f['B'], f['L'], f['R'], var % 12,
           None if side is None else tuple(None if v is None else v.tobytes() for v in side))
    if key not in _ctx:
        m = Image.new('RGBA', (3 * T, 3 * T), (0, 0, 0, 0))
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if (dx == -1 and f['L']) or (dx == 1 and f['R']) or (dy == -1 and f['T']) or (dy == 1 and f['B']):
                    continue
                if dx == 0 and dy == 0:
                    c = c16
                elif side is not None and dy == 0 and side[(dx + 1) // 2] is not None:
                    c = side[(dx + 1) // 2]
                else:
                    g = dict(f)
                    if dx:
                        g['L'] = g['R'] = False
                    if dy:
                        g['T'] = g['B'] = False
                    c = cell16(roles, g, var + dx + dy)
                m.alpha_composite(c.convert('RGBA'), ((dx + 1) * T, (dy + 1) * T))
        _ctx[key] = hq4(m).crop((64, 64, 128, 128))
    return _ctx[key]


def inner_both(c16, roles):
    """Under a one-block-wide pillar (grass on both sides): the top tile's grass across, its dirt below (aw v3)."""
    b = np.asarray(c16.convert('RGBA')).copy()
    top = np.asarray(roles['top'][0].convert('RGBA'))
    op = top[..., 3] > 128
    tm = wg.green_mask(top.astype(np.float32))
    dirt = top.copy()
    for x in range(T):
        ys = np.nonzero(op[:, x] & ~tm[:, x])[0]
        if len(ys):
            dirt[:ys[0], x] = top[ys[0], x]
            dirt[tm[:, x], x] = top[ys[0], x]
    b[op] = top[op]
    b[~op] = dirt[~op]
    return Image.fromarray(b, 'RGBA')


def block64(n, jy):
    return hq4(tile(jy, n))


def convert_theme(theme, plan):
    name = THEMES[theme]
    cells, surf, tips = plan
    roles = ds_roles(name)
    src = Image.open(aw.WORK + f'wu/WU_Field_{theme}.png').convert('RGBA')
    out = src.copy()
    grassy = wg.green_mask(np.asarray(roles['top'][0].convert('RGBA')).astype(np.float32)).mean() > .05
    for r, c, f, w, inner in cells:
        c16 = roles[inner][0] if inner and not any(f.values()) else cell16(roles, f, c + r)
        if not f['T']:
            t = np.asarray(src.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))).astype(np.float32)
            gm = wg.green_mask(t)[:24]
            gl, gr = gm[:, :32].mean(), gm[:, 32:].mean()
            if any(f.values()) and inner:   # (an inner corner that is also an edge: its grass over the cell)
                b = np.asarray(c16.convert('RGBA')).copy()
                g = np.asarray(roles[inner][0].convert('RGBA'))
                m = wg.green_mask(g.astype(np.float32))
                b[m] = g[m]
                c16 = Image.fromarray(b, 'RGBA')
            elif not inner and gl > .1 and gr > .1 and grassy:
                c16 = inner_both(c16, roles)
                gfill = inner_both(cell16(roles, dict(T=False, B=False, L=False, R=False), c + r), roles)
                side = [None if f['L'] else gfill, None if f['R'] else gfill]
                out.paste(up_ctx16(c16, roles, f, c + r, side), (c * 64, r * 64))
                continue
        out.paste(up_ctx16(c16, roles, f, c + r), (c * 64, r * 64))
    a = np.asarray(out).astype(np.float32).copy()
    p = {('body', 'top'): hq4(roles['top'][0]), ('body', 'mid'): hq4(roles['fill'][0])}
    for (r, c), sm in surf.items():
        a[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = aw.slope_cell(
            np.asarray(src.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64))).astype(np.float32), p, (r, c))
    for r, c in tips:
        a[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = 0
    out = Image.fromarray(a.astype(np.uint8), 'RGBA')
    jy = sheet_img('jyotyu')
    for col, n in BLOCKS.items():
        cell = Image.new('RGBA', (64, 64), (0, 0, 0, 0))
        cell.paste(block64(n, jy), (0, 0))
        out.paste(cell, (col * 64, 0))
    return src, out


def coin_frames(texs, coin):
    return aw.coin_frames(texs, coin)


def build_anime_pack(kind):
    """The NSMBU pack with the DS ? block, brick and coin frames, padded to the original's exact size."""
    raw = open(GAME + f'Pack/WU_FieldAnime_{kind}.pack', 'rb').read()
    size = len(raw)
    f = dict(sarc(raw))
    jy = sheet_img('jyotyu')
    q = lambda im: _quant(im)
    H = [q(block64(n, jy)) for n in HATENA]
    B = [q(block64(n, jy)) for n in RENGA]
    coin = block64(BLOCKS[7], jy)
    al = np.asarray(coin)[..., 3] > 40; ys, xs = np.nonzero(al)
    coin = coin.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    n = 0
    for key in list(f):
        nm_ = key.split('/')[-1]
        for nm in ('block_hatena', 'block_renga', 'coin'):
            pre = f'WU_Field_anime_{nm}_'
            if nm_.startswith(pre) and nm_[len(pre):][:1].isalpha() and len(nm_.split('.')[0]) == len(pre) + 1:
                ctx, texs = fp.load_bytes(f[key])
                fr = H if nm == 'block_hatena' else [B[k * len(B) // 16] for k in range(16)] if nm == 'block_renga' \
                    else coin_frames(texs, coin)
                f[key] = fp.save_multi(ctx, texs, {i: fr[i % len(fr)] for i in range(len(texs))})
                n += 1
    out = bytearray(sarc_rebuild(raw, f))
    assert len(out) <= size, (kind, len(out), size)
    out += b'\0' * (size - len(out))
    struct.pack_into('<I', out, 8, size)
    assert set(sarc(bytes(out))) == set(f)
    os.makedirs(OUT + 'fuentes', exist_ok=True)
    open(OUT + f'fuentes/WU_FieldAnime_{kind}.pack', 'wb').write(out)
    return n


def _quant(im):
    a = im.split()[3]
    c = im.convert('RGB').quantize(64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert('RGBA')
    c.putalpha(a)
    return c


def main(themes=None, anime=True):
    os.makedirs(OUT + 'romfs/Model', exist_ok=True); os.makedirs(WORK + 'sheets', exist_ok=True)
    plan = aw.ground_plan()
    log = []
    for theme in themes or THEMES:
        try:
            src, out = convert_theme(theme, plan)
            for night in (False, True):
                img = out
                if night:
                    _, img, _ = aw.night(theme, src, out)
                sfx = '_D' if night else ''
                ctx, _, inf = fp.load(GAME + f'Model/WU_Field_{theme}{sfx}.Nin_NX_NVN.zs')
                dst = OUT + f'romfs/Model/WD_Field_{theme}{sfx}.Nin_NX_NVN.zs'
                fp.save(ctx, inf, img, dst)
                orig = os.path.getsize(GAME + f'Model/WU_Field_{theme}{sfx}.Nin_NX_NVN.zs')
                assert os.path.getsize(dst) + 8 <= orig, (dst, os.path.getsize(dst), orig)
                img.save(WORK + f'sheets/WD_Field_{theme}{sfx}.png')
            aw.sheet([src, out, img], WORK + f'sheets/{theme}.png')
            log.append(f'{theme}: ok')
        except Exception as e:
            import traceback; traceback.print_exc()
            log.append(f'{theme}: ERROR {e!r}')
        print(log[-1], flush=True)
    if anime:
        for kind in ('Normal', 'Dark', 'Yogan'):
            try:
                log.append(f'anime {kind}: {build_anime_pack(kind)} models')
            except Exception as e:
                log.append(f'anime {kind}: ERROR {e!r}')
            print(log[-1], flush=True)
    return log


if __name__ == '__main__':
    main(sys.argv[1:] or None)
