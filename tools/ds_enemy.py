"""NSMB DS enemies and items for SMM2's NSMBU slots (stage 3, 2026-12-25), the way enemy_wii.py does the Wii ones: each
NSMBU pre-rendered frame is drawn again from the DS's own model (ds_anim.py: NSBMD + NSBCA) or 2D sprite
(obj/I_*_ncg.bin), with its textures scaled up x4 (hq4x with mirrored borders) and framed like the NSMBU frame. The
result goes into WU_Model.pack with the original layout (pack_inplace.py) and into
mods\\nsmb_ds\\fuentes\\modelos_ds.bin (texpatch.py records against the ORIGINAL pack).

Differences with enemy_wii.py: the framing uses the drawn pixels, not the vertices (the DS cuts tips out with the
texture's alpha); every group of a host shares the scale of its first group; the Spm maps get one plain value.

usage: python3 ds_enemy.py [host ...]   (no hosts: all, and writes modelos_ds.bin)"""
import os, re, struct, sys
import numpy as np
from scipy import ndimage
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import zstandard
import ndspy.lz10
import enemy_wii as ew, ds_anim, pack_inplace, texpatch, bntx_any, sprite_render as sr
import auto_wii as aw
from sarc import sarc, sarc_rebuild

NDS = '/home/claude/assets/nsmbds/'
DSE = NDS + 'enemy/'
OUT = '/mnt/user-data/outputs/subir/ds3/'
SHEETS = '/home/claude/ds3/sheets/'
SS = 4


# ---------------------------------------------------------------- 3D sources
def hq_mirror(im, n=4):
    """hq4x with the texture's own mirrored neighbours around it (no seams at its borders)."""
    p = 4
    a = np.pad(np.asarray(im.convert('RGBA')), ((p, p), (p, p), (0, 0)), 'symmetric')
    b = aw.hq_up(Image.fromarray(a), n)
    return b.crop((p * n, p * n, b.width - p * n, b.height - p * n))


def recolor(im, how):
    a = np.asarray(im.convert('RGBA')).astype(np.float32); r, g, b = a[..., 0].copy(), a[..., 1].copy(), a[..., 2].copy()
    if how == 'g2r':     # green parts -> the red Koopa's
        m = (g > r * 1.15) & (g > b)
        a[m, 0], a[m, 1] = np.minimum(g[m] * 1.25, 255), r[m] * 0.8 + b[m] * 0.1
    elif how == 'r2b':
        m = (r > g * 1.6) & (r > b * 1.6)
        a[m, 0], a[m, 1], a[m, 2] = b[m], r[m] * 0.40, np.minimum(r[m] * 1.05, 255)
    elif how == 'r2g':
        m = (r > g * 1.6) & (r > b * 1.6)
        a[m, 0], a[m, 1], a[m, 2] = b[m] * 0.5, r[m] * 0.75, b[m]
    elif how == 'red':   # (the seeking Bullet Bill)
        l = a[..., :3].mean(-1); m = (np.abs(r - b) < 70) & (l < 215)
        a[m, 0], a[m, 1], a[m, 2] = np.minimum(l[m] * 2.2 + 60, 255), l[m] * 0.45, l[m] * 0.4
    return Image.fromarray(a.clip(0, 255).astype(np.uint8))


_models = {}


