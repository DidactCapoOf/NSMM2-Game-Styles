"""NSMB DS models posed by their animations (2026-12-25, DS stage 2).

- DSModel(path): the NSBMD parsed once (ds_mdl's reader); pose(locals) replays the SBC with the given node matrices:
  NODEDESC stores the node's global matrix; NODEMIX (envelopes) = sum(w * stack[src] @ invbind[node]) with the
  model's inverse bind matrices.
- The "cones" of the Koopa's and Hammer Bro's feet were not the skinning: their textures are MIRRORED (flip bits of the
  material's texture parameters) and the tips are cut out by the texture's alpha; with a plain repeat they showed.
- DSAnim(path): NSBCA (BCA0 > JNT0 > J.AC) node tracks: translation (fx32/fx16 curves), rotation (pivot or 3x3 basis
  per key, by index), scale; frame steps 1/2/4; local(f) -> the node matrices at frame f (linear between keys).
- mesh(tris): the triangles in sprite_render's format (texture name, positions, normals, uvs, colours)."""
import math, struct, sys
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/tools')
import ds_tex, ds_mdl
from ds_mdl import fx16, fx32, PIVOT, dict_list, node_matrix, run_dl


def pivot_mat(sel, a, b):
    m = [0.0] * 9
    piv = sel & 15
    m[piv] = -1.0 if sel & 0x10 else 1.0
    c = -b if sel & 0x20 else b
    dd = -a if sel & 0x40 else a
    i0, i1, i2, i3 = PIVOT[piv]
    m[i0], m[i1], m[i2], m[i3] = a, b, c, dd
    return np.array(m).reshape(3, 3)


def basis_mat(v):
    """3x3 rotation from 5 u16: five 13-bit values (top bits, /4096) = row 0 and the first two of row 1; the 6th
    (row 1, z) from the five low 3-bit groups, /32768. The 15 bits miss the value's top bit at times (seen on the
    Koopa's walk: |z| > 0.5), so of z and z -/+ 1 the one that makes row 1 a unit vector orthogonal to row 0 is used."""
    s13 = lambda x: (x - 0x10000 if x & 0x8000 else x) >> 3
    a = [s13(x) / 4096.0 for x in v]
    last = ((v[0] & 7) << 12) | ((v[1] & 7) << 9) | ((v[2] & 7) << 6) | ((v[3] & 7) << 3) | (v[4] & 7)
    if last & 0x4000:
        last -= 0x8000
    r0 = np.array([a[0], a[1], a[2]])
    best = None
    for z in (last / 32768.0, last / 32768.0 - 1.0, last / 32768.0 + 1.0):
        r1 = np.array([a[3], a[4], z])
        e = abs(r0 @ r1) + abs(r1 @ r1 - 1)
        if best is None or e < best[0]:
            best = (e, r1)
    r1 = best[1]
    r2 = np.cross(r0, r1)
    return np.array([r0, r1, r2])


