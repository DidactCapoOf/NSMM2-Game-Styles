"""NSMB Wii backgrounds for every theme, as flat pictures (2026-12-22).

dv_wii.py puts the Wii background meshes, piece by piece, into the shapes of NSMBU's distant view: it needs a host
shape with room for each Wii texture, and most themes have too few (woods, athletic, airship, water... got nothing).
Here each Wii background model (bgB far, bgA near) is drawn once, flat, the way the Wii shows it, into one picture
that repeats sideways; three NSMBU shapes are enough: the sky, the far picture, the near picture, each a row of quads.
The game's distant-view camera and its drawn range are dv_wii's (fitted in the game, 2026-12-22).

python3 dv_flat.py [theme ...] -> /tmp/WW_DV_<theme>.Nin_NX_NVN.zs (and /tmp/flat_<theme>_<layer>.png previews)
"""
import sys, struct
import numpy as np
from PIL import Image
import zstandard
sys.path.insert(0, '/home/claude/tools')
import bfres_nx, bntx_any, sprite_render as SR
from sarc import sarc, sarc_rebuild
import dv_wii as D

DEPTH = {'sky': 13300.0, 0: 7800.0, 1: 6300.0}   # (distance from the camera: inside the drawn 5900..13700, near its front: the themes' fog (snow: a blizzard) grows with distance, 2026-12-22)
REPEAT_MAX = 40
ONE_PICTURE = {'water'}
BASE = {'water': ((70, 150, 210), (18, 40, 105)), 'hauntedhouse': ((40, 24, 70), (12, 8, 30))}
TINT = {'hauntedhouse': (110, 80, 160)}   # (the colour the Wii's material gives an intensity texture)   # (top and foot colours where the Wii has no sky model)
DONORS = ('mt_sky', 'mt_sora_all', 'mt_bg2', 'haikei', 'm_sora_base', 'back_black', 'mado_02', 'kumo_nyudo_a')
KEEP_FOG = {'underground'}
SKIP = ('moya', 'firter', 'light_8')   # (light and murk drawn by the Wii's blending, not as pictures)   # (its two layers on the see-through hosts came out white in a render: one picture)


def group_meshes(ids):
    layers, tex = D.wii_layers(ids)
    groups = {}
    for name, p, u, c in layers:
        g = 'sky' if ('sora' in name.lower() or 'sky' in name.lower()) else D.LAYER_GROUP.get(id(p), 0)
        groups.setdefault(g, []).append((name, p, u, c))
    return groups, tex


def draw_flat(items, tex, px_per_unit=1.0, x_range=None):
    P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in items])
    x0, x1 = (P[:, 0].min(), P[:, 0].max()) if x_range is None else x_range
    y0, y1 = P[:, 1].min(), P[:, 1].max()
    W = int(round((x1 - x0) * px_per_unit)); H = int(round((y1 - y0) * px_per_unit))
    mesh = [(n, p, np.zeros_like(p), u, c) for n, p, u, c in items]
    rgba, _ = SR.render(mesh, tex, np.eye(3), W, H, np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0]), px_per_unit)
    a = np.clip(rgba * 255, 0, 255).astype(np.uint8)
    return Image.fromarray(a, 'RGBA'), (x0, x1, y0, y1)


def draw_tiled(items, tex, per, x0, x1, y0, y1, ppu):
    """items repeated every `per` over Wii x0..x1, y0..y1, drawn at ppu pixels per unit."""
    P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in items])
    lo, hi = P[:, 0].min(), P[:, 0].max()
    mesh = []
    k0 = int(np.floor((x0 - hi) / per)) - 1; k1 = int(np.ceil((x1 - lo) / per)) + 1
    for k in range(k0, k1 + 1):
        for n, p, u, c in items:
            q = p.reshape(-1, 3).copy(); q[:, 0] += k * per
            if q[:, 0].max() < x0 or q[:, 0].min() > x1:
                continue
            mesh.append((n, q, np.zeros_like(q), u.reshape(-1, 2), c.reshape(-1, 4)))
    W = int(round((x1 - x0) * ppu)); H = int(round((y1 - y0) * ppu))
    rgba, _ = SR.render(mesh, tex, np.eye(3), W, H, np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0]), ppu)
    return Image.fromarray(np.clip(rgba * 255, 0, 255).astype(np.uint8), 'RGBA')