class M3:
    """One DS model, posed. fn(x) -> local matrices for x = 0..1 along the NSMBU group."""
    def __init__(self, model, anim=None, name=None, yaw=-45, spin=0, pitch=0, roll=0, a=0.0, b=1.0, frame=None,
                 swap=None, color=None, fn=None, attach=None):
        self.m = ds_anim.DSModel(DSE + model + '.nsbmd')
        for x, y in (swap or {}).items():
            self.m.textures[x] = self.m.textures[y]
        if color:
            for k in list(self.m.textures):
                self.m.textures[k] = recolor(self.m.textures[k], color)
        self.anim = ds_anim.DSAnimSet(DSE + anim + '.nsbca').anims[name] if anim else None
        self.yaw, self.spin, self.pitch, self.roll = yaw, spin, pitch, roll
        self.a, self.b, self.frame, self.fn, self.attach = a, b, frame, fn, attach
        self.hi = {}

    def view(self, x):
        c, s = np.cos(np.radians(self.roll)), np.sin(np.radians(self.roll))
        return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) @ sr.rot_x(self.pitch) @ sr.rot_y(self.yaw + self.spin * x)

    def local(self, x):
        if self.fn:
            return self.fn(self.m, x)
        if not self.anim:
            return None
        f = self.frame if self.frame is not None else (self.a + (self.b - self.a) * x) * self.anim.frames
        return self.anim.local(self.m, min(f, self.anim.frames - 1) if self.b == 1.0 and self.a == 0.0 else f)

    def draw(self, x, W, H, center, scale):
        """center: view-plane point (x, y) at the image centre."""
        v = self.view(x)
        self.m.view = v
        mesh = self.m.mesh(self.local(x))
        if self.attach:
            mesh = mesh + self.attach(self, x, v)
        for t in {q[0] for q in mesh}:
            if t not in self.hi and t in self.m.textures:
                self.hi[t] = hq_mirror(self.m.textures[t])
        return sr.render(mesh, self.hi, v, W, H, v.T @ np.array([center[0], center[1], 0.0]), scale)

    def bounds(self, x):
        v = self.view(x); self.m.view = v
        P = np.concatenate([q[1].reshape(-1, 3) for q in self.m.mesh(self.local(x))]) @ v.T
        lo, hi = P.min(0)[:2], P.max(0)[:2]
        c = (lo + hi) / 2; S = 240; sc = S / (max(hi - lo) * 1.3)   # (room for an attached part)
        rgba, _ = self.draw(x, S, S, c, sc)
        ys, xs = np.nonzero(rgba[..., 3] > 0)
        return (c[0] + (xs.min() - S / 2) / sc, c[0] + (xs.max() + 1 - S / 2) / sc,
                c[1] - (ys.max() + 1 - S / 2) / sc, c[1] - (ys.min() - S / 2) / sc)


# ---------------------------------------------------------------- 2D sources
def _ld(p):
    d = open(NDS + p, 'rb').read()
    return ndspy.lz10.decompress(d) if d[0] == 0x10 else d


