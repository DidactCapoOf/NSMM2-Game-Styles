"""NSMB Wii backgrounds for the NSMB Wii style: SMM2's NSMBU distant view (Model/WU_DV_<theme>, a 3D scene of
layered meshes) gets the player's own NSMB Wii background models (Object/bgA_XXXX = near layer, bgB_XXXX = far layer)
written into its shapes, in place (the same file size and layout; tools/bfres_nx.py, tools/bntx_any.py).

NSMB Wii draws its background layers flat (x and y as on screen, z only orders them); SMM2's distant view is seen
through a perspective camera. Each Wii vertex goes to a depth d(z) and is spread so that it lands on the same place
of the screen: x' = CAM_X + x * s(d), y' = CAM_Y + (y - WII_CY) * s(d), z' = -d, s(d) = 2 * TAN_H * d / WII_W.
The camera numbers are estimates from screenshots of the NSMBU style (to be tuned in the game).

Each Wii texture goes to one host shape (its material's texture is overwritten: same size and format; a smaller Wii
texture is tiled in it and its UVs scaled, so repeating still works); shapes left over are emptied (one degenerate
triangle)."""
import sys, struct
import numpy as np
from PIL import Image
import zstandard
sys.path.insert(0, '/home/claude/tools')
import bfres_nx, bntx_any, wii_tex, mdl0
from sarc import sarc, sarc_rebuild

WII = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/NSMBWii/DATA/files/Object/'
GAME = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/SMM2Recomp-windows-x86_64/extracted/romfs/Model/'

CAM_X, CAM_Y = -3600.0, 900.0
TAN_H = 0.51
WII_W, WII_CY = 416.0, -20.0
D_NEAR, D_FAR = 4200.0, 14500.0        # depth of the Wii z = 479 (front) and z = -512 (back)
Z_FRONT, Z_BACK = 479.0, -512.0
TILES = (-720.0, 0.0, 720.0)           # (the Wii background repeats every 720 units)


def depth(z):
    t = np.clip((Z_FRONT - z) / max(Z_FRONT - Z_BACK, 1.0), 0, 1)
    return D_NEAR + t * (D_FAR - D_NEAR)


def place(P):
    d = depth(P[:, 2])
    s = 2 * TAN_H * d / WII_W
    return np.stack([CAM_X + P[:, 0] * s, CAM_Y + (P[:, 1] - WII_CY) * s, -d], 1)


def wii_layers(ids):
    """[(texture name, triangles positions (n,3,3), uvs (n,3,2), colours (n,3,4))] and {texture: RGBA image}"""
    out, tex = [], {}
    for n in ids:
        d = open(WII + n + '.arc', 'rb').read()
        if d[:1] == b'\x11':
            d = wii_tex.lz11(d)
        br = wii_tex.u8_files(d)[f'/g3d/{n}.brres']
        for k, v in wii_tex.brres_textures(br).items():
            tex[k] = (v if hasattr(v, 'size') else Image.fromarray(v)).convert('RGBA')
        g = mdl0.brres_group(br, '3DModels(NW4R)')
        for mn, mo in g.items():
            m = mdl0.Model(br, mo)
            for t, P, N, U, C in m.mesh(m.pose()):
                if len(P):
                    out.append((t, np.asarray(P, np.float64), np.asarray(U, np.float64), np.asarray(C, np.float64)))
    return out, tex


def sky_image(tex, w, h):
    """The Wii sky (an 8x512 intensity ramp the material tints blue) as colours."""
    a = np.asarray(tex.convert('L').resize((w, h), Image.LANCZOS)).astype(np.float32) / 255
    top, low = np.array([40, 120, 230], np.float32), np.array([215, 238, 255], np.float32)
    rgb = top[None, None] * (1 - a[..., None]) + low[None, None] * a[..., None]
    return np.dstack([rgb, np.full(a.shape, 255, np.float32)]).astype(np.uint8)


