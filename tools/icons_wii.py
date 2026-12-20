"""NSMB Wii palette icons for the NSMBU style's parts: each icon of WU_Lyt_PaletteSceneSet_F_RGBA8 (StaticModel.pack,
loaded once at boot) is drawn again from the player's own NSMB Wii model, fitted to the box the NSMBU icon fills.
Badge icons ("Uni": the small mushroom of a part that comes out as a mushroom for small Mario) keep NSMBU's badge.

Output: texture patches (see texpatch.py) the estilos mod writes over the icons in the game's memory when NSMB Wii
is chosen, and back when NSMBU is."""
import sys, struct
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import zstandard, bntx_any, sprite_render as sr
import enemy_wii as ew
from sarc import sarc
from scipy import ndimage

STATIC = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/SMM2Recomp-windows-x86_64/extracted/romfs/Pack/StaticModel.pack'

# icon -> (Wii arc, model or None (the arc's first), animation or None, frame (0..1 of it), yaw, texture swaps)
I = lambda arc, model=None, anim=None, f=0.0, yaw=-30, swap=None: (arc, model, anim, f, yaw, swap or {})
ICONS = {
    'P_Kuribo_00': I('kuribo', 'kuribo', 'walk', 0.0, -35),
    'P_Nokonoko_00': I('nokonokoA', 'nokonokoA', 'walkA', 0.25, -35),
    'P_Nokonoko_01': I('nokonokoA', 'nokonokoA', 'walkA', 0.25, -35,
                       {'nokonoko.1': 'nokonoko.2', 'nokonoko_shell.1': 'nokonoko_shell.2'}),
    'P_Togezo_00': I('togezo', 'togezo', 'walk', 0.25, -35),
    'P_Met_00': I('met', 'met', 'walk', 0.25, -35),
    'P_TogeMet_00': I('met_toge', 'met_toge', 'walk', 0.25, -35),
    'P_Teresa_00': I('teresa', 'teresaA', 'wait', 0.0, -20),
    'P_Karon_00': I('karon', 'karon', 'walk', 0.25, -35),
    'P_Bombhei_00': I('bombhei', 'bombhei', 'walk', 0.25, -35),
    'P_Gesso_00': I('gesso', 'gesso', 'swim2', 0.0, 0),
    'P_Jugem_00': I('jugem', 'jugem', 'wait', 0.0, -30),
    'P_Bros_00': I('bros', 'bros', 'walk', 0.25, -35),
    'P_Wanwan_00': I('wanwan', 'wanwan', 'wait', 0.0, -35),
    'P_FishBone_00': I('fishbone', 'fishbone', 'swim', 0.0, -60),
    'P_ChoroPoo_00': I('choropoo', 'choropoo', 'walk', 0.25, -30),
    'P_Kameck_00': I('kameck', 'kameck', 'wait', 0.0, -30),
    'P_Pukupuku_00': I('pukupuku', 'pukupuku', 'swim', 0.0, -60, {'pukupuku.0': 'pukupuku.1'}),  # (green)
    'P_Pukupuku_01': I('pukupuku', 'pukupuku', 'swim', 0.0, -60),
    'P_Pakkun_00': I('pakkun', 'pakkun', 'dokan_attack', 0.0, -30),
    'P_Dossun_00': I('dossun', 'dossun', None, 0.0, 0),
    'P_SuperKinoko_00': I('I_kinoko', 'I_kinoko', 'wait2', 0.0, 0),
    'P_1upKinoko_00': I('I_kinoko', 'I_kinoko', 'wait2', 0.0, 0, {'I_kinoko.0': 'I_kinoko.1'}),
    'P_FireFlower_00': I('I_fireflower', 'I_fireflower', 'wait2', 0.0, 0),
    'P_FireFlowerUni_00': I('I_fireflower', 'I_fireflower', 'wait2', 0.0, 0),
    'P_SuperStar_00': I('I_star', 'I_star', 'wait2', 0.0, 0),
    'P_PropellerKinoko_00': I('I_propeller', 'I_propeller_model', 'wait2', 0.0, 0),
    'P_PropellerKinokoUni_00': I('I_propeller', 'I_propeller_model', 'wait2', 0.0, 0),
    # (no Super Acorn in NSMB Wii: its part is the Penguin Suit)
    'P_SuperDonguri_00': I('I_penguin', 'I_penguin', 'wait2', 0.0, 0),
    'P_SuperDonguriUni_00': I('I_penguin', 'I_penguin', 'wait2', 0.0, 0),
}
BADGE_OF = {'P_FireFlowerUni_00': 'P_FireFlower_00', 'P_PropellerKinokoUni_00': 'P_PropellerKinoko_00',
            'P_SuperDonguriUni_00': 'P_SuperDonguri_00'}


