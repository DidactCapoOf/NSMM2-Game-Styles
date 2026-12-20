"""Re-skin NSMBU ground cells that are not plain blocks (slopes, inner corners, bushes) with the NSMB Wii look,
keeping NSMBU's shapes: dirt pixels take the Wii dirt pattern (tiled per 64 px cell, shaded like the original),
grass pixels take Wii grass colours matched by brightness."""
import numpy as np
from PIL import Image
import wii_ground as wg


def lum(a):
    return a[..., 0] * .299 + a[..., 1] * .587 + a[..., 2] * .114


def refs(pieces):
    dirt = np.asarray(pieces[('body', 'mid')].resize((64, 64), Image.LANCZOS).convert('RGBA')).astype(np.float32)
    top = np.asarray(pieces[('body', 'top')].resize((64, 64), Image.LANCZOS).convert('RGBA')).astype(np.float32)
    g = wg.green_mask(top)
    gp = top[g][:, :3]
    gp = gp[np.argsort(lum(gp))]
    return dirt, gp


def recolor(atlas, cells, pieces):
    dirt, gp = refs(pieces)
    out = np.asarray(atlas.convert('RGBA')).astype(np.float32).copy()
    for r, c in cells:
        t = out[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64]
        a = t[..., 3] > 8
        if not a.any():
            continue
        g = wg.green_mask(t)
        L = lum(t)
        d = a & ~g
        if d.any():
            ref = np.median(L[d])
            k = np.clip(L / max(ref, 1), .45, 1.25)[..., None]
            t[..., :3] = np.where(d[..., None], np.clip(dirt[..., :3] * k, 0, 255), t[..., :3])
        if g.any():
            q = L[g]
            rank = np.argsort(np.argsort(q)) / max(len(q) - 1, 1)
            t[g, :3] = gp[(rank * (len(gp) - 1)).astype(int)]
        out[r * 64:(r + 1) * 64, c * 64:(c + 1) * 64] = t
    return Image.fromarray(out.astype(np.uint8), 'RGBA')
