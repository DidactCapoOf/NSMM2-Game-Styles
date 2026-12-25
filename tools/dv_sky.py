"""NSMB Wii clouds for the sky (athletic) and airship themes of the NSMB Wii style (2026-12-24 night).

WU_DV_athletic and WU_DV_airship have no colour texture at all: every texture is a two-channel mask (BC5) that the
material colours in the shader, R = shade (lerp factor between the material's two colours: dark side -> lit side),
G = coverage (seen in NSMBU's own kumo_1 / kumo_nyudo_a: R the cloud's light, G its silhouette). Their shapes hang from
animated bones (locator1/group10/under*, FSKA), so new geometry would need those transforms; here only the pictures
change, in place (same textures, sizes, formats; geometry, bones, materials and the sky colours stay NSMBU's):

  kumo_1        (512x256, the sea of clouds on the cylinders, repeats sideways): the Wii near clouds' band
  kumo_nyudo_a  (1024x1024, the big cumulus): the biggest Wii cloud
  kumo_nyudo_b  (1024x1024, the second cumulus): the next Wii cloud
  sora_kumo     (256x64, the thin band at the horizon): the Wii distant clouds (ennkei_kumo / its far layer)

The Wii's own clouds are intensity textures coloured by their TEV (decoded from the .brres materials, 2026-12-24):
  bgA_0B02 kumo_A/C: colour = 2*(lerp(C1,C0,kumoA5_b) + lerp(C1,C0,kumoA5)) + C0*kumoD -> shade (kumoA5+kumoA5_b)/2
  bgA_0B02 kumo_D:   colour = 2*lerp(C1,C0,kumoA6), alpha * kumoD2               -> shade kumoA6
  bgB_0B02 ennkei:   colour = lerp(C1,C0,Mi_enkeiSora), alpha = texA * 163/255    -> shade Mi_enkeiSora
  bgB/bgA_5602:      colour = C0 * (1 + kumoA2 + kumoA2_b)                         -> shade (kumoA2+kumoA2_b)/2
so the Wii shade goes to R and the Wii alpha to G.

python3 dv_sky.py [athletic airship] -> /tmp/WW_DV_<theme>.Nin_NX_NVN.zs, previews /tmp/sky_<theme>_*.png
"""
import sys, struct
import numpy as np
from PIL import Image
import zstandard
sys.path.insert(0, '/home/claude/tools')
import bfres_nx, bntx_any
from sarc import sarc, sarc_rebuild
import dv_wii as D, dv_flat as F

IDS = {'athletic': ['bgB_0B02', 'bgA_0B02'], 'airship': ['bgB_5602', 'bgA_5602']}
SKY_GRADIENT = ('Mi_soraAmi',)           # (drawn by NSMBU's m_sora_base: not a cloud)
DISTANT = ('Mi_enkeiSora',)


def shade_textures(tex):
    """{first texture name of a Wii material: RGBA image, RGB = shade (grey), A = coverage}"""
    def L(n):
        return np.asarray(tex[n].convert('RGBA')).astype(np.float32) / 255
    out = {}
    for base, extra in (('kumoA5', 'kumoA5_b'), ('kumoA2', 'kumoA2_b'), ('kumoA3', 'kumoA3_b')):
        if base in tex:
            a = L(base); s = a[..., 0]
            if extra in tex and tex[extra].size == tex[base].size:
                s = (s + L(extra)[..., 0]) / 2
            # (the Wii's own range of each shade: stretched to 0..1 so the light side reaches the material's lit colour)
            m = a[..., 3] > 0.05
            if m.any():
                lo, hi = np.percentile(s[m], 2), np.percentile(s[m], 99.5)
                s = np.clip((s - lo) / max(hi - lo, 1e-3), 0, 1)
            out[base] = np.dstack([s, s, s, a[..., 3]])
    if 'kumoA6' in tex:
        a = L('kumoA6'); s = a[..., 0]; m = a[..., 3] > 0.05
        if m.any():
            lo, hi = np.percentile(s[m], 2), np.percentile(s[m], 99.5); s = np.clip((s - lo) / max(hi - lo, 1e-3), 0, 1)
        out['kumoA6'] = np.dstack([s, s, s, a[..., 3]])
    for n in DISTANT:
        if n in tex:
            a = L(n); out[n] = np.dstack([a[..., 0], a[..., 0], a[..., 0], a[..., 3] * 163 / 255])
    return {k: Image.fromarray((np.clip(v, 0, 1) * 255).astype(np.uint8), 'RGBA') for k, v in out.items()}


