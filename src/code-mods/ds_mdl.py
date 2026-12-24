"""NSMB DS 3D models (NSBMD: BMD0 > MDL0 + TEX0) -> triangles in the bind pose, and a small textured render.

Read: the model's nodes (TRS, compressed pivot rotations), its SBC bytecode (NODEDESC / NODEMIX / MTX / MAT / SHP) to
build the matrix stack, the shapes' GX display lists (BEGIN_VTXS, VTX_16/10/XY/XZ/YZ/DIFF, TEXCOORD, COLOR, NORMAL,
MTX_RESTORE) and the materials' textures (through ds_tex.decode). Skinned meshes (NODEMIX) are taken with the first
source matrix: enough for a picture and for the bind-pose geometry; a converter to BFRES needs the weights too.

usage: python3 ds_mdl.py <model.nsbmd|*_LZ.bin> <out.png> [yaw_degrees]
       data = ds_mdl.load_model(path) -> dict(tris=[(v0,v1,v2)], mats=..., textures=...)
"""
import math
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, '/home/claude/tools')
import ds_tex  # noqa: E402

PIVOT = [(4, 5, 7, 8), (3, 5, 6, 8), (3, 4, 6, 7), (1, 2, 7, 8), (0, 2, 6, 8), (0, 1, 6, 7), (1, 2, 4, 5),
         (0, 2, 3, 5), (0, 1, 3, 4)]


def fx16(v):
    return (v - 0x10000 if v & 0x8000 else v) / 4096.0


def fx32(v):
    return (v - (1 << 32) if v & 0x80000000 else v) / 4096.0