class DSModel:
    def __init__(self, path, model=0):
        d = self.d = ds_tex.load(path)
        nb = struct.unpack_from('<H', d, 0x0E)[0]
        mdl0 = tex0 = None
        for i in range(nb):
            o = struct.unpack_from('<I', d, 0x10 + 4 * i)[0]
            if d[o:o + 4] == b'MDL0': mdl0 = o
            elif d[o:o + 4] == b'TEX0': tex0 = o
        models = dict_list(d, mdl0 + 8)
        mo = self.mo = mdl0 + struct.unpack_from('<I', models[model][0], 0)[0]
        _size, self.sbc, self.matofs, self.shpofs, self.inv = struct.unpack_from('<5I', d, mo)
        self.pos_scale = fx32(struct.unpack_from('<I', d, mo + 0x1C)[0])
        nodes_at = mo + 0x40
        nodes = dict_list(d, nodes_at)
        self.nodes = [n for _, n in nodes]
        self.bind = [node_matrix(d, nodes_at + struct.unpack_from('<I', e, 0)[0]) for e, _ in nodes]
        mbase = mo + self.matofs
        tex_dict_ofs, pal_dict_ofs = struct.unpack_from('<HH', d, mbase)
        self.mat_tex = {}
        for e, name in dict_list(d, mbase + tex_dict_ofs):
            lo, cnt = struct.unpack_from('<HB', e, 0)
            for k in range(cnt):
                self.mat_tex[d[mbase + lo + k]] = name
        mat_pal = {}
        for e, name in dict_list(d, mbase + pal_dict_ofs) if d[mbase + pal_dict_ofs + 1] else []:
            lo, cnt = struct.unpack_from('<HB', e, 0)
            for k in range(cnt):
                mat_pal[d[mbase + lo + k]] = name
        pairs = {t: mat_pal[k] for k, t in self.mat_tex.items() if k in mat_pal}
        self.textures = ds_tex.decode(d, tex0, pairs) if tex0 is not None else {}
        self.mats = self._materials(mbase)
        self.shapes = dict_list(d, mo + self.shpofs)
        n = len(self.nodes)
        self.invbind = []
        for i in range(n):
            o = mo + self.inv + i * 0x54
            if o + 48 > len(d):
                self.invbind.append(np.eye(4)); continue
            w = [fx32(x) for x in struct.unpack_from('<12I', d, o)]
            m43 = np.array(w).reshape(4, 3)
            M = np.eye(4); M[:3, :3] = m43[:3].T; M[:3, 3] = m43[3]
            self.invbind.append(M)

    view = None  # (3x3 camera rotation: for sphere-mapped materials and one-sided polygons; None = front view)

    def _materials(self, mbase):
        """Per material: texture wrap (repeat / mirrored repeat per axis), its texture matrix, the sphere map
        (texture coordinates from the normal) and which side of its polygons is drawn."""
        d, out = self.d, []
        for i, (e, name) in enumerate(dict_list(d, mbase + 4)):
            o = mbase + struct.unpack_from('<I', e, 0)[0]
            _tag, _sz, _da, _se, pa, _pm, tip, _tm, _pl, flag, w, h = struct.unpack_from('<HHIIIIIIHHHH', d, o)
            m = dict(name=name, rep=(tip >> 16 & 1, tip >> 17 & 1), flip=(tip >> 18 & 1, tip >> 19 & 1),
                     gen=tip >> 30, sides=pa >> 6 & 3, alpha=pa >> 16 & 31, scale=(1.0, 1.0), rot=(0.0, 1.0),
                     trans=(0.0, 0.0), effect=None, wh=(w, h))
            q = o + 0x2C
            if flag & 1:
                if not flag & 2:
                    m['scale'] = tuple(fx32(x) for x in struct.unpack_from('<2I', d, q)); q += 8
                if not flag & 4:
                    m['rot'] = tuple(fx16(x) for x in struct.unpack_from('<2H', d, q)); q += 4
                if not flag & 8:
                    m['trans'] = tuple(fx32(x) for x in struct.unpack_from('<2I', d, q)); q += 8
            if flag & 0x2000:
                m['effect'] = np.array([fx32(x) for x in struct.unpack_from('<16I', d, q)]).reshape(4, 4)
            out.append(m)
        return out

    def pose(self, local=None):
        return self.bind if local is None else local

    def tris(self, local=None):
        d, mo = self.d, self.mo
        local = self.pose(local)
        glob = [None] * len(local)
        stack = [np.eye(4) for _ in range(32)]
        cur = np.eye(4)
        calls = []
        mat_cur = -1
        p, end = mo + self.sbc, mo + self.matofs
        while p < end:
            c = d[p]; op = c & 0x1f
            if op == 0x01: break
            if op == 0x00: p += 1
            elif op == 0x02: p += 3
            elif op == 0x03: cur = stack[d[p + 1] & 31]; p += 2
            elif op == 0x04: mat_cur = d[p + 1]; p += 2
            elif op == 0x05: calls.append((cur.copy(), mat_cur, d[p + 1])); p += 2
            elif op == 0x06:
                nid, par = d[p + 1], d[p + 2]
                q = p + 4
                if c & 0x40:
                    base = stack[d[q + (1 if c & 0x20 else 0)] & 31]
                else:
                    base = glob[par] if par < len(glob) and glob[par] is not None and par != nid else np.eye(4)
                g = base @ local[nid] if nid < len(local) else base
                glob[nid] = g; cur = g
                if c & 0x20:
                    stack[d[q] & 31] = g
                p = q + (1 if c & 0x20 else 0) + (1 if c & 0x40 else 0)
            elif op in (0x07, 0x08):   # BB / BBY: billboards (Wiggler's and Bob-omb's round bodies): face the camera
                v = np.eye(3) if self.view is None else self.view
                R = v.T
                if op == 0x08:
                    y = cur[:3, 1] / (np.linalg.norm(cur[:3, 1]) or 1.0)
                    z = v.T[:, 2] - y * (v.T[:, 2] @ y); z /= np.linalg.norm(z) or 1.0
                    R = np.array([np.cross(y, z), y, z]).T
                cur = cur.copy(); cur[:3, :3] = R * np.linalg.norm(cur[:3, :3], axis=0)
                if c & 0x20:
                    stack[d[p + 2 + (1 if c & 0x40 else 0)] & 31] = cur
                p += 2 + (1 if c & 0x20 else 0) + (1 if c & 0x40 else 0)
            elif op == 0x09:
                dest, n = d[p + 1], d[p + 2]
                M = np.zeros((4, 4))
                for k in range(n):
                    si, nid, w = d[p + 3 + 3 * k], d[p + 4 + 3 * k], d[p + 5 + 3 * k]
                    inv = self.invbind[nid] if nid < len(self.invbind) else np.eye(4)
                    M += (w / 256.0) * (stack[si & 31] @ inv)
                M[3] = [0, 0, 0, 1]
                stack[dest & 31] = M
                p += 3 + 3 * n
            elif op == 0x0a: p += 9   # CALLDL
            elif op in (0x0c, 0x0d): p += 3   # ENVMAP / PRJMAP (the material's sphere map is read from it)
            else: p += 1   # (0x0b POSSCALE)
        out = []
        for M, mat, shp in calls:
            if shp >= len(self.shapes): continue
            so = mo + self.shpofs + struct.unpack_from('<I', self.shapes[shp][0], 0)[0]
            dlo, dls = struct.unpack_from('<II', d, so + 8)
            tex = self.mat_tex.get(mat)
            tsize = self.textures[tex].size if tex in self.textures else (1, 1)
            ts = run_dl(d, so + dlo, dls, M, stack, self.pos_scale, tex, tsize)
            out += self._shade(ts, self.mats[mat], tex) if 0 <= mat < len(self.mats) else ts
        return out

    def _shade(self, ts, mt, tex):
        """Texture matrix / sphere map, one-sided polygons and wrap: the uvs come out for a mirrored-repeat texture
        (the renderers' rule); a plain repeat uses the texture 'name@rep' (made here, 4 tiles) instead."""
        view = np.eye(3) if self.view is None else self.view
        ns, nt = mt['scale']; sn, cs = mt['rot']; tr = mt['trans']
        rep = [mt['rep'][k] and not mt['flip'][k] for k in (0, 1)]
        res = []
        for t in ts:
            vs = t[2:5]
            if mt['sides'] in (1, 2):
                a, b, c = (view @ v[0] for v in vs)
                nz = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
                if (nz < 0) == (mt['sides'] == 2):
                    continue
            UV = []
            for v in vs:
                if mt['gen'] == 2 and v[3] is not None:   # sphere map
                    n = view @ v[3]
                    if mt['effect'] is not None:
                        n = mt['effect'][:3, :3].T @ n
                    u, w = n[0] * 0.5 + 0.5, -n[1] * 0.5 + 0.5
                else:
                    u, w = v[1]
                UV.append([u * ns + tr[0], w * nt + tr[1]])
            UV = np.array(UV)
            for k in (0, 1):
                if not mt['rep'][k]:
                    UV[:, k] = np.clip(UV[:, k], 0.0, 1.0)
            name = tex
            if any(rep) and tex in self.textures:
                name = tex + '@rep%d%d' % (rep[0], rep[1])
                if name not in self.textures:
                    im = self.textures[tex]; kx, ky = 4 if rep[0] else 1, 4 if rep[1] else 1
                    big = Image.new('RGBA', (im.width * kx, im.height * ky))
                    for x in range(kx):
                        for y in range(ky):
                            big.paste(im, (x * im.width, y * im.height))
                    self.textures[name] = big
                for k in (0, 1):
                    if rep[k]:
                        UV[:, k] = (UV[:, k] - np.floor(UV[:, k].min() + 1e-6)) / 4
            res.append((name, t[1]) + tuple((v[0], tuple(UV[i]), v[2], v[3]) for i, v in enumerate(vs)))
        return res

    def mesh(self, local=None):
        """sprite_render format: [(texture, P (n,3), N (n,3), U (n,2), C (n,4))] per texture."""
        groups = {}
        for t in self.tris(local):
            tex = t[0]
            vs = t[2:5]
            P = np.array([v[0] for v in vs], np.float32)
            n = np.cross(P[1] - P[0], P[2] - P[0]); ln = np.linalg.norm(n)
            n = n / ln if ln > 0 else np.array([0, 0, 1.0])
            g = groups.setdefault(tex, ([], [], [], []))
            N = np.array([v[3] if v[3] is not None else n for v in vs], np.float32)
            g[0].append(P); g[1].append(N)
            g[2].append(np.array([v[1] for v in vs], np.float32))
            g[3].append(np.array([[c / 255.0 for c in v[2]] + [1.0] for v in vs], np.float32))
        return [(k, np.concatenate(a).astype(np.float32), np.concatenate(b).astype(np.float32),
                 np.concatenate(u).astype(np.float32), np.concatenate(c).astype(np.float32))
                for k, (a, b, u, c) in groups.items()]


