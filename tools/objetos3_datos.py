"""objetos3.bin: textures the code mods write over the game's memory. Format: b'OBJ3', u32 n, then n entries of
char res[32] (resource name without the style prefix), char tex[32], u32 size, u32 pad, original[size] (all zero bytes =
not checked), new[size].
Ice Mario: player_body.1 / player_head.1 (Fire Mario) of Player_MarioMdl <- the Wii's player_body.2 / player_head.2.
Ring icons: P_MegaBros_00 <- Ice Flower, P_parachute_00 <- Mini Mushroom (only while the parts ring is open)."""
import struct, sys
sys.path.insert(0, '/home/claude/tools'); sys.path.insert(0, '/home/claude/work_obj3')
import numpy as np
from PIL import Image
import bntx_any, icons_wii as IW, enemy_wii as EW, bfres_nx, ls
from sarc import sarc

OUT = '/mnt/user-data/outputs/subir/objetos3/'
H = '/mnt/user-data/outputs/subir/hielo/'
ents = []


def tex_bytes(b, i, new):
    """-> (original bytes, new bytes) of texture i: the whole image data"""
    t = bntx_any.info(b, i); sz = struct.unpack_from('<I', b, t['info'] + 0x50)[0]
    assert struct.unpack_from('<H', b, t['info'] + 0x16)[0] == 1, 'mips'
    nb = bytearray(b); bntx_any.encode_into(nb, i, new)
    a = t['mip']
    assert bytes(nb[:a]) == bytes(b[:a]) and bytes(nb[a + sz:]) == bytes(b[a + sz:])
    return bytes(b[a:a + sz]), bytes(nb[a:a + sz])


def names(b): return {bntx_any.info(b, i)['name']: i for i in range(struct.unpack_from('<I', b, 0x24)[0])}


f = sarc(ls.raw('Model/WU_Player_MarioMdl.Nin_NX_NVN.zs'))['output.bfres']
bf = bfres_nx.Bfres(f); bx = f[bf.q(bf.q(0xb8)):]; N = names(bx)
prev = []
for part in ('body', 'head'):
    im = np.asarray(Image.open(H + f'wii_player_{part}.2.png').convert('RGBA'))
    i = N[f'player_{part}.1']; print(part, im.shape)
    o, n = tex_bytes(bx, i, im); ents.append(('Player_MarioMdl', f'player_{part}.1', o, n))
    nb = bytearray(bx); bntx_any.encode_into(nb, i, im)
    prev += [Image.fromarray(bntx_any.decode(bytes(bx), i)[0]), Image.fromarray(bntx_any.decode(bytes(nb), i)[0])]
b = IW.palette_bntx(); N = names(b)
box = {k: EW.bbox(bntx_any.decode(b, N['WU_Lyt_' + k])[0][..., 3] / 255) for k in ('P_FireFlower_00', 'P_SuperKinoko_00')}
ice = IW.render_icon(IW.I('I_iceflower', 'I_iceflower', 'wait2', 0.0, 0), box['P_FireFlower_00'])
x0, x1, y0, y1 = box['P_SuperKinoko_00']; w, h = (x1 - x0) * .68, (y1 - y0) * .68; cx = (x0 + x1) / 2
mini = IW.render_icon(IW.I('I_kinoko', 'I_kinoko', None, 0.0, 0, {'I_kinoko.0': 'I_kinoko.2', 'I_kinoko.1': 'I_kinoko.2'}),
                      (int(cx - w / 2), int(cx + w / 2), int((y0 + y1) / 2 - h / 2), int((y0 + y1) / 2 + h / 2)))
for host, im in (('P_MegaBros_00', ice), ('P_parachute_00', mini)):
    i = N['WU_Lyt_' + host]; t = bntx_any.info(b, i); print(host, hex(t['fmt']), t['w'], t['h'])
    im = np.asarray(im)
    o, n = tex_bytes(b, i, im); ents.append(('icon', 'WU_Lyt_' + host, o, n))
    prev += [Image.fromarray(bntx_any.decode(b, i)[0]), Image.fromarray(im)]
out = b'OBJ3' + struct.pack('<I', len(ents))
for r, t, o, n in ents:
    out += r.encode().ljust(32, b'\0') + t.encode().ljust(32, b'\0') + struct.pack('<II', len(o), 0) + o + n
open(OUT + 'objetos3.bin', 'wb').write(out); print(len(out))
W = Image.new('RGBA', (128 * len(prev), 128), (90, 90, 110, 255))
for k, im in enumerate(prev): W.alpha_composite(im, (128 * k, 0))
W.save('/home/claude/notas/objetos3_texturas.png')
