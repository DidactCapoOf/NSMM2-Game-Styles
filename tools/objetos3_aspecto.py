"""Ice Flower and Mini Mushroom looks for the NSMB Wii style (objects of ring slots 11 and 12): whole model files put in
two WU_Model.pack entries no placeable part uses: WU_Object_kinopio (MapObjChaseKinopio, story mode) <- the flower's
file with the Wii Ice Flower, WU_Object_stone (EditQuestMaterialStone, story mode) <- the mushroom's file with the Wii
Mini Mushroom. Same raw size and at most the same compressed size as the entries they replace.
usage: objetos3_aspecto.py base_pack ice_flower.zs outdir"""
import struct, sys
sys.path.insert(0, '/home/claude/tools')
import zstandard, numpy as np
from PIL import Image
import enemy_wii as EW, pack_inplace as PI

MINI = 0.62  # (the Wii draws the Mini Mushroom clearly smaller than the Super Mushroom; by eye, not from data)
un = lambda d: zstandard.ZstdDecompressor().decompressobj().decompress(d)


def fit(raw, size, slot):
    assert raw[:4] == b'SARC' and len(raw) <= size, (len(raw), size)
    r = bytearray(raw) + bytes(size - len(raw))
    struct.pack_into('<I', r, 8, size)  # (the SARC's own size field)
    for lv in (22, 19, 21, 20):
        z = zstandard.ZstdCompressor(level=lv).compress(bytes(r))
        if len(z) <= slot - 8 or len(z) == slot:
            return z
    raise SystemExit(f'does not fit: {len(z)} > {slot}')


if __name__ == '__main__':
    base, flower, out = sys.argv[1:4]
    p = open(base, 'rb').read(); e = PI.entries(p)
    old_down, old_bbox = EW.down, EW.bbox
    EW.TEXSWAP['WU_Item_kinoko'] = {'I_kinoko.0': 'I_kinoko.2', 'I_kinoko.1': 'I_kinoko.2'}

    def small(alpha, th=0.5):  # (the box the picture must fill: smaller, same feet line and centre)
        b = old_bbox(alpha, th)
        if b is None: return b
        x0, x1, y0, y1 = b; w, h = (x1 - x0) * MINI, (y1 - y0) * MINI; c = (x0 + x1) / 2
        return c - w / 2, c + w / 2, y1 - h, y1
    EW.bbox = small
    mini, sheets = EW.convert('WU_Item_kinoko')
    for n, z in (('WU_Object_kinopio', open(flower, 'rb').read()), ('WU_Object_stone', mini)):
        a, b = e[f'Model/{n}.Nin_NX_NVN.zs']
        r = fit(un(z), len(un(p[a:b])), b - a)
        open(f'{out}/{n}.Nin_NX_NVN.zs', 'wb').write(r); print(n, len(r), 'of', b - a)
    for g, row in sheets:
        W = Image.new('RGBA', (sum(i.width for i in row[:8]), row[0].height), (90, 120, 160, 255)); x = 0
        for i in row[:8]: W.alpha_composite(i, (x, 0)); x += i.width
        W.save(f'/home/claude/notas/mini_seta_{g}.png'); print(g, len(row))