def _pal(p):
    c = np.frombuffer(_ld(p), '<u2')
    return np.stack([(c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31], -1).astype(np.uint8)


JYO, ENE = 'BG_ncl/d_2d_A_J_jyotyu_ncl.bin', 'obj/I_enemy_ncl.bin'


def sprite(ncg, start, w, h, pal, bank, order=None):
    """w x h tiles (8bpp, 1D mapping) from tile `start` (or the tiles in `order`)."""
    d = np.frombuffer(_ld(ncg), np.uint8); t = d[:len(d) // 64 * 64].reshape(-1, 8, 8).astype(int); P = _pal(pal)
    im = np.zeros((h * 8, w * 8, 4), np.uint8)
    for i, k in enumerate(order or range(start, start + w * h)):
        q = t[k]
        im[i // w * 8:i // w * 8 + 8, i % w * 8:i % w * 8 + 8] = np.dstack([P[bank * 256 + q], np.where(q > 0, 255, 0)])
    return Image.fromarray(im)


def _down(im):
    """The sprite's pixels moved to the bottom of its tiles (the pressed switch is stored at the top)."""
    a = np.asarray(im); return Image.fromarray(np.roll(a, a.shape[0] - 1 - np.nonzero(a[..., 3])[0].max(), 0))


ITEM = lambda st, bank: sprite('obj/I_item_ncg.bin', st, 2, 2, JYO, bank)
MUSH = lambda bank: sprite('obj/I_item_ncg.bin', 4, 4, 2, JYO, bank)
BOO = lambda k: sprite('obj/I_teresa256_ncg.bin', 16 * k, 4, 4, ENE, 1)
PSW = lambda k: _down(sprite('obj/I_switch_ncg.bin', 4 * k, 2, 2, ENE, 2))
COIN = lambda k: sprite('BG_ncg/d_2d_TEN_A_J_jyotyu_ncg.bin', 0, 2, 2, JYO, 0, [2 * k, 2 * k + 1, 8 + 2 * k, 9 + 2 * k])


class S2:
    """DS 2D sprites: pick(x) -> index of the frame shown at x = 0..1. fixed: all the frames keep the first's box."""
    def __init__(self, frames, pick=lambda x: 0):
        self.lo, self.pick, self.hi = frames, pick, {}

    def bounds(self, x):
        a = np.asarray(self.lo[self.pick(x)])[..., 3]; ys, xs = np.nonzero(a)
        h = a.shape[0]
        return xs.min(), xs.max() + 1, h - ys.max() - 1, h - ys.min()

    def draw(self, x, W, H, center, scale):
        k = self.pick(x)
        if k not in self.hi:
            a = np.pad(np.asarray(self.lo[k]), ((2, 2), (2, 2), (0, 0)))
            b = aw.hq_up(Image.fromarray(a), 4)
            e = np.asarray(aw.hq_up(b, 4)).astype(np.float32) / 255   # (x16; the stairs left by the filter smoothed)
            al = ndimage.gaussian_filter(e[..., 3], 5)
            w = np.maximum(ndimage.gaussian_filter(e[..., 3], 3), 1e-4)
            c = np.stack([ndimage.gaussian_filter(e[..., q] * e[..., 3], 3) / w for q in range(3)], -1)
            self.hi[k] = np.dstack([c, al])
        a = self.hi[k]; h = self.lo[k].height
        X = (np.arange(W) + .5 - W / 2) / scale + center[0]; Y = h - (center[1] - (np.arange(H) + .5 - H / 2) / scale)
        xi, yi = np.floor((X + 2) * 16).astype(int), np.floor((Y + 2) * 16).astype(int)
        ok = ((yi >= 0) & (yi < a.shape[0]))[:, None] & ((xi >= 0) & (xi < a.shape[1]))[None]
        out = a[yi.clip(0, a.shape[0] - 1)][:, xi.clip(0, a.shape[1] - 1)] * ok[..., None]
        out[..., 3] = out[..., 3] > .5
        n = np.zeros(out.shape[:2] + (3,), np.float32); n[..., 2] = out[..., 3]
        return out, n


# ---------------------------------------------------------------- poses that mix animations
def _bros_throw(m, x):
    """The DS's throw ("at_walk") is written for an older skeleton (root, arms, head, hips): its arms over "walk"."""
    A = _bros_throw.a = getattr(_bros_throw, 'a', None) or ds_anim.DSAnimSet(DSE + 'hammer_bros.nsbca').anims
    out = A['walk'].local(m, x * 2 * 24 % 24)
    t = A['at_walk'].local(m, min(x * 30, 29))
    for i in (1, 2):
        u, _, vt = np.linalg.svd(t[i][:3, :3]); out[i] = out[i].copy(); out[i][:3, :3] = u @ vt
    return out


def _seq(anim, *parts):
    """parts: (until x, animation, first frame, last frame)"""
    cache = {}
    def fn(m, x):
        A = cache.setdefault('a', None) or ds_anim.DSAnimSet(DSE + anim + '.nsbca').anims
        cache['a'] = A
        x0 = 0.0
        for x1, n, f0, f1 in parts:
            if x < x1 or x1 == parts[-1][0]:
                return A[n].local(m, f0 + (f1 - f0) * min(1.0, (x - x0) / (x1 - x0)))
            x0 = x1
    return fn


_khead = {}


def _karon_head(src, x, v):
    """While the Dry Bones is a heap its body has no head: the DS draws karon_head apart (here: resting on the shell;
    the game's own position is set by its code, not in the files)."""
    m = src.m
    i = m.nodes.index('head')
    if np.linalg.norm(src.local(x)[i][:3, 0]) > 0.5:
        return []
    h = _khead.setdefault('m', ds_anim.DSModel(DSE + 'karon_head.nsbmd')); h.view = v
    lo = np.concatenate([q[1].reshape(-1, 3) for q in m.mesh(src.local(x))])
    hv = np.concatenate([q[1].reshape(-1, 3) for q in h.mesh()])
    root = np.array([(lo[:, 0].min() + lo[:, 0].max()) / 2, lo[:, 1].min() - hv[:, 1].min(), lo[:, 2].max() - hv[:, 2].max() * .3]) 
    out = []
    for t, P, N, U, C in h.mesh():
        nm = 'head:' + t
        if nm not in m.textures:
            m.textures[nm] = h.textures[t]
        P2 = P + root
        out.append((nm, P2.astype(np.float32), N, U, C))
    return out


# ---------------------------------------------------------------- hosts
def hosts():
    W = lambda mdl, an, **k: M3(mdl, an, 'walk', **k)
    noko = lambda **k: {
        'walkA': W('nokonoko', 'nokonoko', **k), 'flyA': M3('nokonoko', 'nokonoko', 'walk', **k),
        'revival': M3('nokonoko', fn=_seq('nokonoko', (0.35, 'dive', 0, 12), (0.8, 'dive_ed', 0, 29), (1.0, 'walk', 0, 6)), **k)}
    met = lambda mdl, **k: {'walk': W(mdl, 'met', **k), 'fly': W(mdl, 'met', **k)}
    walk0 = dict(anim='hammer_bros', name='walk')
    hs = {
        'WU_Enemy_kuribo': {'walk': W('kuribo', 'kuribo', yaw=-35), 'swim': W('kuribo', 'kuribo', yaw=-35),
                            'swim_wait': W('kuribo', 'kuribo', yaw=-35)},   # (damage: NSMBU's flat Goomba)
        'WU_Enemy_packun': {'dokan_attack': M3('pakkun', 'pakkun', 'attack', yaw=-30)},
        'WU_Enemy_packunfire': {
            'downfire1': M3('pakkun', 'pakkun', 'fire', yaw=-60, a=.36, b=.40), 'downfire2': M3('pakkun', 'pakkun', 'fire', yaw=-60, a=.58, b=.70),
            'upfire1': M3('pakkun', 'pakkun', 'fire', yaw=-60, a=.28, b=.32), 'upfire2': M3('pakkun', 'pakkun', 'fire', yaw=-60, a=.47, b=.52),
            'JumpOutSign': M3('pakkun', 'pakkun', 'fire', yaw=-60, frame=78)},
        'WU_Enemy_nokonokoA': {**noko(), 'Yrot_nokonokoA_shell': M3('shell_green_b', yaw=-35, spin=360)},
        'WU_Enemy_nokonokoB': {**noko(color='g2r'), 'Yrot_nokonokoA_shell': M3('noko_shell_red', yaw=-35, spin=360)},
        'WU_Enemy_bros': {
            'walk': M3('hammer_bros', **walk0), 'throw': M3('hammer_bros', fn=_bros_throw), 'throw_held': M3('hammer_bros', fn=_bros_throw),
            **{g: M3('hammer_bros', frame=f, **walk0) for g, f in (('jump_st', 0), ('jump_md', 6), ('jump_ed', 0), ('parawait', 0), ('dead', 6))},
            'bros_hammer': M3('I_hanmmer', yaw=0)},
        'WU_Enemy_bros_mega': {
            'walk': W('himan', 'himan'), 'parawait': M3('himan', 'himan', 'wait'), 'throw_L': M3('himan', 'himan', 'walk_throw'),
            'throw_L_held': M3('himan', 'himan', 'walk_throw'), 'jump_st': M3('himan', 'himan', 'jump_start', b=.9),
            'jump_attack': M3('himan', 'himan', 'jump_start', frame=13), 'jump_attack_ed': M3('himan', 'himan', 'jump_end', b=.5),
            'jump_attack_stop': M3('himan', 'himan', 'jump_start', frame=13), 'jump_ed': M3('himan', 'himan', 'jump_end')},
        'WU_Enemy_togezo': {'walk': W('togezo', 'togezo'), 'fly': W('togezo', 'togezo'),
                            'togezo_shell2': M3('togezo_shell', yaw=-35, spin=360), 'Yrot_togezo_shell': M3('togezo_shell', yaw=-35, spin=360)},
        'WU_Enemy_met': {**met('met_body'), 'met_shell_model2': M3('met_shell', yaw=-35, spin=360), 'Yrot_met_shell': M3('met_shell', yaw=-35, spin=360)},
        'WU_Enemy_togemetA': met('toge_met_body'), 'WU_Enemy_togemetB': met('toge_met_body', color='r2b'),
        'WU_Enemy_killer': {'search': M3('killer', yaw=-90), 'SK_search': M3('killer', yaw=-90, color='red')},
        'WU_Enemy_killermagnum': {'killer_mag': M3('mag_killer', yaw=-90), 'killer_mag_surch': M3('mag_killer', yaw=-90, color='red')},
        'WU_Enemy_karon': {
            'walk': M3('karon_body', 'karon', 'karon_walk'), 'flyA': M3('karon_body', 'karon', 'karon_walk'),
            'big_stop': M3('karon_body', 'karon', 'karon_walk', frame=0),
            'down': M3('karon_body', 'karon', 'karon_down', attach=_karon_head), 'revive': M3('karon_body', 'karon', 'karon_revive', attach=_karon_head),
            'bone': M3('bone0', yaw=0, roll=-50), 'karon_partsA': M3('karon_head', yaw=-70)},
        'WU_Enemy_bombhei': {'walk': W('bombhei', 'bombhei'), 'stop': M3('bombhei', 'bombhei', 'stop', frame=0), 'fly': M3('bombhei', 'bombhei', 'stop', frame=0)},
        'WU_Enemy_gesso': {'edited_te_pata': M3('gesso', 'gesso', 'swim2', yaw=0)},
        'WU_Enemy_gessomini': {'gesso_mini': M3('gesso', 'gesso', 'swim2', yaw=0, frame=0)},
        'WU_Enemy_jugem': {'wait': M3('jugem_body', 'jugem', 'jugem_wait', yaw=-30), 'throw': M3('jugem_body', 'jugem', 'jugem_throw', yaw=-30),
                           'throwR': M3('jugem_body', 'jugem', 'jugem_throw', yaw=-30), 'dead': M3('jugem_body', 'jugem', 'down', yaw=-30)},
        'WU_Enemy_jugem_cloud': {'cloud': M3('jugem_cloud', yaw=-15)},
        'WU_Enemy_paipo': {'Wait': M3('paipo', yaw=0, spin=360)},
        'WU_Enemy_wanwan': {'wait': M3('wanwan', 'wanwan', 'wait'), 'wanwan_chainB': M3('wanwan_chain', yaw=0)},
        'WU_Enemy_pukupukuB': {'swim': M3('pukupuku', 'pukupuku', 'swim', yaw=-65)},
        'WU_Enemy_pukupukuA': {'swim': M3('pukupuku', 'pukupuku', 'swim', yaw=-65, color='r2g')},
        'WU_Enemy_hanachan': {
            'walk_normal_head': M3('head', 'hanachan', 'walk', yaw=-65, swap={'ikari_mark.3': 'ikari_mark.1'}),
            'walk_normal_body': M3('body01', 'hanachan_b1', 'walk', yaw=-65),
            'walk_angly_head': M3('head', 'hanachan', 'walk', yaw=-65, swap={'face.1': 'face.3'}),
            'walk_angly_body': M3('body01', 'hanachan_b1', 'walk', yaw=-65, swap={'bill.1': 'bill.2', 'moyou.1': 'moyou.2'})},
        'WU_Enemy_dossun': {f'dossun_{g}_edited': M3('dossun', yaw=0, swap={'dosune.1': 'dosune.%d' % k}) for g, k in (('close', 1), ('look', 2), ('open', 3))},
        'WU_Enemy_dossun_side': {f'dossun_{g}_edited': M3('dossun', yaw=-20, swap={'dosune.1': 'dosune.%d' % k}) for g, k in (('close', 1), ('look', 2), ('open', 3))},
        'WU_Enemy_choropoo': {'walk': M3('choropu', 'choropu', 'wait', yaw=-60), 'parawait': M3('choropu', 'choropu', 'wait', yaw=-60),
                              'in_dokan': M3('choropu', 'choropu', 'wait', yaw=-60, frame=0), 'go_out_st': M3('choropu', 'choropu', 'throw', yaw=0, a=.7, b=.95)},
        'WU_Enemy_gabon': {'wait': M3('gabon', 'gabon', 'wait', yaw=-55), 'parawait': M3('gabon', 'gabon', 'wait', yaw=-55),
                           **{g: M3('gabon', yaw=-55, fn=_seq('gabon', (.34, 'throw1', 0, 24), (.68, 'throw_wait', 0, 19), (1.0, 'throw2', 0, 19))) for g in ('throw', 'throw_held')}},
        'WU_Enemy_gabonball': {'ball_model': M3('iron_ball', yaw=0)}, 'WU_Enemy_gabonballsnow': {'ball_model': M3('I_yukidama', yaw=0)},
        'WU_Enemy_sambo': {'sanbo_body_model': M3('sanbo_body', yaw=-20), 'sanbo_head_model': M3('sanbo_head', yaw=-20)},
        'WU_Enemy_teresa': {'edited_wait': S2([BOO(k) for k in range(3)], lambda x: (0, 1, 2, 1)[int(x * 12) % 4]), 'shay_teresaB': S2([BOO(3)])},
        'WU_Item_kinoko': {'out2': S2([MUSH(0)])}, 'WU_Item_kinoko1up': {'out2': S2([MUSH(1)])},
        'WU_Item_flower': {'out2': S2([ITEM(20, 1)]), 'wait': S2([ITEM(20, 1)])}, 'WU_Item_star': {'wait2': S2([ITEM(16, 1)])},
        'WU_Object_coinrotate': {g: S2([COIN(k) for k in range(4)], lambda x: min(3, int(x * 4 + 1e-6))) for g in ('wait', 'fast')},
        'WU_Object_pswitch': {'wait': S2([PSW(1)]), 'down_switch_hatena': S2([PSW(k) for k in (1, 2, 3)], lambda x: 0 if x < .3 else 1 if x < .6 else 2)},
    }
    return hs


# ---------------------------------------------------------------- conversion
TIGHT = {'WU_Item_kinoko1up': 48, 'WU_Enemy_killermagnum': 48, 'WU_Enemy_wanwan': 18}
WIDE = ('WU_Enemy_packun',)


def convert(name, groups_src, pack):
    raw = zstandard.ZstdDecompressor().decompress(pack[f'Model/{name}.Nin_NX_NVN.zs'], max_output_size=1 << 28)
    files = sarc(raw); fres = bytearray(files['output.bfres'])
    bo = fres.find(b'BNTX'); bs = struct.unpack_from('<I', fres, bo + 0x1C)[0]
    b = bytearray(fres[bo:bo + bs])
    infos = [bntx_any.info(b, i) for i in range(struct.unpack_from('<I', b, 0x24)[0])]
    groups = {}
    for i, t in enumerate(infos):
        mm = re.match(r'(.+)_(Alb|Nrm|Spm)\.(\d+)$', t['name']) or (re.match(r'(fast|wait)()\.(\d+)$', t['name']) if 'coinrotate' in name else None)
        if mm:
            groups.setdefault(mm.group(1), {}).setdefault(int(mm.group(3)), {})[mm.group(2) or 'Alb'] = i
    sheets, ref = [], None
    for g, src in groups_src.items():
        if g not in groups:
            print('  no group', g, 'in', name, list(groups)); continue
        frames = groups[g]; keys = sorted(k for k in frames if 'Alb' in frames[k])
        span = keys[-1] + (keys[1] - keys[0] if len(keys) > 1 else 1)
        W, H = infos[frames[keys[0]]['Alb']]['w'], infos[frames[keys[0]]['Alb']]['h']
        boxes, orig = [], []
        for k in keys:
            im, _ = bntx_any.decode(bytes(b), frames[k]['Alb'])
            orig.append(Image.fromarray(np.asarray(im).astype(np.uint8)))
            bx = ew.bbox(im[..., 3] / 255)
            if bx:
                fw, fh = im.shape[1] / W, im.shape[0] / H
                boxes.append((bx[0] / fw, (bx[1] + 1) / fw, bx[2] / fh, (bx[3] + 1) / fh))
        ux0, ux1 = min(x[0] for x in boxes), max(x[1] for x in boxes)
        uy0, uy1 = min(x[2] for x in boxes), max(x[3] for x in boxes)
        B = [src.bounds(k / span) for k in keys]
        mx0, mx1, my0, my1 = min(x[0] for x in B), max(x[1] for x in B), min(x[2] for x in B), max(x[3] for x in B)
        fit = min((uy1 - uy0) / (my1 - my0), (ux1 - ux0) / (mx1 - mx0))
        if name in WIDE:   # (sways more than NSMBU's: its height counts, as wide as the canvas allows)
            fit = min((uy1 - 1) / (my1 - my0), (W - 2) / (mx1 - mx0))
        key = src.m.nodes if isinstance(src, M3) else None
        if ref and key == ref[0] and isinstance(src, M3):   # (same model: the walk's size, unless it leaves the canvas)
            scale = min(ref[1], (uy1 - 1) / (my1 - my0), (W - 2) / (mx1 - mx0))
        else:
            scale = fit
            if ref is None:
                ref = (key, scale)
        cx = (mx0 + mx1) / 2 - ((ux0 + ux1) / 2 - W / 2) / scale
        half = (mx1 - mx0) * scale / 2; mid = min(max((ux0 + ux1) / 2, half + 1), W - half - 1)
        cx = (mx0 + mx1) / 2 - (mid - W / 2) / scale
        cy = my0 + (uy1 - H / 2) / scale
        row = []
        for k in keys:
            ti = infos[frames[k]['Alb']]; Wk, Hk = ti['w'], ti['h']
            rgba, nrm = src.draw(k / span, Wk * SS, Hk * SS, (cx, cy), scale * Wk / W * SS)
            alb, nv = ew.down(rgba, nrm, Wk, Hk)
            al8 = (np.clip(alb, 0, 1) * 255 + .5).astype(np.uint8)
            if name in TIGHT:   # (no room in the pack's slot: fewer colours, same drawing)
                q = Image.fromarray(al8[..., :3]).quantize(TIGHT[name], dither=0).convert('RGB')
                al8 = np.dstack([np.asarray(q) * (al8[..., 3:] > 0), al8[..., 3]])
            bntx_any.encode_into(b, frames[k]['Alb'], al8)
            if 'Nrm' in frames[k]:
                tn = infos[frames[k]['Nrm']]
                nh = np.asarray(Image.fromarray((nv * 127 + 128).clip(0, 255).astype(np.uint8)).resize((tn['w'], tn['h']), Image.BILINEAR)).astype(np.int16) - 128
                rg = np.zeros((tn['h'], tn['w'], 4), np.uint8)
                rg[..., 0] = nh[..., 0].astype(np.int8).view(np.uint8); rg[..., 1] = nh[..., 1].astype(np.int8).view(np.uint8)
                bntx_any.encode_into(b, frames[k]['Nrm'], rg)
            if 'Spm' in frames[k]:   # (NSMBU's highlight map has its own silhouette: one plain value)
                sp, _ = bntx_any.decode(bytes(b), frames[k]['Spm']); sp = np.asarray(sp).copy(); sp[:] = sp[0, 0]
                bntx_any.encode_into(b, frames[k]['Spm'], sp.astype(np.uint8))
            row.append(Image.fromarray(al8))
        sheets.append((g, orig, row))
    fres[bo:bo + bs] = b
    files['output.bfres'] = bytes(fres)
    return sarc_rebuild(raw, files), sheets


def sheet(name, sheets, cols=8):
    """NSMBU's frames above, ours below."""
    rows = []
    for g, orig, row in sheets:
        st = max(1, -(-len(row) // cols))
        for r in (orig[::st][:cols], row[::st][:cols]):
            w = sum(i.width + 4 for i in r); im = Image.new('RGBA', (w, max(i.height for i in r) + 2), (110, 140, 190, 255)); x = 0
            for i in r:
                im.alpha_composite(i, (x, 0)); x += i.width + 4
            rows.append(im)
    S = Image.new('RGB', (max(r.width for r in rows), sum(r.height for r in rows)), (110, 140, 190)); y = 0
    for r in rows:
        S.paste(r.convert('RGB'), (0, y)); y += r.height
    os.makedirs(SHEETS, exist_ok=True); S.save(SHEETS + name + '.png')


def main(only):
    orig = open(ew.GAME + 'Pack/WU_Model.pack', 'rb').read(); pack = sarc(orig)
    new = {}
    for name, src in hosts().items():
        if only and name not in only:
            continue
        r, sh = convert(name, src, pack); new[f'Model/{name}.Nin_NX_NVN.zs'] = r; sheet(name, sh)
        print(name, 'ok', len(sh), flush=True)
    if only:
        return
    pk, ok, bad = pack_inplace.build(orig, new)
    print('fit', len(ok), 'too big', bad)
    os.makedirs(OUT + 'fuentes', exist_ok=True)
    open('/home/claude/ds3/WU_Model_ds.pack', 'wb').write(pk)
    recs = texpatch.records(orig, pk); texpatch.write(OUT + 'fuentes/modelos_ds.bin', recs)
    print('modelos_ds.bin', len(recs), 'records', os.path.getsize(OUT + 'fuentes/modelos_ds.bin'))


if __name__ == '__main__':
    main(sys.argv[1:])
