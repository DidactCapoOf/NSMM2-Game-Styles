"""NSMB Wii enemies/items for SMM2's NSMBU style: SMM2 draws them as pre-rendered frame sequences (per animation:
<anim>_Alb.<frame> BC7 albedo and <anim>_Nrm.<frame> R8G8 snorm normals at half size). Each frame is rendered again
from the player's own NSMB Wii model and animation, framed like the NSMBU frame it replaces (same height, feet line,
centre), and written into a copy of the NSMBU model file (same textures, same sizes) named WW_<...>."""
import os, sys, struct, re
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import zstandard, bntx_any, mdl0, wii_tex, sprite_render as sr
from sarc import sarc, sarc_rebuild

GAME = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/SMM2Recomp-windows-x86_64/extracted/romfs/'
WIIOBJ = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/NSMBWii/DATA/files/Object/'
SS = 4  # supersampling

# NSMBU model -> (Wii arc, Wii model, {NSMBU anim: (Wii anim, Wii cycle length or None = whole)}, view yaw)
ENEMIES = {
    'WU_Enemy_kuribo': ('kuribo', 'kuribo', {'walk': ('walk', 60), 'damage': ('damage', None),
                                             'swim': ('walk', 60), 'swim_wait': ('walk', 60)}, -35),
}


def load_wii(arc, model):
    fs = wii_tex.u8_files(open(WIIOBJ + arc + '.arc', 'rb').read())
    d = [v for k, v in fs.items() if k.endswith('.brres')][0]
    m = mdl0.Model(d, mdl0.brres_group(d, '3DModels(NW4R)')[model])
    tex = {k: v.convert('RGBA') for k, v in wii_tex.brres_textures(d).items()}
    anims = {k: mdl0.Chr0(d, o) for k, o in mdl0.brres_group(d, 'AnmChr(NW4R)').items()}
    return m, tex, anims


def render_frame(m, tex, anim, f, view, W, H, center, scale):
    loc = anim.local(m, f) if anim else None
    rgba, nrm = sr.render(m.mesh(m.pose(loc)), tex, view, W * SS, H * SS, center, scale * SS)
    return rgba, nrm


def down(rgba, nrm, W, H):
    a = rgba.reshape(H, SS, W, SS, 4)
    cov = a[..., 3].mean(axis=(1, 3))
    col = (a[..., :3] * a[..., 3:4]).sum(axis=(1, 3)) / np.maximum(a[..., 3].sum(axis=(1, 3)), 1e-6)[..., None]
    n = nrm.reshape(H, SS, W, SS, 3).sum(axis=(1, 3))
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    return np.dstack([col, cov]), n


def bbox(alpha, th=0.5):
    ys, xs = np.nonzero(alpha > th)
    return (xs.min(), xs.max(), ys.min(), ys.max()) if len(xs) else None


def convert(name):
    arc, model, amap, yaw = ENEMIES[name]
    m, tex, anims = load_wii(arc, model)
    pack = sarc(open(GAME + 'Pack/WU_Model.pack', 'rb').read())
    zs = pack[f'Model/{name}.Nin_NX_NVN.zs']
    raw = zstandard.ZstdDecompressor().decompress(zs, max_output_size=1 << 28)
    files = sarc(raw)
    fres = bytearray(files['output.bfres'])
    bo = fres.find(b'BNTX'); bs = struct.unpack_from('<I', fres, bo + 0x1C)[0]
    b = bytearray(fres[bo:bo + bs])
    n = struct.unpack_from('<I', b, 0x24)[0]
    infos = [bntx_any.info(b, i) for i in range(n)]
    groups = {}
    for i, t in enumerate(infos):
        mm = re.match(r'(.+)_(Alb|Nrm)\.(\d+)$', t['name'])
        if mm:
            groups.setdefault(mm.group(1), {}).setdefault(int(mm.group(3)), {})[mm.group(2)] = i
    view = sr.rot_y(yaw)
    sheets = []
    for g, frames in groups.items():
        wanim, cyc = amap.get(g, (None, None))
        anim = anims.get(wanim)
        keys = sorted(frames)
        span = (keys[-1] + (keys[1] - keys[0] if len(keys) > 1 else 1))
        # NSMBU framing of this animation (union of its albedo frames)
        boxes = []
        for k in keys:
            im, t = bntx_any.decode(bytes(b), frames[k]['Alb'])
            boxes.append(bbox(im[..., 3] / 255))
        W, H = infos[frames[keys[0]]['Alb']]['w'], infos[frames[keys[0]]['Alb']]['h']
        ux0 = min(x[0] for x in boxes); ux1 = max(x[1] for x in boxes)
        uy0 = min(x[2] for x in boxes); uy1 = max(x[3] for x in boxes)
        # ours: bounds of the posed model over the same frames, in the camera's plane
        total = anim.frames if anim else 1
        cyc = cyc or total
        fr_of = lambda k: (k / span) * cyc if anim else 0
        pts = []
        for k in keys:
            loc = anim.local(m, fr_of(k)) if anim else None
            P = np.concatenate([x[1].reshape(-1, 3) for x in m.mesh(m.pose(loc)) if len(x[1])]) @ view.T
            pts.append(P)
        P = np.concatenate(pts)
        mx0, mx1, my0, my1 = P[:, 0].min(), P[:, 0].max(), P[:, 1].min(), P[:, 1].max()
        scale = min((uy1 - uy0 + 1) / (my1 - my0), (ux1 - ux0 + 1) / (mx1 - mx0))  # (fits both ways)
        # centre: model point that lands on the NSMBU box's centre (x) and feet line (y)
        cx = (mx0 + mx1) / 2 - ((ux0 + ux1 + 1) / 2 - W / 2) / scale
        cy = my0 + ((H - (uy1 + 1)) - H / 2) / scale * -1
        cy = my0 - (H / 2 - (uy1 + 1)) / scale
        center_view = np.array([cx, cy + 0 * 0, 0.0])
        center = view.T @ center_view
        row = []
        for k in keys:
            rgba, nrm = render_frame(m, tex, anim, fr_of(k), view, W, H, center, scale)
            alb, nv = down(rgba, nrm, W, H)
            al8 = (np.clip(alb, 0, 1) * 255 + .5).astype(np.uint8)
            # (premultiplied-looking edges like NSMBU's: colour kept under transparent pixels)
            bntx_any.encode_into(b, frames[k]['Alb'], al8)
            if 'Nrm' in frames[k]:
                ti = infos[frames[k]['Nrm']]
                nh = np.asarray(Image.fromarray((nv * 127 + 128).clip(0, 255).astype(np.uint8)).resize(
                    (ti['w'], ti['h']), Image.BILINEAR)).astype(np.int16) - 128
                rg = np.zeros((ti['h'], ti['w'], 4), np.uint8)
                rg[..., 0] = nh[..., 0].astype(np.int8).view(np.uint8)
                rg[..., 1] = nh[..., 1].astype(np.int8).view(np.uint8)
                bntx_any.encode_into(b, frames[k]['Nrm'], rg)
            row.append(Image.fromarray(al8))
        sheets.append((g, row))
    fres[bo:bo + bs] = b
    files['output.bfres'] = bytes(fres)
    out = zstandard.ZstdCompressor(level=19).compress(sarc_rebuild(raw, files))
    return out, sheets