def unpremul(img):
    a = np.asarray(img).astype(np.float32) / 255
    al = a[..., 3]
    s = np.where(al > 1e-3, a[..., 0] / np.maximum(al, 1e-3), 0)
    return np.clip(s, 0, 1), al


def blobs(al, n=2, thr=0.3):
    """the n biggest separate clouds of a coverage picture: their boxes (x0, y0, x1, y1)"""
    from scipy import ndimage
    lab, k = ndimage.label(al > thr)
    if not k:
        return []
    sizes = ndimage.sum(np.ones_like(al), lab, range(1, k + 1))
    order = np.argsort(sizes)[::-1][:n]
    boxes = ndimage.find_objects(lab)
    return [(boxes[i][1].start, boxes[i][0].start, boxes[i][1].stop, boxes[i][0].stop) for i in order]


def mask_image(s, al, w, h, box=None, pad=0.06, square=False):
    """R = shade, G = coverage, cropped to box (with a margin), fitted into w x h (aspect kept, centred)"""
    if box is not None:
        x0, y0, x1, y1 = box
        bw, bh = x1 - x0, y1 - y0
        x0 = max(0, int(x0 - pad * bw)); x1 = min(al.shape[1], int(x1 + pad * bw))
        y0 = max(0, int(y0 - pad * bh)); y1 = min(al.shape[0], int(y1 + pad * bh))
        s, al = s[y0:y1, x0:x1], al[y0:y1, x0:x1]
    rgb = np.zeros(s.shape + (4,), np.uint8)
    rgb[..., 0] = (s * 255).astype(np.uint8); rgb[..., 1] = (al * 255).astype(np.uint8); rgb[..., 3] = 255
    im = Image.fromarray(rgb, 'RGBA')
    if square or box is not None:
        k = min(w / im.width, h / im.height)
        im2 = im.resize((max(1, int(im.width * k)), max(1, int(im.height * k))), Image.LANCZOS)
        canvas = Image.new('RGBA', (w, h), (0, 0, 0, 255))
        # (the cloud sits on the picture's bottom edge, like NSMBU's cumulus, whose base is cut flat by the quad)
        canvas.paste(im2, ((w - im2.width) // 2, h - im2.height))
        return canvas
    return im.resize((w, h), Image.LANCZOS)


def build(theme, preview=True):
    ids = IDS[theme]
    layers, tex = D.wii_layers(ids)
    st = shade_textures(tex)
    far = [(n, p, u, c) for n, p, u, c in layers if D.LAYER_GROUP.get(id(p)) == 0 and n not in SKY_GRADIENT]
    near = [(n, p, u, c) for n, p, u, c in layers if D.LAYER_GROUP.get(id(p)) == 1 and n not in SKY_GRADIENT]
    dist = [it for it in far + near if it[0] in DISTANT]
    clouds = [it for it in far + near if it[0] not in DISTANT and it[0] in st]
    log = [f'{theme}: Wii {ids}, {len(clouds)} cloud meshes, {len(dist)} distant']

    def flat(items, ppu=2.0, x_range=None):
        img, (x0, x1, y0, y1) = F.draw_flat(items, st, ppu, x_range)
        if preview:
            img.save(f'/tmp/sky_{theme}_{len(items)}_{int(ppu * 10)}.png')
        return img, (x0, x1, y0, y1)

    raw = zstandard.ZstdDecompressor().decompress(open(D.GAME + f'WU_DV_{theme}.Nin_NX_NVN.zs', 'rb').read(),
                                                  max_output_size=1 << 28)
    files = sarc(raw)
    B = bfres_nx.Bfres(files['output.bfres']); b = B.b
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]
    t = bytearray(b[bo:bo + bs]); nt = struct.unpack_from('<I', t, 0x24)[0]
    tidx = {bntx_any.info(t, i)['name']: i for i in range(nt)}

    def put(name, img):
        i = tidx[name]; inf = bntx_any.info(t, i)
        assert img.size == (inf['w'], inf['h']), (name, img.size, inf['w'], inf['h'])
        bntx_any.encode_all_mips(t, i, np.asarray(img))
        if preview:
            img.save(f'/tmp/sky_{theme}_{name}.png')
        log.append(f'  {name} {inf["w"]}x{inf["h"]}: Wii picture')

    # the sea of clouds: the near layer's lowest band of clouds, one repeat wide (the Wii model repeats at its width)
    src = clouds if clouds else []
    per = F.period(src)
    P = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in src])
    lo = P[:, 0].min()
    img, (x0, x1, y0, y1) = flat(src, 2.0, (lo, lo + per))
    s, al = unpremul(img)
    # (one repeat wide, so it still tiles sideways; as tall as the texture's 2:1 shape allows, from the bottom up,
    # the picture padded with nothing above when it is lower than that)
    def band(s_, a_, aspect):
        rows = np.where(a_.max(1) > 0.05)[0]
        if not len(rows):
            return s_, a_
        bot = rows.max() + 1
        h = int(round(s_.shape[1] / aspect))
        top = bot - h
        if top < 0:
            pad = -top
            s_ = np.vstack([np.zeros((pad, s_.shape[1])), s_]); a_ = np.vstack([np.zeros((pad, a_.shape[1])), a_])
            bot += pad; top = 0
        return s_[top:bot], a_[top:bot]
    sb, ab = band(s, al, 2.0)
    put('kumo_1', mask_image(sb, ab, 512, 256))
    # the two big cumulus: the two biggest separate Wii clouds of the whole picture
    bx = blobs(al, 2)
    for name, box in zip(('kumo_nyudo_a', 'kumo_nyudo_b'), bx):
        put(name, mask_image(s, al, 1024, 1024, box))
    # the horizon band (it goes round the sky dome): the Wii's own distant-cloud picture (made to repeat), or a
    # 4:1 band of the far layer
    if dist:
        a = np.asarray(tex[dist[0][0]].convert('RGBA')).astype(np.float32) / 255
        put('sora_kumo', mask_image(a[..., 0], a[..., 3] * 163 / 255, 256, 64))
    else:
        dsrc = [it for it in far if it[0] in st]
        dper = F.period(dsrc); Pd = np.concatenate([p.reshape(-1, 3) for _, p, _, _ in dsrc]); dlo = Pd[:, 0].min()
        dimg, _ = flat(dsrc, 1.0, (dlo, dlo + dper))
        ds, da = unpremul(dimg)
        ds, da = band(ds, da, 4.0)
        put('sora_kumo', mask_image(ds, da, 256, 64))
    b[bo:bo + bs] = t
    files['output.bfres'] = bytes(b)
    out = zstandard.ZstdCompressor(level=19).compress(sarc_rebuild(raw, files))
    return out, log


if __name__ == '__main__':
    import os
    for th in (sys.argv[1:] or IDS):
        zs, log = build(th)
        print('\n'.join(log))
        orig = os.path.getsize(D.GAME + f'WU_DV_{th}.Nin_NX_NVN.zs')
        print(th, len(zs), 'orig', orig)
        open(f'/tmp/WW_DV_{th}.Nin_NX_NVN.zs', 'wb').write(zs)