def period(items):
    """The picture's repeat width: the Wii models are made to repeat at their own width (plain: 720)."""
    P = np.concatenate([p.reshape(-1, 3) for n, p, _, _ in items if 'fog' not in n.lower()])
    w = P[:, 0].max() - P[:, 0].min()
    return float(w)


MAT_MODE = {'castle', 'water', 'snow', 'hauntedhouse', 'woods'}
# (2026-12-23 in the game: castle and ghost house show the picture; underground's only unfogged material (back_black)
# draws plain black and snow's sky (mt_sora_all) a plain gradient: neither reads a texture. Underground goes back to
# the strips (its fog is dark, like the Wii's cave); snow takes its clouds' material.)
MAT_AVOID = {'back_black', 'mt_sora_all'}
MAT_USED = [None]
# (2026-12-24) Themes whose fog is taken out of the environment instead (env_nofog.py -> Env/Cmn_DV.szs, swapped
# like the DV files): water's one unfogged material (mt_bg2) mixes three textures through indirect UVs, and woods
# has none; with the env's fog at alpha 0 any plain material does: the simplest one with no indirect is the host.
ENV_NOFOG = {'water', 'woods', 'snow'}  # (snow 2026-12-25: its only unfogged host, cloud1, keeps its UVs as unorm16)


