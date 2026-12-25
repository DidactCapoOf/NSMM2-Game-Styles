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

# NSMBU model -> (Wii arc, view yaw, {NSMBU frame group: (Wii model, Wii animation or None, cycle or None, spin)})
# cycle: Wii frames for one NSMBU loop (None = the whole animation); spin: turn the model a full circle over the
# group (NSMBU's "Yrot_" shell frames). Groups not listed keep NSMBU's frames.
E = lambda m, a=None, c=None, spin=False: (m, a, c, spin)
ENEMIES = {
    'WU_Enemy_kuribo': ('kuribo', -35, {'walk': E('kuribo', 'walk', 60), 'damage': E('kuribo', 'damage'),
                                         'swim': E('kuribo', 'walk', 60), 'swim_wait': E('kuribo', 'walk', 60)}),
    'WU_Enemy_nokonokoA': ('nokonokoA', -35, {'walkA': E('nokonokoA', 'walkA'), 'flyA': E('nokonokoA', 'flyA'),
                                               'revival': E('nokonoko_shell', 'revival_shell'),
                                               'Yrot_nokonokoA_shell': E('nokonoko_shell', None, None, True)}),
    'WU_Enemy_togezo': ('togezo', -35, {'walk': E('togezo', 'walk'), 'togezo_shell2': E('togezo_shell', None, None, True),
                                         'Yrot_togezo_shell': E('togezo_shell', None, None, True)}),
    'WU_Enemy_met': ('met', -35, {'walk': E('met', 'walk'), 'met_shell_model2': E('met_shell', None, None, True),
                                   'Yrot_met_shell': E('met_shell', None, None, True)}),
    'WU_Enemy_togemetA': ('met_toge', -35, {'walk': E('met_toge', 'walk')}),
    'WU_Enemy_teresa': ('teresa', -20, {'edited_wait': E('teresaA', 'wait'),
                                         'shay_teresaB': E('teresaB', 'shay_teresaB')}),
    'WU_Enemy_killer': ('killer', -90, {'search': E('killer', 'search')}),
#   'WU_Enemy_pukupukuA': ('pukupuku', -60, {'swim': E('pukupuku', 'swim', 72)}),
    'WU_Enemy_karon': ('karon', -35, {'walk': E('karon', 'walk'), 'down': E('karon', 'down'),
                                       'revive': E('karon', 'revive'), 'big_stop': E('karon', 'big_stop')}),
    'WU_Enemy_bombhei': ('bombhei', -35, {'walk': E('bombhei', 'walk'), 'stop': E('bombhei', 'stop')}),
    'WU_Enemy_gesso': ('gesso', 0, {'edited_te_pata': E('gesso', 'swim2')}),
    'WU_Enemy_jugem': ('jugem', -30, {'wait': E('jugem', 'wait'), 'throw': E('jugem', 'throw'),
                                       'throwR': E('jugem', 'throw'), 'dead': E('jugem', 'dead')}),
    'WU_Enemy_jugem_cloud': ('jugem', -30, {'cloud': E('cloud', 'cloud_wait')}),
#   'WU_Enemy_packun': ('pakkun', -30, {'dokan_attack': E('pakkun', 'attack')}),  # (dokan_attack: head squashed)
#   'WU_Enemy_packunblack': ('pakkun_black', -30, {'attack': E('pakkun_black', 'attack')}),
    'WU_Enemy_bros': ('bros', -35, {'walk': E('bros', 'walk'), 'throw': E('bros', 'throw'),
                                     'throw_held': E('bros', 'throw'), 'jump_st': E('bros', 'jump_st'),
                                     'jump_md': E('bros', 'jump_md'), 'jump_ed': E('bros', 'jump_ed'),
                                     'dead': E('bros', 'dead'), 'bros_hammer': E('bros_hammer')}),
    'WU_Enemy_wanwan': ('wanwan', -35, {'wait': E('wanwan', 'wait')}),
    'WU_Enemy_fishbone': ('fishbone', -60, {'swim': E('fishbone', 'swim'), 'attack': E('fishbone', 'attack'),
                                             'attack_st': E('fishbone', 'attack_st')}),
    'WU_Enemy_choropoo': ('choropoo', -30, {'walk': E('choropoo', 'walk'), 'go_out_st': E('choropoo', 'go_out_st')}),
#   'WU_Enemy_gabon': (later: renders black)
    'WU_Enemy_hanachan': ('hanachan_body', -45, {'walk_normal_body': E('hanachan_body', 'walk_normal'),
                                                  }),  # (angry: red in NSMBU, a colour animation in Wii: later)
    'WU_Enemy_kameck': ('kameck', -30, {'wait': E('kameck', 'wait')}),
#   'WU_Enemy_wingcommon': ('wing', -35, {'wing_pata': E('wing', 'wing_pata')}),
    'WU_Item_kinoko': ('I_kinoko', 0, {'out2': E('I_kinoko', 'wait2')}),
    'WU_Item_flower': ('I_fireflower', 0, {'wait': E('I_fireflower', 'wait2'), 'out2': E('I_fireflower', 'out2')}),
    'WU_Item_star': ('I_star', 0, {'wait2': E('I_star', 'wait2')}),
    'WU_Item_special': ('I_propeller', 0, {'I_propeller': E('I_propeller_model', 'wait2')}),
}