def s(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def dict_list(d, off):
    """NNS 'dictionary' (3D info list): returns [(entry bytes, name)]."""
    entries, names = ds_tex.info_list(d, off)
    return list(zip(entries, names))


def node_matrix(d, o):
    flag, m00 = struct.unpack_from('<Hh', d, o)
    p = o + 4
    t = np.zeros(3)
    r = np.eye(3)
    sc = np.ones(3)
    if not flag & 1:
        t = np.array([fx32(x) for x in struct.unpack_from('<3I', d, p)])
        p += 12
    if not flag & 2:
        if flag & 8:
            a, b = (fx16(x) for x in struct.unpack_from('<2H', d, p))
            p += 4
            m = [0.0] * 9
            piv = (flag >> 4) & 15
            m[piv] = -1.0 if flag & 0x100 else 1.0
            c = -b if flag & 0x200 else b
            dd = -a if flag & 0x400 else a
            i0, i1, i2, i3 = PIVOT[piv]
            m[i0], m[i1], m[i2], m[i3] = a, b, c, dd
            r = np.array(m).reshape(3, 3)
        else:
            vals = [m00 / 4096.0] + [fx16(x) for x in struct.unpack_from('<8H', d, p)]
            p += 16
            r = np.array(vals).reshape(3, 3)
    if not flag & 4:
        sc = np.array([fx32(x) for x in struct.unpack_from('<3I', d, p)])
    M = np.eye(4)
    M[:3, :3] = r.T * sc  # (NNS matrices are row-vector: v' = v * M; kept as column-vector here)
    M[:3, 3] = t
    return M


def load_model(path, model=0):
    d = ds_tex.load(path)
    nblocks = struct.unpack_from('<H', d, 0x0E)[0]
    mdl0 = tex0 = None
    for i in range(nblocks):
        o = struct.unpack_from('<I', d, 0x10 + 4 * i)[0]
        if d[o:o + 4] == b'MDL0':
            mdl0 = o
        elif d[o:o + 4] == b'TEX0':
            tex0 = o
    textures = ds_tex.decode(d, tex0) if tex0 is not None else {}
    models = dict_list(d, mdl0 + 8)
    mo = mdl0 + struct.unpack_from('<I', models[model][0], 0)[0]
    _size, sbc, matofs, shpofs, _inv = struct.unpack_from('<5I', d, mo)
    num_node, num_mat, num_shp = d[mo + 0x17], d[mo + 0x18], d[mo + 0x19]
    pos_scale = fx32(struct.unpack_from('<I', d, mo + 0x1C)[0])
    nodes_at = mo + 0x40
    nodes = dict_list(d, nodes_at)
    local = [node_matrix(d, nodes_at + struct.unpack_from('<I', e, 0)[0]) for e, _ in nodes]

    # materials: texture dictionary (texture name -> materials)
    mbase = mo + matofs
    tex_dict_ofs, _pl_dict_ofs = struct.unpack_from('<HH', d, mbase)
    mat_tex = {}
    for e, name in dict_list(d, mbase + tex_dict_ofs):
        lo, cnt = struct.unpack_from('<HB', e, 0)
        for k in range(cnt):
            mat_tex[d[mbase + lo + k]] = name
    mats = dict_list(d, mbase + 4)

    # SBC
    glob = [None] * len(local)
    stack = [np.eye(4) for _ in range(32)]
    cur = np.eye(4)
    calls = []  # (stack/current matrix, material, shape)
    mat_cur = -1
    p = mo + sbc
    end = mo + matofs
    while p < end:
        c = d[p]
        op = c & 0x1f
        if op == 0x01:
            break
        if op == 0x00:
            p += 1
        elif op == 0x02:
            p += 3
        elif op == 0x03:
            cur = stack[d[p + 1] & 31]
            p += 2
        elif op == 0x04:
            mat_cur = d[p + 1]
            p += 2
        elif op == 0x05:
            calls.append((cur.copy(), mat_cur, d[p + 1]))
            p += 2
        elif op == 0x06:
            nid, par = d[p + 1], d[p + 2]
            q = p + 4
            if c & 0x40:  # (restore first)
                src = d[q + (1 if c & 0x20 else 0)]
                base = stack[src & 31]
            else:
                base = glob[par] if par < len(glob) and glob[par] is not None and par != nid else np.eye(4)
            g = base @ local[nid] if nid < len(local) else base
            glob[nid] = g
            cur = g
            if c & 0x20:
                stack[d[q] & 31] = g
            p = q + (1 if c & 0x20 else 0) + (1 if c & 0x40 else 0)
        elif op in (0x07, 0x08):
            p += 2 + (1 if c & 0x20 else 0) + (1 if c & 0x40 else 0)
        elif op == 0x09:
            dest, n = d[p + 1], d[p + 2]
            first = d[p + 3]
            stack[dest & 31] = stack[first & 31].copy()  # (bind pose: first source)
            p += 3 + 3 * n
        elif op == 0x0b:
            p += 1
        else:
            p += 1  # (unknown: skip one byte and hope)
    # shapes
    shapes = dict_list(d, mo + shpofs)
    tris = []
    for M, mat, shp in calls:
        if shp >= len(shapes):
            continue
        so = mo + shpofs + struct.unpack_from('<I', shapes[shp][0], 0)[0]
        dlo, dls = struct.unpack_from('<II', d, so + 8)
        tex = mat_tex.get(mat)
        tsize = textures[tex].size if tex in textures else (1, 1)
        tris += run_dl(d, so + dlo, dls, M, stack, pos_scale, tex, tsize)
    return dict(tris=tris, textures=textures, mat_tex=mat_tex, nodes=[n for _, n in nodes],
                mats=[n for _, n in mats], num_shp=num_shp)


NPARAM = {0x10: 1, 0x11: 0, 0x12: 1, 0x13: 1, 0x14: 1, 0x15: 0, 0x16: 16, 0x17: 12, 0x18: 16, 0x19: 12, 0x1A: 9,
          0x1B: 3, 0x1C: 3, 0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1, 0x26: 1, 0x27: 1, 0x28: 1,
          0x29: 1, 0x2A: 1, 0x2B: 1, 0x30: 1, 0x31: 1, 0x32: 1, 0x33: 1, 0x34: 32, 0x40: 1, 0x41: 0, 0x50: 1,
          0x60: 1, 0x70: 3, 0x71: 2, 0x72: 1, 0x00: 0}


def run_dl(d, start, size, M0, stack, pos_scale, tex, tsize):
    p, end = start, start + size
    M = M0
    v = np.zeros(3)
    uv = (0.0, 0.0)
    col = (255, 255, 255)
    prim = 0
    strip = []
    out = []

    def emit(pt):
        nonlocal strip
        w = (M @ np.append(pt * pos_scale, 1.0))[:3]
        strip.append((w, uv, col))
        n = len(strip)
        if prim == 0 and n % 3 == 0:
            out.append((tex, tsize, strip[-3], strip[-2], strip[-1]))
        elif prim == 1 and n % 4 == 0:
            a, b, c2, e = strip[-4:]
            out.append((tex, tsize, a, b, c2))
            out.append((tex, tsize, a, c2, e))
        elif prim == 2 and n >= 3:
            a, b, c2 = strip[-3:]
            out.append((tex, tsize, a, b, c2) if n % 2 else (tex, tsize, b, a, c2))
        elif prim == 3 and n >= 4 and n % 2 == 0:
            a, b, c2, e = strip[-4:]
            out.append((tex, tsize, a, b, e))
            out.append((tex, tsize, a, e, c2))

    while p + 4 <= end:
        cmds = d[p:p + 4]
        p += 4
        for c in cmds:
            n = NPARAM.get(c, 0)
            prm = [struct.unpack_from('<I', d, p + 4 * k)[0] for k in range(n)] if p + 4 * n <= end else [0] * n
            p += 4 * n
            if c == 0x14:
                M = stack[prm[0] & 31]
            elif c == 0x20:
                q = prm[0]
                col = ((q & 31) * 8, ((q >> 5) & 31) * 8, ((q >> 10) & 31) * 8)
            elif c == 0x22:
                q = prm[0]
                uv = (s(q & 0xffff, 16) / 16.0 / tsize[0], s(q >> 16, 16) / 16.0 / tsize[1])
            elif c == 0x23:
                v = np.array([s(prm[0] & 0xffff, 16), s(prm[0] >> 16, 16), s(prm[1] & 0xffff, 16)]) / 4096.0
                emit(v)
            elif c == 0x24:
                q = prm[0]
                v = np.array([s(q & 1023, 10), s((q >> 10) & 1023, 10), s((q >> 20) & 1023, 10)]) / 64.0
                emit(v)
            elif c == 0x25:
                v = np.array([s(prm[0] & 0xffff, 16) / 4096.0, s(prm[0] >> 16, 16) / 4096.0, v[2]])
                emit(v)
            elif c == 0x26:
                v = np.array([s(prm[0] & 0xffff, 16) / 4096.0, v[1], s(prm[0] >> 16, 16) / 4096.0])
                emit(v)
            elif c == 0x27:
                v = np.array([v[0], s(prm[0] & 0xffff, 16) / 4096.0, s(prm[0] >> 16, 16) / 4096.0])
                emit(v)
            elif c == 0x28:
                q = prm[0]
                v = v + np.array([s(q & 1023, 10), s((q >> 10) & 1023, 10), s((q >> 20) & 1023, 10)]) / 4096.0
                emit(v)
            elif c == 0x40:
                prim = prm[0] & 3
                strip = []
            elif c == 0x41:
                strip = []
    return out


def render(model, out, yaw=30.0, size=320, bg=(110, 140, 190)):
    tris = model['tris']
    if not tris:
        Image.new('RGB', (size, size), bg).save(out)
        return
    pts = np.array([t[k][0] for t in tris for k in (2, 3, 4)])
    a = math.radians(yaw)
    R = np.array([[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]])
    P = pts @ R.T
    lo, hi = P.min(0), P.max(0)
    sc = (size * 0.85) / max(hi[0] - lo[0], hi[1] - lo[1], 1e-6)
    cx, cy = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
    img = np.zeros((size, size, 3), np.float32)
    img[:] = bg
    zb = np.full((size, size), -1e9, np.float32)
    texarr = {k: np.asarray(im.convert('RGBA'), np.float32) for k, im in model['textures'].items()}
    for i, t in enumerate(tris):
        tex = t[0]
        vs = [P[3 * i + k] for k in range(3)]
        xs = [(q[0] - cx) * sc + size / 2 for q in vs]
        ys = [size / 2 - (q[1] - cy) * sc for q in vs]
        zs = [q[2] for q in vs]
        uvs = [t[2 + k][1] for k in range(3)]
        cols = [t[2 + k][2] for k in range(3)]
        e1 = vs[1] - vs[0]
        e2 = vs[2] - vs[0]
        nrm = np.cross(e1, e2)
        ln = np.linalg.norm(nrm)
        shade = 0.55 + 0.45 * abs(nrm[2] / ln) if ln > 0 else 1.0
        x0, x1 = max(int(min(xs)), 0), min(int(max(xs)) + 1, size - 1)
        y0, y1 = max(int(min(ys)), 0), min(int(max(ys)) + 1, size - 1)
        den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
        if abs(den) < 1e-9 or x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / den
        w1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / den
        w2 = 1 - w0 - w1
        m = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not m.any():
            continue
        z = w0 * zs[0] + w1 * zs[1] + w2 * zs[2]
        sub = zb[y0:y1 + 1, x0:x1 + 1]
        m &= z > sub
        if tex in texarr:
            ta = texarr[tex]
            th, tw = ta.shape[:2]
            u = (w0 * uvs[0][0] + w1 * uvs[1][0] + w2 * uvs[2][0]) * tw
            vv = (w0 * uvs[0][1] + w1 * uvs[1][1] + w2 * uvs[2][1]) * th
            ui = np.mod(np.floor(u).astype(int), tw)
            vi = np.mod(np.floor(vv).astype(int), th)
            c = ta[vi, ui]
            m &= c[..., 3] > 40
            rgb = c[..., :3]
        else:
            cc = np.array(cols, np.float32)
            rgb = (w0[..., None] * cc[0] + w1[..., None] * cc[1] + w2[..., None] * cc[2])
        sub[m] = z[m]
        reg = img[y0:y1 + 1, x0:x1 + 1]
        reg[m] = rgb[m] * shade
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(out)


if __name__ == '__main__':
    m = load_model(sys.argv[1])
    print(len(m['tris']), 'triangles; textures', list(m['textures']), 'nodes', len(m['nodes']))
    render(m, sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 30.0)
