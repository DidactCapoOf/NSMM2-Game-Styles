"""(2026-12-24, agente de diseño) Bloques según el ambiente para el estilo NSMB Wii, sobre el resultado del agente de
terreno (/mnt/user-data/outputs/subir/terreno2/).

SMM2 elige los bloques animados (? / ladrillo / moneda / nota...) de cada escena por Mush/WU_SceneDB.byml (Static.pack),
campo FieldAnime: solo hay tres packs, y no se pueden añadir sin tocar ese archivo, que es el mismo para NSMBU:
  Normal: plain, airship, water, snow, desert, athletic, woods (de día)
  Dark:   underground, hauntedhouse y TODAS las noches salvo castle_D
  Yogan:  castle, castle_D
Los bloques fijos (usado, duro, oculto, nota...) salen del atlas de cada tema (WW_Field_<tema>[_D], fila 0), que sí
es uno por escena. NSMBU hace coincidir los del atlas con el pack (hauntedhouse = underground en el atlas).

Cambios:
1. Fila 0 de los 20 atlas: las columnas estaban corridas una posición (la 0 está vacía): la 4 (bloque nota) llevaba el
   bloque usado del Wii, la 5 (bloque usado) el duro del Wii (pirámide) y la 6 (bloque duro) seguía siendo el de NSMBU.
   Ahora: 1 ladrillo, 2 ?, 5 usado, 6 duro, 7 moneda del Wii; 3 (oculto) y 4 (nota) los de NSMBU.
   Ladrillo y ? del atlas = el fotograma 0 del pack que usa esa escena (estático y animado iguales); usado y duro
   del juego de bloques del Wii que toca a ese pack.
2. Pack Dark: el ? azul de Pa0_jyotyu_chika pasaba a la casa encantada y a las 8 noches. Ahora el ? amarillo del Wii
   (Pa0_jyotyu; el Wii usa ese en la casa encantada) y el ladrillo azul del subterráneo (chika) se queda.
   DARK_HATENA = 'chika' vuelve al ? azul.
3. Noches de nieve, agua, cielo y casa encantada: tinte que conserva el tono del Wii (NIGHT_FIX, night_soft), y la
   moneda del atlas de noche sin teñir.
"""
import os, sys, struct
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import field_pack as fp
from sarc import sarc, sarc_rebuild

SRC = '/mnt/user-data/outputs/subir/terreno2/'
OUT = '/mnt/user-data/outputs/subir/diseno/'
WU = '/home/claude/auto/wu/'          # atlas originales de NSMBU (png)
WII = '/home/claude/auto/wii/'        # juegos de bloques del Wii (png, celdas de 32 px)
DARK_HATENA = 'jyotyu'                # 'jyotyu' (amarillo) o 'chika' (azul)
THEMES = ['plain', 'underground', 'castle', 'airship', 'water', 'hauntedhouse', 'snow', 'desert', 'athletic', 'woods']
SUF = {'Normal': 'N', 'Dark': 'D', 'Yogan': 'Y'}
# juego de bloques del Wii (usado y duro) por pack
SET = {'Normal': 'Pa0_jyotyu', 'Dark': 'Pa0_jyotyu_chika', 'Yogan': 'Pa0_jyotyu_yougan'}


def kind(theme, night):
    if theme == 'castle':
        return 'Yogan'
    if night or theme in ('underground', 'hauntedhouse'):
        return 'Dark'
    return 'Normal'


_hd = {}


def hd(setname, c, r):
    k = (setname, c, r)
    if k not in _hd:
        import auto_wii as aw
        ts = Image.open(WII + setname + '.png').convert('RGBA')
        _hd[k] = aw.block_hd(ts.crop((c * 32, r * 32, c * 32 + 32, r * 32 + 32)))
    return _hd[k]


def pack_frames(path, sfx):
    f = sarc(open(path, 'rb').read())
    out = {}
    for nm in ('block_hatena', 'block_renga'):
        key = [x for x in f if x.endswith(f'WU_Field_anime_{nm}_{sfx}.Nin_NX_NVN.zs')][0]
        out[nm] = fp.load_bytes(f[key])[1]
    return out


def build_dark_pack():
    """Pack Dark con el ? del pack Normal (mismo número y tamaño de texturas), al tamaño exacto del original."""
    src = open(SRC + 'fuentes/WU_FieldAnime_Dark.pack', 'rb').read()
    size = len(src)
    f = sarc(src)
    if DARK_HATENA == 'jyotyu':
        norm = pack_frames(SRC + 'fuentes/WU_FieldAnime_Normal.pack', 'N')['block_hatena']
        key = [x for x in f if x.endswith('WU_Field_anime_block_hatena_D.Nin_NX_NVN.zs')][0]
        ctx, texs = fp.load_bytes(f[key])
        assert len(texs) == len(norm)
        f = dict(f)
        f[key] = fp.save_multi(ctx, texs, {i: norm[i][0] for i in range(len(texs))})
    out = bytearray(sarc_rebuild(src, f))
    assert len(out) <= size, (len(out), size)
    out += b'\0' * (size - len(out))
    struct.pack_into('<I', out, 8, size)
    chk = sarc(bytes(out))
    assert set(chk) == set(f)
    os.makedirs(OUT + 'fuentes', exist_ok=True)
    open(OUT + 'fuentes/WU_FieldAnime_Dark.pack', 'wb').write(out)
    return out