# NSMBU models drawn with another of the Wii model's textures (red Koopa, green Cheep Cheep...)
TEXSWAP = {
    'WU_Enemy_nokonokoB': {'nokonoko.1': 'nokonoko.2', 'nokonoko_shell.1': 'nokonoko_shell.2'},
    'WU_Enemy_pukupukuA': {'pukupuku.0': 'pukupuku.1'},
    'WU_Item_kinoko1up': {'I_kinoko.0': 'I_kinoko.1'},  # (NSMBU's A is green, B red)
}
ENEMIES.update({
    # (edit_out2 and flower2 / special2 carry the editor's badges (1UP, the small mushroom): left as NSMBU's)
    'WU_Item_kinoko1up': ('I_kinoko', 0, {'out2': E('I_kinoko', 'wait2')}),
    # (NSMB Wii has no Super Acorn: its part is the Penguin Suit in the Wii style)
    'WU_Item_specialEX': ('I_penguin', 0, {'out2': E('I_penguin', 'wait2')}),
    'WU_Enemy_pukupukuA': ('pukupuku', -60, {'swim': E('pukupuku', 'swim', 72)}),
    'WU_Enemy_pukupukuB': ('pukupuku', -60, {'swim': E('pukupuku', 'swim', 72)}),
    'WU_Enemy_packun': ('pakkun', -30, {'dokan_attack': E('pakkun', 'dokan_attack')}),
    'WU_Enemy_packunblack': ('pakkun_black', -30, {'attack': E('pakkun_black', 'attack')}),
    'WU_Enemy_wingcommon': ('wing', -35, {'wing_pata': E('wing', 'wing_pata')}),
    'WU_Enemy_dossun': ('dossun', 0, {'dossun_close_edited': E('dossun'), 'dossun_look_edited': E('dossun'),
                                      'dossun_open_edited': E('dossun')}),
    'WU_Enemy_bubble': ('bubble', -30, {'bubble': E('bubble')}),
    # (Lakitu's Spiny egg: NSMBU spins it over its Wait frames; the Wii's egg model, turned a full circle)
    'WU_Enemy_paipo': ('paipo', 0, {'Wait': E('paipo', None, None, True)}),
    'WU_Enemy_nokonokoB': ('nokonokoA', -35, {'walkA': E('nokonokoA', 'walkA'), 'flyA': E('nokonokoA', 'flyA'),
                                               'revival': E('nokonoko_shell', 'revival_shell'),
                                               'Yrot_nokonokoA_shell': E('nokonoko_shell', None, None, True)}),
})


