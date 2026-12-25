"""v11 = v10 + Broozer walk (enemigos4) + ice flower and mini mushroom (objetos3)."""
import sys, hashlib
sys.path.insert(0, '/home/claude/tools')
import zstandard, pack_inplace, texpatch, enemy_wii as EW
S = '/mnt/user-data/outputs/subir/'
base = open(S + 'mecanicas2/WU_Model_wii.pack', 'rb').read()
E = {'Model/WU_Enemy_poo': 'enemigos4/entradas/WW_Enemy_poo', 'Model/WU_Object_kinopio': 'objetos3/entradas/WU_Object_kinopio',
     'Model/WU_Object_stone': 'objetos3/entradas/WU_Object_stone'}
X = '.Nin_NX_NVN.zs'
ent = pack_inplace.entries(base)
new = {}
def dz(b): return b''.join(iter(lambda r=zstandard.ZstdDecompressor().stream_reader(b, read_across_frames=False): r.read(1 << 22), b''))
for k, p in E.items():
    assert k + X in ent, k
    new[k + X] = zstandard.ZstdDecompressor().decompressobj().decompress(open(S + p + X, 'rb').read())
v11, ok, bad = pack_inplace.build(base, new)
print('ok', ok, 'bad', bad); assert not bad and len(v11) == len(base)
e2 = pack_inplace.entries(v11)
for n, (s, e) in ent.items():
    if n in new:
        assert zstandard.ZstdDecompressor().decompressobj().decompress(v11[s:e]) == new[n], n
    else: assert v11[s:e] == base[s:e], n
orig = open(EW.GAME + 'Pack/WU_Model.pack', 'rb').read()
rec = texpatch.records(orig, v11)
chk = bytearray(orig)
for o, n, a in rec:
    i = orig.find(o[a:a + 48]) - a
    assert orig[i:i + len(o)] == o; chk[i:i + len(n)] = n
assert bytes(chk) == v11
print(len(rec), 'records; rebuilt v11 ok', hashlib.md5(v11).hexdigest())
open(S + 'v11/WU_Model_wii.pack', 'wb').write(v11); texpatch.write(S + 'v11/modelos.bin', rec)