def mat_mode(B, b, t, tidx, shapes, marr, theme, groups, wtex, layers, log, preview):
    """(2026-12-22) The theme's fog washed the Wii pictures out, and other materials' shader options on the hosts
    drew red or nothing. Here the one unfogged material of the file (its sky, backdrop...) keeps its own shader,
    its first texture is switched to the file's biggest colour texture (by name), and one of its shapes gets one
    long quad repeating the whole Wii background (sky and both layers in one picture) sideways (wrap: repeat)."""
    def opts(mi):
        m = marr + 0xA8 * mi; sa = B.q(m + 0x20); vals = B.q(sa + 0x30)
        d = B.q(sa + 0x38); n = struct.unpack_from('<i', b, d + 4)[0]
        names = [B.name(B.q(d + 8 + 0x10 * i + 8)) for i in range(1, n + 1)]
        return dict(zip(names, [B.name(B.q(vals + 8 * i)) for i in range(n)]))
    cand = []
    for nm, sh in shapes.items():
        fv = B.fvtx(sh)
        if fv['skin'] or '_p0' not in fv['attrs'] or '_u0' not in fv['attrs']:
            continue
        mi = struct.unpack_from('<H', b, sh + 0x52)[0]
        o = opts(mi)
        if o.get('enable_indirect') == '1' or (o.get('enable_fog') != '0' and theme not in ENV_NOFOG):
            continue
        if B.name(B.q(marr + 0xA8 * mi + 8)) in MAT_AVOID:
            continue
        nv = fv['sizes'][0] // fv['strides'][0]
        ni = struct.unpack_from('<I', b, B.mesh(sh)['size_info'])[0] // 2
        if nv < 4 or ni < 6:
            continue
        # (2026-12-25: the one quad repeats the picture with UVs 0..60; a host whose UVs are stored normalized
        # (unorm16, format 0x901) clamps them to 0..1, and the picture came out stretched 60 times (snow: streaks in
        # the render with the game's camera). Only hosts with float UVs.)
        if (fv['attrs']['_u0'][0] & 0xff) != 0x05:
            continue
        mname = B.name(B.q(marr + 0xA8 * mi + 8))
        simple = o.get('enable_tev0_color', '0') == '0' and o.get('enable_tev1_color', '0') == '0'  # (texture as is)
        cand.append((0 if any(k in mname for k in ('sky', 'sora', 'bg', 'haikei', 'back')) else 1,
                     o.get('enable_fog') != '0', not simple, -nv, nm, mi))
    if not cand:
        log.append('  no unfogged material: theme left as NSMBU has it'); return
    cand.sort(); host, mi = cand[0][-2:]
    MAT_USED[0] = host
    # the biggest colour texture of the file
    best = None
    for name, i in tidx.items():
        inf = bntx_any.info(t, i)
        if (inf['fmt'] >> 8) not in (0x1a, 0x1b, 0x1c, 0x20, 0x0b, 0x0c):
            continue
        if best is None or inf['w'] * inf['h'] > best[1]['w'] * best[1]['h']:
            best = (name, inf, i)
    tname, inf, ti = best
    # the material's first texture name -> that texture (its name string is in the file already)
    m = marr + 0xA8 * mi
    ta = B.q(m + 0x30)
    name_ptr = None
    for nm2, sh2 in shapes.items():  # (a pointer to the chosen texture's name, taken from a material that uses it)
        mi2 = struct.unpack_from('<H', b, sh2 + 0x52)[0]
        ta2 = B.q(marr + 0xA8 * mi2 + 0x30)
        for k in range(4):
            try:
                if B.name(B.q(ta2 + 8 * k)) == tname:
                    name_ptr = B.q(ta2 + 8 * k); break
            except Exception:
                break
        if name_ptr: break
    if name_ptr is None:
        log.append(f'  {tname}: no name to point at'); return
    struct.pack_into('<Q', b, ta, name_ptr)
    samp = B.q(m + 0x40)
    b[samp:samp + 3] = bytes([0, 2, 2])   # (repeat sideways, clamp up and down)
    # the picture: the Wii sky (or the theme's base colours) and both layers, one repeat wide
    items = [it for g in sorted(layers) for it in layers[g]]
    per = max(period(v) for v in layers.values())
    P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in items])
    y0, y1 = P[:, 1].min() - 200, P[:, 1].max() + 200
    ppu = min(inf['w'] / per, inf['h'] / (y1 - y0)) * 2
    pic = Image.new('RGBA', (int(round(per * ppu)), int(round((y1 - y0) * ppu))))
    if 'sky' in groups:
        pic.paste(Image.fromarray(D.sky_image(wtex[groups['sky'][0][0]], pic.width, pic.height)), (0, 0))
    elif theme in BASE:
        top, low = (np.array(c, np.float32) for c in BASE[theme])
        a = np.linspace(0, 1, pic.height, dtype=np.float32)[:, None, None]
        g = top * (1 - a) + low * a
        pic.paste(Image.fromarray(np.dstack([np.repeat(g, pic.width, 1), np.full((pic.height, pic.width, 1), 255, np.float32)]).astype(np.uint8)), (0, 0))
    for g in sorted(layers):
        pic.alpha_composite(draw_tiled(layers[g], wtex, per, 0.0, per, y0, y1, ppu))
    if preview: pic.save(f'/tmp/flat_{theme}_mat.png')
    bntx_any.encode_all_mips(t, ti, np.asarray(pic.convert('RGBA').resize((inf['w'], inf['h']), Image.LANCZOS)))
    d = 6300.0; sc = 2 * D.TAN_H * d / D.WII_W
    nrep = 60
    first = -2
    x0 = D.CAM_X + first * per * sc; x1 = x0 + nrep * per * sc
    ya, yb = D.CAM_Y + (y0 - D.WII_CY) * sc, D.CAM_Y + (y1 - D.WII_CY) * sc
    z = D.CAM_Z - d
    Pq = np.array([[x0, yb, z], [x1, yb, z], [x0, ya, z], [x1, ya, z]])
    Uq = np.array([[0, 0], [nrep, 0], [0, 1], [nrep, 1.0]])
    B.write_shape(shapes[host], {'_p0': Pq, '_n0': np.tile([0, 0, 1.0], (4, 1)), '_c0': np.ones((4, 4)), '_u0': Uq},
                  [0, 2, 1, 1, 2, 3])
    log.append(f'  one picture: {host} (material {B.name(B.q(m + 8))}) with {tname} {inf["w"]}x{inf["h"]}, {nrep} repeats')