# (2026-12-25, segunda vuelta) baked vertex colours: on some Wii models they are not a plain multiply (the TEV uses
# them as a mask for the light map), so multiplying makes them black or muddy: the Urchin's sphere (all black), the
# Penguin Suit item's belly and feet, Wiggler's body. value = floor: colour = floor + (1 - floor) * vertex colour
# (1.0 = white, as for the player's penguin model).
VC_FLOOR = {'unizo': 1.0, 'I_penguin': 1.0, 'hanachan_body': 1.0, 'chorobon': 1.0, 'bilikyu': 1.0}
# sphere-mapped shine of the Wii's env textures (TEV adds them: Fuzzy's and Amp's look comes mostly from them)
ENV_ADD = {'chorobon': ('chorobon_env', 0.9), 'bilikyu': ('bilikyu_env', 0.9)}
# texture levels lifted (Fuzzy's eyes: grey in the 8x8 texture, white after the TEV)
TEX_LIFT = {'chorobon': {'chorobon': 1.9}}


def _fix_mesh(arc, mesh):
    f = VC_FLOOR.get(arc)
    if f is None:
        return mesh
    return [(t, P, N, U, (f + (1 - f) * C) if len(C) else C) for t, P, N, U, C in mesh]


def _env_add(arc, tex, rgba, nrm):
    e = ENV_ADD.get(arc)
    if not e or e[0] not in tex:
        return rgba
    env = np.asarray(tex[e[0]].convert('RGB'), np.float32) / 255
    h, w = env.shape[:2]
    u = ((nrm[..., 0] * 0.5 + 0.5) * (w - 1)).clip(0, w - 1).astype(int)
    v = ((-nrm[..., 1] * 0.5 + 0.5) * (h - 1)).clip(0, h - 1).astype(int)
    out = rgba.copy()
    out[..., :3] = np.clip(out[..., :3] + env[v, u] * e[1] * (out[..., 3:4] > 0), 0, 1)
    return out


class Attached:
    """A model with another drawn at one of its bones (Cooligan's sunglasses at glasses_point)."""
    def __init__(self, base, extra, bone):
        self.base, self.extra = base, extra
        self.bone = [b['name'] for b in base.bones].index(bone)
        self.bones = base.bones
        self.bone_by_name = base.bone_by_name
        self.objects = getattr(base, 'objects', [])
    def pose(self, local=None):
        return self.base.pose(local)
    def mesh(self, W):
        out = list(self.base.mesh(W))
        M = W[self.bone]
        for t, P, N, U, C in self.extra.mesh(self.extra.pose()):
            if not len(P):
                continue
            P2 = (P.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3]).reshape(P.shape)
            N2 = (N.reshape(-1, 3) @ M[:3, :3].T).reshape(N.shape)
            out.append((t, P2, N2, U, C))
        return out


ATTACH = {'penguin2': [('penguin+glasses', 'penguin', 'penguin_glasses', 'glasses_point')]}


def load_wii(arc, model=None):
    if model is None and arc in ATTACH:
        models, tex, anims = _load_wii(arc)
        for name, base, extra, bone in ATTACH[arc]:
            models[name] = Attached(models[base], models[extra], bone)
        return models, tex, anims
    return _load_wii(arc, model)


def _load_wii(arc, model=None):
    fs = wii_tex.u8_files(open(WIIOBJ + arc + '.arc', 'rb').read())
    d = [v for k, v in fs.items() if k.endswith('.brres')][0]
    if model is None:
        models = {k: mdl0.Model(d, o) for k, o in mdl0.brres_group(d, '3DModels(NW4R)').items()}
        tex = {k: v.convert('RGBA') for k, v in wii_tex.brres_textures(d).items()}
        anims = {k: mdl0.Chr0(d, o) for k, o in mdl0.brres_group(d, 'AnmChr(NW4R)').items()}
        return models, tex, anims
    m = mdl0.Model(d, mdl0.brres_group(d, '3DModels(NW4R)')[model])
    tex = {k: v.convert('RGBA') for k, v in wii_tex.brres_textures(d).items()}
    anims = {k: mdl0.Chr0(d, o) for k, o in mdl0.brres_group(d, 'AnmChr(NW4R)').items()}
    return m, tex, anims