def build(theme, ids, plan):
    """plan: {wii texture: host shape name}; the sky texture: 'sky'. -> new .zs bytes, log"""
    raw = zstandard.ZstdDecompressor().decompress(open(GAME + f'WU_DV_{theme}.Nin_NX_NVN.zs', 'rb').read(),
                                                  max_output_size=1 << 28)
    files = sarc(raw)
    B = bfres_nx.Bfres(files['output.bfres'])
    mo = B.models()[f'WU_DV_{theme}']
    shapes = B.shapes(mo)
    b = B.b
    # shape -> material -> its first texture
    marr = B.q(mo + 0x38)
    def mat_tex(sh):
        mi = struct.unpack_from('<H', b, sh + 0x52)[0]
        return B.name(B.q(B.q(marr + 0xA8 * mi + 0x30)))
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]
    t = bytearray(b[bo:bo + bs])
    nt = struct.unpack_from('<I', t, 0x24)[0]
    tidx = {bntx_any.info(t, i)['name']: i for i in range(nt)}
    layers, wtex = wii_layers(ids)
    log = []
    used = set()
    for wname, (host, tiles) in plan.items():
        sh = shapes[host]
        ti = tidx[mat_tex(sh)]
        inf = bntx_any.info(t, ti)
        W, H = inf['w'], inf['h']
        if wname == 'sky':
            sk = [L for L in layers if 'sora' in L[0]][0]
            bntx_any.encode_all_mips(t, ti, sky_image(wtex[sk[0]], W, H))
            d = D_FAR + 700
            hw, hh = TAN_H * d * 3.0, TAN_H * d * 2.5
            P = np.array([[CAM_X - hw, CAM_Y + hh, -d], [CAM_X + hw, CAM_Y + hh, -d],
                          [CAM_X - hw, CAM_Y - hh, -d], [CAM_X + hw, CAM_Y - hh, -d]])
            # (the Wii ramp: v 0 at the top of the sky (y 384), v 1 at its foot (y -128))
            top = CAM_Y + (384 - WII_CY) * 2 * TAN_H * d / WII_W
            foot = CAM_Y + (-128 - WII_CY) * 2 * TAN_H * d / WII_W
            v = np.clip((top - P[:, 1]) / (top - foot), 0, 1)
            U = np.stack([np.array([0, 1, 0, 1.0]), v], 1)
            B.write_shape(sh, {'_p0': P, '_n0': np.tile([0, 0, 1.0], (4, 1)), '_c0': np.ones((4, 4)), '_u0': U},
                          [0, 2, 1, 1, 2, 3])
            used.add(host); log.append(f'sky -> {host}'); continue
        names = list(wname) if isinstance(wname, tuple) else [wname]
        big = Image.new('RGBA', (W, H))
        uvmap = {}
        if len(names) > 1:  # (an atlas of textures used once each (UVs 0..1): side by side)
            k = len(names)
            for i, nm in enumerate(names):
                big.paste(wtex[nm].resize((W // k, H), Image.LANCZOS), (i * (W // k), 0))
                uvmap[nm] = (lambda u, i=i, k=k: np.stack([(np.clip(u[:, 0], 0, 1) + i) / k, u[:, 1]], 1))
        else:
            img = wtex[names[0]]
            tw, th = img.size
            # (a smaller Wii texture tiled in the host's, its UVs scaled by the same amount: repeating still works)
            rx, ry = max(1, W // tw), max(1, H // th)
            tile = img.resize((W // rx, H // ry), Image.LANCZOS)
            for i in range(rx):
                for j in range(ry):
                    big.paste(tile, (i * (W // rx), j * (H // ry)))
            uvmap[names[0]] = (lambda u, rx=rx, ry=ry: u / [rx, ry])
        bntx_any.encode_all_mips(t, ti, np.asarray(big))
        P, U, C = [], [], []
        for name, p, u, c in layers:
            if name not in names:
                continue
            for dx in tiles:
                q = p.reshape(-1, 3).copy(); q[:, 0] += dx
                P.append(place(q)); U.append(uvmap[name](u.reshape(-1, 2))); C.append(c.reshape(-1, 4))
        P, U, C = np.concatenate(P), np.concatenate(U), np.concatenate(C)
        # (the Wii mesh comes as loose triangles: shared corners merged into one vertex)
        key = np.round(np.hstack([P, U * 4096, C * 255]), 3)
        uq, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
        P, U, C = P[first], U[first], C[first]
        n = len(P)
        B.write_shape(sh, {'_p0': P, '_n0': np.tile([0, 0, 1.0], (n, 1)), '_c0': C, '_u0': U}, inv.reshape(-1))
        used.add(host); log.append(f'{wname} -> {host} ({n} vertices, {len(inv)} indices, {W}x{H})')
    have_sky = 'sky' in plan
    for name, sh in shapes.items():
        if name in used:
            continue
        # (no Wii sky: NSMBU's backdrop (black, wallpaper) stays, so the Wii layers are not on the empty clear colour)
        if not have_sky and any(k in name.lower() for k in ('back', 'sky', 'sora', 'bgwall', 'kabegami')):
            log.append(f'{name}: kept (backdrop)'); continue
        z = np.zeros((3, 3)); z[:, 2] = -1e5
        B.write_shape(sh, {'_p0': z, '_n0': np.tile([0, 0, 1.0], (3, 1)), '_c0': np.zeros((3, 4)),
                           '_u0': np.zeros((3, 2))}, [0, 1, 2])
        log.append(f'{name}: emptied')
    b[bo:bo + bs] = t
    files['output.bfres'] = bytes(b)
    new = sarc_rebuild(raw, files)
    return zstandard.ZstdCompressor(level=19).compress(new), log


T3, T2, T1 = (-720.0, 0.0, 720.0), (-360.0, 360.0), (0.0,)
PLAIN = {
    'sky': ('sora__mt_sora_all', T1),
    'B_nohara_heigen_128X64': ('pCylinder13__mt_dansou', T3),
    'B_nohara_tuti': ('Tree_trunk2_1__Tree_trunk_m', T3),
    'B_nohara_yama_blue': ('mountain__mt_ishi_a', T1),
    'B_nohara_yama_green': ('mountain22__DV_ishi_01', T1),
    'B_nohara_yama_pink': ('mountain__mt_ishi_a2', T1),
    'B_nohara_yama_yellow': ('mountain__mt_ishi_b2', T1),
    'B_nohara_yama_blue2': ('mountain__mt_ishi_b', T1),
    'B_nohara_heigen_nuki_128X64_comp': ('polySurface2991__mt_kumo1_kage', T3),
    'B_nohara_hana': ('leaf_12_1__Leaf_S_02', T2),
    'B_nohara_kusa_ita': ('leaf_10_1__Leaf_S_01', T3),
    'B_nohara_kumo2': ('polySurface2996__mt_hal4', T1),
    # (the fog band is see-through by its vertex colours only: left out, it came out as a white band)
    'B_nohara_kumo_oku': ('shiro__mt_shiro', T3),
    ('B_nohara_yama_R_boke', 'B_nohara_yama_Y_boke', 'B_nohara_yama_G_boke'): ('kusa2__mt_hal1', T1),
}

def auto_plan(theme, ids):
    """A plan for any theme: each Wii texture (largest first) in the smallest host shape it fits in (a see-through
    texture only in a host whose format has alpha); the near layers repeated 3 times when they fit, else fewer."""
    global Z_FRONT, Z_BACK
    raw = zstandard.ZstdDecompressor().decompress(open(GAME + f'WU_DV_{theme}.Nin_NX_NVN.zs', 'rb').read(),
                                                  max_output_size=1 << 28)
    B = bfres_nx.Bfres(sarc(raw)['output.bfres'])
    mo = B.models()[f'WU_DV_{theme}']
    b = B.b
    marr = B.q(mo + 0x38)
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]
    t = bytes(b[bo:bo + bs])
    nt = struct.unpack_from('<I', t, 0x24)[0]
    tinfo = {bntx_any.info(t, i)['name']: bntx_any.info(t, i) for i in range(nt)}
    hosts = []
    for name, sh in B.shapes(mo).items():
        f0, mi, bone = struct.unpack_from('<3H', b, sh + 0x50)
        if bone:  # (fixed to a moving bone: left out)
            continue
        fv = B.fvtx(sh); me = B.mesh(sh)
        if '_p0' not in fv['attrs'] or '_u0' not in fv['attrs']:
            continue
        tn = B.name(B.q(B.q(marr + 0xA8 * mi + 0x30)))
        ti = tinfo[tn]
        hosts.append(dict(name=name, v=fv['sizes'][0] // fv['strides'][0],
                          i=struct.unpack_from('<I', b, me['size_info'])[0] // 2,
                          alpha=(ti['fmt'] >> 8) in (0x1c, 0x20, 0x0b), px=ti['w'] * ti['h'], tex=tn))
    layers, wtex = wii_layers(ids)
    zs = np.concatenate([L[1].reshape(-1, 3)[:, 2] for L in layers])
    Z_FRONT, Z_BACK = float(zs.max()), float(zs.min())
    need = {}
    for name, p, u, c in layers:
        k = np.round(np.hstack([p.reshape(-1, 3), u.reshape(-1, 2) * 4096, c.reshape(-1, 4) * 255]), 3)
        nv = len(np.unique(k, axis=0)); ni = len(k)
        a = need.get(name, [0, 0, -1e9]); need[name] = [a[0] + nv, a[1] + ni, max(a[2], float(p[..., 2].max()))]
    plan, free = {}, list(hosts)
    sky = [n for n in need if 'sora' in n.lower() or 'sky' in n.lower()]
    if sky:
        cand = sorted([h for h in free if h['v'] >= 4], key=lambda h: (('sora' not in h['name'] and 'sky' not in h['tex'].lower()), h['v']))
        if cand:
            plan['sky'] = (cand[0]['name'], T1); free.remove(cand[0])
        del need[sky[0]]
    for name, (nv, ni, zmax) in sorted(need.items(), key=lambda x: -x[1][1]):
        a = np.asarray(wtex[name])[..., 3]
        want_alpha = (a < 128).mean() > 0.01
        near = zmax > Z_BACK + 0.6 * (Z_FRONT - Z_BACK)
        for tiles in ((T3, T2, T1) if near else (T1,)):
            ok = [h for h in free if h['v'] >= nv * len(tiles) and h['i'] >= ni * len(tiles) and (h['alpha'] or not want_alpha)]
            if ok:
                h = min(ok, key=lambda h: (h['i'], -h['px']))
                plan[name] = (h['name'], tiles); free.remove(h); break
        else:
            print('no host for', name, nv, ni)
    return plan


THEMES = {'plain': ['bgB_0102', 'bgA_0102'], 'underground': ['bgB_0302', 'bgA_0302'], 'castle': ['bgB_0E02', 'bgA_0E02'],
          'water': ['bgB_0502', 'bgA_0502'], 'desert': ['bgB_0402', 'bgA_0402'], 'snow': ['bgB_0702', 'bgA_0702'],
          'athletic': ['bgB_0B02', 'bgA_0B02'], 'woods': ['bgB_0602', 'bgA_0602'], 'airship': ['bgB_5602', 'bgA_5602'],
          'hauntedhouse': ['bgB_3F02', 'bgA_3F02']}

if __name__ == '__main__':
    import os
    for th in (sys.argv[1:] or THEMES):
        if th == 'plain':
            Z_FRONT, Z_BACK = 479.0, -512.0
            plan = PLAIN
        else:
            plan = auto_plan(th, THEMES[th])
        zs, log = build(th, THEMES[th], plan)
        print(th, '\n  ' + '\n  '.join(log))
        open(f'/tmp/WW_DV_{th}.Nin_NX_NVN.zs', 'wb').write(zs)
        print(th, len(zs), os.path.getsize(GAME + f'WU_DV_{th}.Nin_NX_NVN.zs'))
    sys.exit(0)

if __name__ == '__old__':
    zs, log = build('plain', ['bgB_0102', 'bgA_0102'], PLAIN)
    print('\n'.join(log))
    open('/tmp/WW_DV_plain.Nin_NX_NVN.zs', 'wb').write(zs)
    print(len(zs), len(open(GAME + 'WU_DV_plain.Nin_NX_NVN.zs', 'rb').read()))