def palette_bntx():
    f = sarc(open(STATIC, 'rb').read())
    raw = zstandard.ZstdDecompressor().decompress(f['Model/WU_Lyt_PaletteSceneSet_F_RGBA8.Nin_NX_NVN.zs'],
                                                  max_output_size=1 << 28)
    b = sarc(raw)['output.bfres']
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]
    return bytes(b[bo:bo + bs])


def render_icon(spec, box, W=128, H=128):
    arc, model, anim, f, yaw, swap = spec
    models, tex, anims = ew.load_wii(arc)
    for a, b in swap.items():
        tex[a] = tex[b]
    m = models[model] if model else list(models.values())[0]
    an = anims.get(anim) if anim else None
    fr = f * an.frames if an else 0
    loc = an.local(m, fr) if an else None
    view = sr.rot_y(yaw)
    P = np.concatenate([x[1].reshape(-1, 3) for x in m.mesh(m.pose(loc)) if len(x[1])]) @ view.T
    mx0, mx1, my0, my1 = P[:, 0].min(), P[:, 0].max(), P[:, 1].min(), P[:, 1].max()
    ux0, ux1, uy0, uy1 = box
    scale = min((uy1 - uy0 + 1) / (my1 - my0), (ux1 - ux0 + 1) / (mx1 - mx0))
    cx = (mx0 + mx1) / 2 - ((ux0 + ux1 + 1) / 2 - W / 2) / scale
    cy = my0 - (H / 2 - (uy1 + 1)) / scale
    rgba, nrm = ew.render_frame(m, tex, an, fr, view, W, H, view.T @ np.array([cx, cy, 0.0]), scale)
    alb, _ = ew.down(rgba, nrm, W, H)
    return (np.clip(alb, 0, 1) * 255 + .5).astype(np.uint8)


def extra_icons():
    """Blocks and ground: from the Wii tiles the ground converter uses (auto_wii), with its rounded block look."""
    import auto_wii as aw
    cts = aw.tileset('Pa0_jyotyu')
    blk = lambda c, r: aw.block_look(aw.up32(cts.crop((c * 32, r * 32, c * 32 + 32, r * 32 + 32))))
    out = {'P_RengaBlock_00': blk(16, 1), 'P_HatenaBlock_00': blk(17, 1), 'P_HardBlock_00': blk(19, 1)}
    roles = aw.wii_roles(aw.THEMES['plain'][0])
    g = Image.new('RGBA', (128, 128), (0, 0, 0, 0))
    for x in (0, 1):
        for y, f in ((0, dict(T=True, B=False, L=False, R=False)), (1, dict(T=False, B=False, L=False, R=False))):
            g.paste(aw.up_ctx(aw.cell24(roles, f, x), roles, f, x), (x * 64, y * 64))
    out['P_Ground_00'] = g
    return out


def fit(im, box, W=128, H=128):
    ux0, ux1, uy0, uy1 = box
    w, h = ux1 - ux0 + 1, uy1 - uy0 + 1
    c = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    c.alpha_composite(im.convert('RGBA').resize((w, h), Image.LANCZOS), (ux0, uy0))
    return np.asarray(c)


def build():
    """-> (original bntx, patched bntx, {icon: image})"""
    b = palette_bntx()
    nb = bytearray(b)
    n = struct.unpack_from('<I', b, 0x24)[0]
    idx = {bntx_any.info(b, i)['name'][7:]: i for i in range(n)}
    orig = {k: bntx_any.decode(b, i)[0] for k, i in idx.items()}
    out = {}
    for name, spec in ICONS.items():
        if name not in idx:
            print('no icon', name); continue
        o = orig[name]
        box = ew.bbox(o[..., 3] / 255)
        try:
            im = render_icon(spec, box)
        except Exception as e:
            print(name, 'ERR', repr(e)); continue
        if name in BADGE_OF:  # (the badge: where the badge icon differs from the plain one, bottom right)
            p = orig[BADGE_OF[name]].astype(int)
            d = np.abs(o.astype(int) - p).sum(-1) > 60
            d[:, :64] = False; d[:56] = False
            mk = ndimage.binary_fill_holes(ndimage.binary_closing(d, iterations=2))
            im = im.copy(); im[mk] = o[mk]
        bntx_any.encode_into(nb, idx[name], im)
        out[name] = im
    for name, im in extra_icons().items():
        if name in idx:
            o = orig[name]
            r = fit(im, ew.bbox(o[..., 3] / 255))
            bntx_any.encode_into(nb, idx[name], r)
            out[name] = r
    return b, bytes(nb), out


if __name__ == '__main__':
    b, nb, out = build()
    W = Image.new('RGBA', (128 * 8, 128 * ((len(out) + 7) // 8)), (90, 90, 90, 255))
    for i, (k, im) in enumerate(out.items()):
        W.alpha_composite(Image.fromarray(im), (128 * (i % 8), 128 * (i // 8)))
    W.save('/tmp/icons_wii.png')
    open('/tmp/palette_orig.bntx', 'wb').write(b); open('/tmp/palette_wii.bntx', 'wb').write(nb)
    print(len(out))