def render_frame(m, tex, anim, f, view, W, H, center, scale, arc=None):
    loc = anim.local(m, f) if anim else None
    rgba, nrm = sr.render(_fix_mesh(arc, m.mesh(m.pose(loc))), tex, view, W * SS, H * SS, center, scale * SS)
    return _env_add(arc, tex, rgba, nrm), nrm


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
    arc, yaw, amap = ENEMIES[name]
    models, tex, anims = load_wii(arc)
    for tn, k in TEX_LIFT.get(arc, {}).items():  # (levels lifted, see TEX_LIFT)
        if tn in tex:
            a = np.asarray(tex[tn], np.float32)
            a[..., :3] = np.clip(a[..., :3] * k, 0, 255)
            tex[tn] = Image.fromarray(a.astype(np.uint8))
    for a, b in TEXSWAP.get(name, {}).items():  # (colour variants: the Wii model's other texture)
        tex[a] = tex[b]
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
    sheets = []
    for g, frames in groups.items():
        if g not in amap:
            continue
        mname, wanim, cyc, spin = amap[g]
        g_arc, g_tex = arc, tex
        if ':' in mname:  # (another Wii archive for this group: "arc:model", e.g. two enemies on one host part)
            g_arc, mname = mname.split(':')
            o_models, o_tex, o_anims = load_wii(g_arc)
            m, g_tex = o_models[mname], {**tex, **o_tex}
            anim = o_anims.get(wanim) if wanim else None
        else:
            m = models[mname]
            anim = anims.get(wanim) if wanim else None
        keys = sorted(frames)
        span = (keys[-1] + (keys[1] - keys[0] if len(keys) > 1 else 1))
        # NSMBU framing of this animation (union of its albedo frames)
        W, H = infos[frames[keys[0]]['Alb']]['w'], infos[frames[keys[0]]['Alb']]['h']
        boxes = []
        for k in keys:  # (frames can be bigger than the first, e.g. twice: their boxes are brought to its size)
            im, t = bntx_any.decode(bytes(b), frames[k]['Alb'])
            bx = bbox(im[..., 3] / 255)
            if bx is None:
                continue
            fw, fh = im.shape[1] / W, im.shape[0] / H
            boxes.append((bx[0] / fw, bx[1] / fw, bx[2] / fh, bx[3] / fh))
        ux0 = min(x[0] for x in boxes); ux1 = max(x[1] for x in boxes)
        uy0 = min(x[2] for x in boxes); uy1 = max(x[3] for x in boxes)
        # ours: bounds of the posed model over the same frames, in the camera's plane
        total = anim.frames if anim else 1
        cyc = cyc or total
        fr_of = lambda k: (k / span) * cyc if anim else 0
        view_of = lambda k: sr.rot_y(yaw + (360.0 * k / span if spin else 0))
        view = view_of(keys[0])
        pts = []
        for k in keys:
            loc = anim.local(m, fr_of(k)) if anim else None
            P = np.concatenate([x[1].reshape(-1, 3) for x in m.mesh(m.pose(loc)) if len(x[1])]) @ view_of(k).T
            pts.append(P)
        P = np.concatenate(pts)
        mx0, mx1, my0, my1 = P[:, 0].min(), P[:, 0].max(), P[:, 1].min(), P[:, 1].max()
        scale = min((uy1 - uy0 + 1) / (my1 - my0), (ux1 - ux0 + 1) / (mx1 - mx0))  # (fits both ways)
        # centre: model point that lands on the NSMBU box's centre (x) and feet line (y)
        cx = (mx0 + mx1) / 2 - ((ux0 + ux1 + 1) / 2 - W / 2) / scale
        cy = my0 + ((H - (uy1 + 1)) - H / 2) / scale * -1
        cy = my0 - (H / 2 - (uy1 + 1)) / scale
        center_view = np.array([cx, cy, 0.0])
        row = []
        for k in keys:
            vk = view_of(k)
            Wk, Hk = infos[frames[k]['Alb']]['w'], infos[frames[k]['Alb']]['h']  # (frames can differ in size)
            rgba, nrm = render_frame(m, g_tex, anim, fr_of(k), vk, Wk, Hk, vk.T @ center_view, scale * Wk / W, g_arc)
            alb, nv = down(rgba, nrm, Wk, Hk)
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