def build(theme, ids, preview=True):
    raw = zstandard.ZstdDecompressor().decompress(open(D.GAME + f'WU_DV_{theme}.Nin_NX_NVN.zs', 'rb').read(),
                                                  max_output_size=1 << 28)
    files = sarc(raw)
    B = bfres_nx.Bfres(files['output.bfres']); b = B.b
    mo = B.models()[f'WU_DV_{theme}']
    shapes = B.shapes(mo); marr = B.q(mo + 0x38)
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]
    t = bytearray(b[bo:bo + bs]); nt = struct.unpack_from('<I', t, 0x24)[0]
    tidx = {bntx_any.info(t, i)['name']: i for i in range(nt)}
    log = []

    def mat_texs(sh):
        mi = struct.unpack_from('<H', b, sh + 0x52)[0]
        ta = B.q(marr + 0xA8 * mi + 0x30); out = []
        for k in range(4):
            try:
                n = B.name(B.q(ta + 8 * k))
            except Exception:
                break
            if n not in tidx or n in out:
                break
            out.append(n)
        return out

    # hosts: room for the quads, an alpha texture, the biggest pictures first; a texture used by two shapes is left
    tex_users = {}
    for nm, sh in shapes.items():
        for tn in mat_texs(sh)[:1]:
            tex_users.setdefault(tn, []).append(nm)
    hosts = []
    for nm, sh in shapes.items():
        fv = B.fvtx(sh)
        if '_p0' not in fv['attrs'] or '_u0' not in fv['attrs'] or fv['skin']:
            continue
        tl = mat_texs(sh)
        if not tl:
            continue
        inf = bntx_any.info(t, tidx[tl[0]])
        nv = fv['sizes'][0] // fv['strides'][0]
        ni = struct.unpack_from('<I', b, B.mesh(sh)['size_info'])[0] // 2
        lay = inf['fmt'] >> 8
        if lay not in (0x1a, 0x1b, 0x1c, 0x20, 0x0b, 0x0c):  # (BC4/BC5... hold masks or normals, not colours)
            continue
        alpha = lay in (0x1b, 0x1c, 0x20, 0x0b, 0x0c)
        hosts.append(dict(name=nm, sh=sh, tex=tl, nv=nv, ni=ni, alpha=alpha, w=inf['w'], h=inf['h']))

    groups, wtex = group_meshes(ids)
    for k, im in list(wtex.items()):
        # (an intensity texture (clouds, light): grey with no alpha of its own; on the Wii its grey is the coverage
        # and the colour comes from the material: drawn as white with that alpha, not as a black box)
        a = np.asarray(im.convert('RGBA'))
        if a[..., 3].min() == 255 and np.abs(a[..., 0].astype(int) - a[..., 2]).max() < 3 and a[..., :3].mean() < 200 \
                and ('kumo' in k.lower() or 'light' in k.lower() or 'moya' in k.lower() or 'fog' in k.lower()):
            L = a[..., 0]
            tc = TINT.get(theme, (255, 255, 255))
            wtex[k] = Image.fromarray(np.dstack([np.full_like(L, tc[0]), np.full_like(L, tc[1]), np.full_like(L, tc[2]), L]), 'RGBA')
        elif theme in TINT and np.abs(a[..., 0].astype(int) - a[..., 2]).max() < 3:
            # (a grey picture the Wii's material colours: multiplied by the theme's tint; a shadow ('inei') is black)
            tc = np.array((0, 0, 0) if 'inei' in k.lower() else TINT[theme], np.float32) / 255
            rgb = a[..., :3].astype(np.float32) * tc
            wtex[k] = Image.fromarray(np.dstack([rgb, a[..., 3:4].astype(np.float32)]).astype(np.uint8), 'RGBA')
    used = set()

    used_tex = set()

    def take(need_alpha, min_quads, small=False):
        # (a texture shared by several shapes is used once: the other shapes are emptied anyway)
        c = [h for h in hosts if h['name'] not in used and h['tex'][0] not in used_tex and h['nv'] >= 4 * min_quads
             and (small or min(h['w'], h['h']) >= 128)
             and h['ni'] >= 6 * min_quads and (h['alpha'] or not need_alpha)]
        if not c:
            return None
        c.sort(key=lambda h: ((h['w'] * h['h']) if small else -(h['w'] * h['h']), h['name']))
        used.add(c[0]['name']); used_tex.add(c[0]['tex'][0])
        return c[0]

    def white_rest(h):
        for tn in h['tex'][1:]:
            i2 = tidx[tn]; inf2 = bntx_any.info(t, i2)
            bntx_any.encode_all_mips(t, i2, np.full((inf2['h'], inf2['w'], 4), 255, np.uint8))

    def put_row(h, img, d, wx0, wx1, wy0, wy1, per, nq=None):
        """img over Wii x wx0..wx1, y wy0..wy1, repeated every `per` Wii units, at distance d."""
        ti = tidx[h['tex'][0]]
        bntx_any.encode_all_mips(t, ti, np.asarray(img.resize((h['w'], h['h']), Image.LANCZOS)))
        white_rest(h)
        s = 2 * D.TAN_H * d / D.WII_W
        nq = nq or min(REPEAT_MAX, h['nv'] // 4, h['ni'] // 6)
        # (the rows start a screen and a half left of the camera's start and run right: the camera pans right
        # through the course; one more repeat to the left of the first)
        first = -int(np.ceil((D.WII_W * 1.5) / per))
        P, U, I = [], [], []
        for k in range(nq):
            ox = (first + k) * per
            x0, x1 = D.CAM_X + (wx0 + ox) * s, D.CAM_X + (wx1 + ox) * s
            y0, y1 = D.CAM_Y + (wy0 - D.WII_CY) * s, D.CAM_Y + (wy1 - D.WII_CY) * s
            z = D.CAM_Z - d
            base = len(P)
            P += [[x0, y1, z], [x1, y1, z], [x0, y0, z], [x1, y0, z]]
            U += [[0, 0], [1, 0], [0, 1], [1, 1]]
            I += [base, base + 2, base + 1, base + 1, base + 2, base + 3]
        P = np.array(P, float); n = len(P)
        B.write_shape(h['sh'], {'_p0': P, '_n0': np.tile([0, 0, 1.0], (n, 1)), '_c0': np.ones((n, 4)),
                                '_u0': np.array(U, float)}, I)
        log.append(f"  {h['name']} ({h['tex'][0]} {h['w']}x{h['h']}): {nq} repeats at {d:.0f}")

    # the sky: the Wii's sky picture (its ramp tinted like the game does) on one big quad
    if 'sky' in groups and theme not in MAT_MODE:
        h = take(False, 1, small=True)
        if h:
            items = groups['sky']
            sk = items[0][0]
            img = Image.fromarray(D.sky_image(wtex[sk], 64, 256))
            P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in items])
            y0, y1 = P[:, 1].min(), P[:, 1].max()
            ti = tidx[h['tex'][0]]
            bntx_any.encode_all_mips(t, ti, np.asarray(img.resize((h['w'], h['h']), Image.LANCZOS)))
            white_rest(h)
            d = DEPTH['sky']; s = 2 * D.TAN_H * d / D.WII_W
            hw = D.TAN_H * d * 4
            top, foot = D.CAM_Y + (y1 - D.WII_CY) * s, D.CAM_Y + (y0 - D.WII_CY) * s
            z = D.CAM_Z - d
            Pq = np.array([[D.CAM_X - hw, top + 40 * s, z], [D.CAM_X + hw * 6, top + 40 * s, z],
                           [D.CAM_X - hw, foot - 400 * s, z], [D.CAM_X + hw * 6, foot - 400 * s, z]])
            v = np.clip((top - Pq[:, 1]) / (top - foot), 0, 1)
            Uq = np.stack([np.array([0, 1, 0, 1.0]), v], 1)
            B.write_shape(h['sh'], {'_p0': Pq, '_n0': np.tile([0, 0, 1.0], (4, 1)), '_c0': np.ones((4, 4)), '_u0': Uq},
                          [0, 2, 1, 1, 2, 3])
            log.append(f"  sky -> {h['name']}")
            if preview: img.save(f'/tmp/flat_{theme}_sky.png')
    layers = {g: [it for it in groups.get(g, []) if 'fog' not in it[0].lower() and not any(k in it[0].lower() for k in SKIP)]
              for g in (0, 1)}
    layers = {g: v for g, v in layers.items() if v}
    if theme in MAT_MODE:
        MAT_USED[0] = None
        mat_mode(B, b, t, tidx, shapes, marr, theme, groups, wtex, layers, log, preview)
        if MAT_USED[0] is None:  # (nothing done: the file stays NSMBU's, not emptied (review of 2026-12-24))
            log.append('  left as it is')
            return zstandard.ZstdCompressor(level=19).compress(raw), log
        for nm, sh in shapes.items():
            if nm in used or nm == MAT_USED[0]:
                continue
            z = np.zeros((3, 3)); z[:, 2] = -1e5
            try:
                B.write_shape(sh, {'_p0': z, '_n0': np.tile([0, 0, 1.0], (3, 1)), '_c0': np.zeros((3, 4)),
                                   '_u0': np.zeros((3, 2))}, [0, 1, 2])
            except Exception as e:
                log.append(f'  {nm}: not emptied ({e})')
        b[bo:bo + bs] = t
        files['output.bfres'] = bytes(b)
        return zstandard.ZstdCompressor(level=19).compress(sarc_rebuild(raw, files)), log
    plan = {} if theme not in ONE_PICTURE else None
    for g in (sorted(layers) if plan is not None else []):
        h = take(True, 3)
        if not h:
            plan = None; break
        plan[g] = h
    if plan is not None:
        for g, items in layers.items():
            h = plan[g]; per = period(items)
            P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in items])
            wx0, wx1 = P[:, 0].min(), P[:, 0].max(); wy0, wy1 = P[:, 1].min(), P[:, 1].max()
            ppu = min(h['w'] / (wx1 - wx0), h['h'] / (wy1 - wy0)) * 2  # (drawn at twice and filtered down)
            img, (x0, x1, y0, y1) = draw_flat(items, wtex, ppu)
            if preview: img.save(f'/tmp/flat_{theme}_{g}.png')
            put_row(h, img, DEPTH[g], x0, x1, y0, y1, per)
    else:
        # (2026-12-22: too few NSMBU shapes with a see-through texture for two layers: the Wii's layers and its sky
        # in one opaque picture, cut in upright strips over the biggest textures (any kind), one depth for all)
        for h in list(hosts):
            if h['name'] in used: used.discard(h['name']); used_tex.discard(h['tex'][0])
        items = [it for g in sorted(layers) for it in layers[g]]
        per = max(period(v) for v in layers.values())
        P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in items])
        y0, y1 = P[:, 1].min() - 200, P[:, 1].max() + 200   # (the base colours past the Wii's pieces: nothing left uncovered)
        x0, x1 = 0.0, per
        strips = []
        for _ in range(4):
            h = take(False, 8)
            if h: strips.append(h)
        if not strips:
            log.append('  no host at all'); strips = []
        else:
            tot_w = sum(h['w'] for h in strips); hmin = min(h['h'] for h in strips)
            ppu = min(tot_w / per, max(h['h'] for h in strips) / (y1 - y0)) * 2
            pic = Image.new('RGBA', (int(round(per * ppu)), int(round((y1 - y0) * ppu))))
            if 'sky' in groups:
                sk = groups['sky'][0][0]
                pic.paste(Image.fromarray(D.sky_image(wtex[sk], pic.width, pic.height)), (0, 0))
            elif theme in BASE:  # (no Wii sky model: the Wii shows its clear colour there)
                top, low = (np.array(c, np.float32) for c in BASE[theme])
                a = np.linspace(0, 1, pic.height, dtype=np.float32)[:, None, None]
                g = top * (1 - a) + low * a
                pic.paste(Image.fromarray(np.dstack([np.repeat(g, pic.width, 1), np.full((pic.height, pic.width, 1), 255, np.float32)]).astype(np.uint8)), (0, 0))
            for g in sorted(layers):
                pic.alpha_composite(draw_tiled(layers[g], wtex, per, x0, x1, y0, y1, ppu))
            if preview: pic.save(f'/tmp/flat_{theme}_all.png')
            nq_all = min(REPEAT_MAX, *[min(h['nv'] // 4, h['ni'] // 6) for h in strips])  # (the same for all strips)
            sx = x0
            for h in strips:  # (strip widths in proportion to the textures' widths)
                w = per * h['w'] / tot_w
                a, bb = int(round((sx - x0) * ppu)), int(round((sx + w - x0) * ppu))
                put_row(h, pic.crop((a, 0, bb, pic.height)).convert('RGBA'), 6300.0, sx, sx + w, y0, y1, per, nq_all)
                sx += w
    # (2026-12-22: the themes' fog (desert dust, snow blizzard, water murk) washed the Wii pictures out in the game;
    # its materials have the shader option enable_fog = 1, the sky's 0. Every material of a file has the same option
    # list, so the hosts' materials get the option values of an unfogged one (a shader variant the file has))
    donor = None
    for want in DONORS:
        for nm, sh in shapes.items():
            mi = struct.unpack_from('<H', b, sh + 0x52)[0]
            m = marr + 0xA8 * mi
            if B.name(B.q(m + 8)) != want:
                continue
            sa = B.q(m + 0x20); vals = B.q(sa + 0x30)
            d = B.q(sa + 0x38); n = struct.unpack_from('<i', b, d + 4)[0]
            names = [B.name(B.q(d + 8 + 0x10 * i + 8)) for i in range(1, n + 1)]
            v = dict(zip(names, [B.name(B.q(vals + 8 * i)) for i in range(n)]))
            if v.get('enable_fog') == '0':
                donor = (want, vals)
            break
        if donor:
            break
    if donor and theme not in KEEP_FOG:
        for nm in used:
            mi = struct.unpack_from('<H', b, shapes[nm] + 0x52)[0]
            sa = B.q(marr + 0xA8 * mi + 0x20)
            struct.pack_into('<Q', b, sa + 0x30, donor[1])
        log.append(f'  no fog: the options of {donor[0]} for ' + ', '.join(sorted(used)))
    for nm, sh in shapes.items():
        if nm in used:
            continue
        fv = B.fvtx(sh)
        if '_p0' not in fv['attrs']:
            continue
        z = np.zeros((3, 3)); z[:, 2] = -1e5
        try:
            B.write_shape(sh, {'_p0': z, '_n0': np.tile([0, 0, 1.0], (3, 1)), '_c0': np.zeros((3, 4)),
                               '_u0': np.zeros((3, 2))}, [0, 1, 2])
        except Exception as e:
            log.append(f'  {nm}: not emptied ({e})')
    b[bo:bo + bs] = t
    files['output.bfres'] = bytes(b)
    return zstandard.ZstdCompressor(level=19).compress(sarc_rebuild(raw, files)), log


if __name__ == '__main__':
    import os
    for th in (sys.argv[1:] or list(D.THEMES)):
        zs, log = build(th, D.THEMES[th])
        print(th, len(zs), os.path.getsize(D.GAME + f'WU_DV_{th}.Nin_NX_NVN.zs'))
        print('\n'.join(log))
        open(f'/tmp/WW_DV_{th}.Nin_NX_NVN.zs', 'wb').write(zs)