class DSAnimSet:
    """All animations of an NSBCA: {name: DSAnim}."""
    def __init__(self, path):
        d = self.d = ds_tex.load(path)
        nb = struct.unpack_from('<H', d, 0x0E)[0]
        jnt = None
        for i in range(nb):
            o = struct.unpack_from('<I', d, 0x10 + 4 * i)[0]
            if d[o:o + 4] == b'JNT0': jnt = o
        self.anims = {}
        for e, name in dict_list(d, jnt + 8):
            self.anims[name] = DSAnim(d, jnt + struct.unpack_from('<I', e, 0)[0])


class DSAnim:
    def __init__(self, d, o):
        self.d, self.o = d, o
        assert d[o:o + 4] in (b'J\x00AC', b'J\0AC'), d[o:o + 4]
        self.frames, nobj = struct.unpack_from('<HH', d, o + 4)
        self.piv_off, self.bas_off = struct.unpack_from('<II', d, o + 12)
        offs = struct.unpack_from(f'<{nobj}H', d, o + 20)
        self.tracks = [self._track(o + x) for x in offs]

    def _curve(self, p):
        info, off = struct.unpack_from('<II', self.d, p)
        start, end = info & 0xffff, (info >> 16) & 0xfff
        width, rate = (info >> 28) & 3, (info >> 30) & 3
        return dict(start=start, end=end, width=width, step=1 << rate, off=self.o + off)

    def _track(self, p):
        d = self.d
        tag = struct.unpack_from('<I', d, p)[0]
        flags = tag & 0xffff
        p += 4
        t = {'flags': flags, 'node': tag >> 24}
        if not flags & 1 and not flags & 2:
            tr = []
            for bit in (8, 0x10, 0x20):
                if flags & bit:
                    tr.append(('c', fx32(struct.unpack_from('<I', d, p)[0]))); p += 4
                else:
                    tr.append(('k', self._curve(p))); p += 8
            t['T'] = tr
        if not flags & 0x40 and not flags & 0x80:
            if flags & 0x100:
                t['R'] = ('c', struct.unpack_from('<H', d, p)[0]); p += 4
            else:
                t['R'] = ('k', self._curve(p)); p += 8
        if not flags & 0x200 and not flags & 0x400:
            sc = []
            for bit in (0x800, 0x1000, 0x2000):
                if flags & bit:
                    sc.append(('c', fx32(struct.unpack_from('<I', d, p)[0]))); p += 8
                else:
                    sc.append(('k', self._curve(p))); p += 8
            t['S'] = sc
        return t

    def _key(self, cv, f, size, read):
        n = max(1, (cv['end'] - cv['start'] + cv['step'] - 1) // cv['step'])
        x = (min(max(f, cv['start']), cv['end']) - cv['start']) / cv['step']
        i0 = int(math.floor(x)); i1 = min(i0 + 1, n - 1); i0 = min(i0, n - 1)
        a = read(cv['off'] + i0 * size); b = read(cv['off'] + i1 * size)
        return a, b, x - math.floor(x)

    def _rot(self, idx):
        d = self.d
        if idx & 0x8000:
            q = self.o + self.piv_off + (idx & 0x7fff) * 6
            sel, a, b = struct.unpack_from('<Hhh', d, q)
            return pivot_mat(sel, a / 4096.0, b / 4096.0)
        q = self.o + self.bas_off + (idx & 0x7fff) * 10
        return basis_mat(struct.unpack_from('<5H', d, q))

    def local(self, model, f):
        """Node matrices (column-vector) at frame f; nodes without a track keep the bind matrix."""
        d = self.d
        out = list(model.bind)
        for t in self.tracks:
            i, flags = t['node'], t['flags']   # (partial animations: only some nodes have a track)
            if i >= len(out):
                continue
            T = np.zeros(3); R = np.eye(3); S = np.ones(3)
            bind = model.bind[i]
            if flags & 1:   # (no translation track: the bind translation)
                T = bind[:3, 3].copy()
            elif 'T' in t:
                for k, (kind, v) in enumerate(t['T']):
                    if kind == 'c': T[k] = v
                    else:
                        if v['width'] == 0:
                            rd = lambda q: fx32(struct.unpack_from('<I', d, q)[0]); sz = 4
                        else:
                            rd = lambda q: struct.unpack_from('<h', d, q)[0] / 4096.0; sz = 2
                        a, b, w = self._key(v, f, sz, rd)
                        T[k] = a + (b - a) * w
            if flags & 0x40:
                R = None
            elif 'R' in t:
                kind, v = t['R']
                if kind == 'c':
                    R = self._rot(v)
                else:
                    rd = lambda q: struct.unpack_from('<H', d, q)[0]
                    a, b, w = self._key(v, f, 2, rd)
                    ra, rb = self._rot(a), self._rot(b)
                    R = ra + (rb - ra) * w
                    u, _, vt = np.linalg.svd(R); R = u @ vt
            if flags & 0x200:
                S = None
            elif 'S' in t:
                for k, (kind, v) in enumerate(t['S']):
                    if kind == 'c': S[k] = v
                    else:
                        if v['width'] == 0:
                            rd = lambda q: fx32(struct.unpack_from('<I', d, q)[0]); sz = 8
                        else:
                            rd = lambda q: struct.unpack_from('<h', d, q)[0] / 4096.0; sz = 4
                        a, b, w = self._key(v, f, sz, rd)
                        S[k] = a + (b - a) * w
            M = np.eye(4)
            Rb = bind[:3, :3]
            if R is None:   # (no rotation track: the bind rotation (with its scale))
                M[:3, :3] = Rb if S is None else Rb
            else:
                M[:3, :3] = R.T * (np.ones(3) if S is None else S)
            M[:3, 3] = T
            out[i] = M
        return out


if __name__ == '__main__':
    import sprite_render as sr
    from PIL import Image
    m = DSModel(sys.argv[1])
    loc = None
    if len(sys.argv) > 3:
        a = DSAnimSet(sys.argv[3]).anims[sys.argv[4]]
        loc = a.local(m, float(sys.argv[5]) if len(sys.argv) > 5 else 0)
    ds_mdl.render(dict(tris=m.tris(loc), textures=m.textures), sys.argv[2], 30)
