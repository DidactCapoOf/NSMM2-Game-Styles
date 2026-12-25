"""Enemigos 4: the Broozer's frames on WU_Enemy_poo at the Wii's speed. In v9/v10 one step cycle of the Wii was stretched
over the whole NSMBU sequence (44 frames of walk over 76, 24 of run over 87): with enemigos.dll he really walks and
runs, so the sequences now hold whole cycles at about the Wii's rate and loop without a jump.
Usage: enemigos4_aspecto.py <pack v10> <out dir>   -> <out>/entradas/WW_Enemy_poo... + a render in notas/."""
import sys, os
sys.path.insert(0, '/home/claude/tools')
import mdl0
import enemy_wii as EW, enemigos_nuevos as EN
import pack_inplace as PI, zstandard
from PIL import Image
E = EW.E
_local = mdl0.Chr0.local
def local(self, model, f):  # (more than one cycle: the animation goes round)
    return _local(self, model, f % self.frames if f >= self.frames else f)
mdl0.Chr0.local = local
arc, yaw, amap = EN.HOSTS['WU_Enemy_poo']
amap = dict(amap)
amap['throw_2'] = E('crasher', 'walk', 88)       # "wait": what BcFall plays, 76 frames -> 2 cycles
amap['poo_half'] = E('crasher', 'walk', 88)
amap['throw_4_left_hand'] = E('crasher', 'run', 96)  # "throw": played while he chases, 87 frames -> 4 cycles
amap['throw_held'] = E('crasher', 'run', 96)
EW.ENEMIES['WU_Enemy_poo'] = (arc, yaw, amap)
pack, out = sys.argv[1], sys.argv[2]
data, sheets = EW.convert('WU_Enemy_poo')
os.makedirs(out + '/entradas', exist_ok=True)
open(out + '/entradas/WW_Enemy_poo.Nin_NX_NVN.zs', 'wb').write(data)
P = open(pack, 'rb').read()
raw = zstandard.ZstdDecompressor().decompress(data, max_output_size=1 << 28)
new, ok, bad = PI.build(P, {'Model/WU_Enemy_poo.Nin_NX_NVN.zs': raw})
print('fits in its slot of the pack:', ok, 'does not:', bad, 'same size:', len(new) == len(P))
rows = [(g, r) for g, r in sheets if g in ('throw_2', 'throw_4_left_hand')]
w = max(sum(im.width for im in r[:12]) for g, r in rows); h = sum(r[0].height for g, r in rows)
s = Image.new('RGBA', (w, h), (80, 110, 160, 255)); y = 0
for g, r in rows:
    x = 0
    for im in r[:12]: s.alpha_composite(im.convert('RGBA'), (x, y)); x += im.width
    y += r[0].height
s.save('/home/claude/notas/enemigo4_broozer.png')