def main():
    os.makedirs(OUT + 'romfs/Model', exist_ok=True)
    dark = build_dark_pack()
    frames = {
        'Normal': pack_frames(SRC + 'fuentes/WU_FieldAnime_Normal.pack', 'N'),
        'Yogan': pack_frames(SRC + 'fuentes/WU_FieldAnime_Yogan.pack', 'Y'),
    }
    open('/tmp/_dark.pack', 'wb').write(dark)
    frames['Dark'] = pack_frames('/tmp/_dark.pack', 'D')
    log = []
    for t in THEMES:
        for night in (False, True):
            name = f'WW_Field_{t}{"_D" if night else ""}.Nin_NX_NVN.zs'
            ctx, img, inf = fp.load(SRC + 'romfs/Model/' + name)
            wu = Image.open(WU + f'WU_Field_{t}{"_D" if night else ""}.png').convert('RGBA')
            k = kind(t, night)
            if night and t in NIGHT_FIX:
                _, day, _ = fp.load(SRC + 'romfs/Model/' + name.replace('_D.', '.'))
                img = apply_night_fix(t, day, img)
            out = img.copy()
            cells = {
                1: frames[k]['block_renga'][0][0],
                2: frames[k]['block_hatena'][0][0],
                3: wu.crop((3 * 64, 0, 4 * 64, 64)),
                4: wu.crop((4 * 64, 0, 5 * 64, 64)),
                5: hd('Pa0_jyotyu' if (k == 'Dark' and DARK_HATENA == 'jyotyu') else SET[k], 18, 1),
                6: hd(SET[k], 22, 1),
            }
            if night:  # (la moneda del atlas de noche salía teñida, p. ej. verde lima en nieve: la del día)
                _, day, _ = fp.load(SRC + 'romfs/Model/' + name.replace('_D.', '.'))
                cells[7] = day.crop((7 * 64, 0, 8 * 64, 64))
            for col, cell in cells.items():
                cl = Image.new('RGBA', (64, 64), (0, 0, 0, 0))
                cl.paste(cell.convert('RGBA').resize((64, 64), Image.LANCZOS), (0, 0))
                out.paste(cl, (col * 64, 0))
            fp.save(ctx, inf, out, OUT + 'romfs/Model/' + name)
            log.append(f'{name}: {k}')
    return log



# ---- noches: el tinte de NSMBU canal a canal (auto_wii.night) gira el tono de la tierra del Wii (en nieve, la
# tierra marrón sale verde lima). Aquí: la luminosidad y la saturación de la noche de NSMBU, el tono del Wii, y un
# matiz frío suave. Solo en los temas cuya noche cambia de tono más de 40 grados.
NIGHT_FIX = ['snow', 'water', 'athletic', 'hauntedhouse']
COOL = np.array([0.93, 0.97, 1.08])


def _ls(a):
    m = a[..., 3] > 200
    c = a[..., :3][m]
    mx, mn = c.max(1), c.min(1)
    l = (mx + mn) / 2
    s = np.where(mx > mn, (mx - mn) / np.maximum(1e-3, np.where(l < 128, mx + mn, 510 - mx - mn)), 0)
    return l.mean(), s.mean()


def night_soft(theme, day_ww):
    """day_ww: atlas de día del Wii (PIL). Devuelve (pixeles a cambiar, imagen de noche)."""
    U = np.asarray(Image.open(WU + f'WU_Field_{theme}.png').convert('RGBA')).astype(np.float32)
    Un = np.asarray(Image.open(WU + f'WU_Field_{theme}_D.png').convert('RGBA')).astype(np.float32)
    w = np.asarray(day_ww.convert('RGBA')).astype(np.float32)
    lu, su = _ls(U); ln, sn = _ls(Un)
    lr, sr = ln / max(lu, 1), min(1.0, sn / max(su, 1e-3))
    sr = max(sr, 0.45)
    ch = np.abs(w - U).sum(-1) > 0
    rgb = w[..., :3] * lr
    g = rgb.mean(-1, keepdims=True)
    rgb = g + (rgb - g) * sr
    rgb = np.clip(rgb * COOL, 0, 255)
    return ch, rgb


def apply_night_fix(theme, day_ww, night_img):
    ch, rgb = night_soft(theme, day_ww)
    n = np.asarray(night_img.convert('RGBA')).copy()
    n[ch, :3] = rgb[ch].astype(np.uint8)
    return Image.fromarray(n, 'RGBA')


if __name__ == '__main__':
    for l in main():
        print(l)
