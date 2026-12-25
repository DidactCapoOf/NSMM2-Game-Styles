"""(2026-12-24) The NSMB Wii style's backgrounds without NSMBU's fog. The fog of each distant view is not in the
DV model: it is the theme's environment, romfs/Env/Cmn_DV.szs (Yaz0 > SARC > Cmn_DV.genvb, itself a SARC of AAMP
files). baseset/dv_<theme>.baglenv (the env set 'DV_<theme>', NSMBU's; the 3D World style uses set3w/) has two
fogs: FogZ (by distance: water 80% deep blue from 5000 on, the DV is drawn 5900..13700) and FogY (by height: the
desert's orange haze, the materials have enable_fog_y = 1, even the unfogged sky). Each fog's Color alpha is its
strength (NSMBU's own dv_plain FogY and dv_plain_d use alpha 0 for 'no fog'), so here those alphas go to 0, in
place (the floats of the colour are not shared with other parameters: checked), and the file is compressed again
no bigger than the original and padded with zeros to its size (a Yaz0 reader stops at the size in its header).

python3 env_nofog.py [orig Cmn_DV.szs] -> /tmp/WW_Cmn_DV.szs
"""
import struct, sys
sys.path.insert(0, '/home/claude/tools')
from sarc import sarc
from yaz0 import yaz0, yaz0_compress
import aamp

ORIG = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/SMM2Recomp-windows-x86_64/extracted/romfs/Env/Cmn_DV.szs'
NOFOG = {'baseset/dv_desert.baglenv': ('FogY', 'FogZ'),
         'baseset/dv_water.baglenv': ('FogY', 'FogZ'),
         'baseset/dv_woods.baglenv': ('FogY', 'FogZ'),
         'baseset/dv_snow.baglenv': ('FogY', 'FogZ')}   # (2026-12-25: the Wii snow picture now on a fogged, lit host)
# (2026-12-24 afternoon) The forest's backdrop material (mt_background, like every material of WU_DV_woods) is lit
# (enable_diffuse 1) and its normal faces the camera, (0,0,1), away from both directional lights of dv_woods (they
# point towards +z): only the hemisphere light reached it, dark blue (0,.16,.38) x 0.5, so the Wii forest came out
# dark teal in the game. Here: both directional lights at intensity 0 and the hemisphere white on both sides at 1.0,
# so the picture is lit evenly, whatever its normal, and shows its own colours.
FLAT_LIGHT = {'baseset/dv_woods.baglenv', 'baseset/dv_snow.baglenv'}


def build(orig_szs):
    outer = bytearray(yaz0(orig_szs))
    genvb = sarc(bytes(outer))['Cmn_DV.genvb']
    gpos = bytes(outer).find(genvb); assert gpos > 0 and bytes(outer).find(genvb, gpos + 1) < 0
    inner = sarc(genvb)
    log = []
    for fn, fogs in NOFOG.items():
        f = inner[fn]
        fpos = genvb.find(f); assert fpos > 0 and genvb.find(f, fpos + 1) < 0
        P = aamp.parse(f)
        users = {}
        for e in P:
            if e[0] == 'P': users.setdefault(e[5], []).append(e)
        cur, objs = None, {}
        for e in P:
            if e[0] == 'O': cur = e[2]
            elif e[0] == 'P' and cur and cur.startswith('Fog'): objs.setdefault(cur, {})[e[2]] = e
        for o, p in objs.items():
            kind = p['0x5e237e06'][4]
            if kind not in fogs: continue
            col = p['Color']; da = col[5]
            old = struct.unpack_from('<f', f, da + 12)[0]
            if len(users[da]) == 1:
                struct.pack_into('<f', outer, gpos + fpos + da + 12, 0.0)
            else:  # (a colour shared with other parameters: this one is pointed at 16 zero bytes of the data instead)
                pa = col[6]
                def ok(a):
                    v = struct.unpack_from('<4f', f, a)
                    return v[3] == 0.0 and all(0.0 <= x <= 1.0 for x in v[:3])
                z = next(a for a in range(pa + 8, len(f) - 15, 4) if ok(a))
                log.append(f'  (shared: pointed at the data {struct.unpack_from("<4f", f, z)})')
                w = struct.unpack_from('<I', f, pa + 4)[0]
                struct.pack_into('<I', outer, gpos + fpos + pa + 4, (w & 0xff000000) | ((z - pa) // 4))
            log.append(f'{fn} {kind}: colour {tuple(round(x, 2) for x in col[4][:3])} alpha {old:.2f} -> 0')
    for fn in FLAT_LIGHT:
        f = inner[fn]
        fpos = genvb.find(f)
        P = aamp.parse(f)
        cur, objs = None, {}
        for e in P:
            if e[0] == 'O': cur = e[2]
            elif e[0] == 'P' and cur: objs.setdefault(cur, {})[e[2]] = e
        users = {}
        for e in P:
            if e[0] == 'P': users.setdefault(e[5], []).append(e)
        def point(e, want):  # (the parameter is pointed at data further on that already holds these bytes)
            pa = e[6]
            z = next((a for a in range(pa + 8, len(f) - len(want) + 1, 4) if f[a:a + len(want)] == want), None)
            if z is None:  # (2026-12-25, dv_snow: no such bytes further on; its own data, if no other parameter uses
                # it, is written in place)
                assert len(users[e[5]]) == 1, (fn, e[2])
                outer[gpos + fpos + e[5]:gpos + fpos + e[5] + len(want)] = want
                return
            w = struct.unpack_from('<I', f, pa + 4)[0]
            struct.pack_into('<I', outer, gpos + fpos + pa + 4, (w & 0xff000000) | ((z - pa) // 4))
        for o, p in objs.items():
            kind = p.get('0x5e237e06', (0,) * 5)[4]
            if kind in ('Main', 'Fill'):
                point(p['Intensity'], struct.pack('<f', 0.0)); log.append(f'{fn} {kind}: intensity {p["Intensity"][4]:.2f} -> 0')
            elif kind == 'Hemi':
                for k in ('0x7aa2ffaa', '0x287bd3a0'):
                    point(p[k], struct.pack('<4f', 1, 1, 1, 1))
                point(p['Intensity'], struct.pack('<f', 1.0)); log.append(f'{fn} Hemi: white both sides, intensity 1')
    c = yaz0_compress(bytes(outer), align=struct.unpack_from('>I', orig_szs, 8)[0])
    assert yaz0(c) == bytes(outer)
    assert len(c) <= len(orig_szs), (len(c), len(orig_szs))
    return c + b'\0' * (len(orig_szs) - len(c)), log


if __name__ == '__main__':
    src = sys.argv[1] if len(sys.argv) > 1 else ORIG
    o = open(src, 'rb').read()
    out, log = build(o)
    open('/tmp/WW_Cmn_DV.szs', 'wb').write(out)
    print('\n'.join(log)); print(len(out), len(o))
