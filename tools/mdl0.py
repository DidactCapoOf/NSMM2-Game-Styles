"""NSMB Wii models (BRRES MDL0 v11) and skeletal animations (CHR0 v5): reading, posing and skinning.
Written from the NW4R formats as documented by the Wii modding community (BrawlBox / Wiki Tockdom layouts)."""
import struct, math
import numpy as np

be = lambda f, d, o: struct.unpack_from('>' + f, d, o)


def group(d, go):
    """[(name, absolute offset)] of an index group at go."""
    n = be('I', d, go + 4)[0]
    out = []
    for k in range(1, n + 1):
        e = go + 8 + 16 * k
        no, do = be('ii', d, e + 8)
        out.append((d[go + no:d.index(b'\0', go + no)].decode('latin1'), go + do))
    return out


def brres_group(d, kind):
    root = be('H', d, 0x0C)[0]
    for fname, fo in group(d, root + 8):
        if fname == kind:
            return dict(group(d, fo))
    return {}


def strat(d, o):
    return d[o:d.index(b'\0', o)].decode('latin1')


def mtx34(d, o):
    m = np.array(be('12f', d, o), np.float64).reshape(3, 4)
    return np.vstack([m, [0, 0, 0, 1]])


def euler(rx, ry, rz):
    """NW4R rotation (degrees): R = Rz * Ry * Rx."""
    rx, ry, rz = map(math.radians, (rx, ry, rz))
    cx, sx, cy, sy, cz, sz = math.cos(rx), math.sin(rx), math.cos(ry), math.sin(ry), math.cos(rz), math.sin(rz)
    Rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return Rz @ Ry @ Rx


def srt(s, r, t):
    m = np.eye(4)
    m[:3, :3] = euler(*r) @ np.diag(s)
    m[:3, 3] = t
    return m


class Model:
    def __init__(self, d, mo):
        self.d, self.mo = d, mo
        secs = be('14i', d, mo + 0x10)
        self.secs = [mo + s if s else 0 for s in secs]
        self.name = strat(d, mo + be('i', d, mo + 0x48)[0])
        info = mo + 0x4C
        # matrix id -> node (bone index, or -1 = envelope)
        nto = info + be('I', d, info + 0x24)[0]
        n = be('I', d, nto)[0]
        self.mtx_node = list(be('%di' % n, d, nto + 4))
        self._bones(); self._arrays(); self._defs(); self._objects(); self._texlinks()

    # -- bones
    def _bones(self):
        d = self.d
        self.bones = []
        offs = {}
        for name, o in group(d, self.secs[1]):
            idx, mid, flags = be('III', d, o + 12)
            s = be('3f', d, o + 0x20); r = be('3f', d, o + 0x2C); t = be('3f', d, o + 0x38)
            parent = be('i', d, o + 0x5C)[0]
            b = dict(name=name, idx=idx, mid=mid, flags=flags, s=s, r=r, t=t, off=o,
                     parent_off=o + parent if parent else None,
                     world=mtx34(d, o + 0x70), inv=mtx34(d, o + 0xA0))
            offs[o] = len(self.bones)
            self.bones.append(b)
        for b in self.bones:
            b['parent'] = offs.get(b['parent_off'], -1)
        self.bone_by_name = {b['name']: i for i, b in enumerate(self.bones)}

    # -- vertex arrays
    def _array(self, o, kind):
        d = self.d
        dof, _no, idx, comp, fmt, div, stride, cnt = be('iiIIIBBH', d, o + 8)
        base = o + dof
        if kind == 'clr':
            comp, fmt, stride, _sc, cnt = be('IIBBH', d, o + 0x14)
            out = np.zeros((cnt, 4), np.float32)
            for i in range(cnt):
                p = base + i * stride
                if fmt == 5:
                    out[i] = np.frombuffer(d[p:p + 4], np.uint8).astype(np.float32) / 255
                elif fmt in (1, 2):
                    out[i, :3] = np.frombuffer(d[p:p + 3], np.uint8).astype(np.float32) / 255; out[i, 3] = 1
                elif fmt == 3:
                    v = be('H', d, p)[0]; out[i] = [(v >> 12 & 15) / 15, (v >> 8 & 15) / 15, (v >> 4 & 15) / 15, (v & 15) / 15]
                elif fmt == 0:
                    v = be('H', d, p)[0]; out[i] = [(v >> 11) / 31, (v >> 5 & 63) / 63, (v & 31) / 31, 1]
                else:
                    out[i] = 1
            return out
        if kind == 'pos':
            nc = 3 if comp == 1 else 2
        elif kind == 'nrm':
            nc = 3 if comp == 0 else 9
            div = {1: 6, 3: 14}.get(fmt, 0)
        else:
            nc = 2 if comp == 1 else 1
        f = {0: ('B', 1), 1: ('b', 1), 2: ('H', 2), 3: ('h', 2), 4: ('f', 4)}[fmt]
        raw = np.array([be('%d%s' % (nc, f[0]), d, base + i * stride) for i in range(cnt)], np.float64)
        if fmt != 4:
            raw /= (1 << div)
        return raw[:, :3] if kind == 'nrm' else raw

    def _arrays(self):
        self.pos = [self._array(o, 'pos') for _, o in group(self.d, self.secs[2])] if self.secs[2] else []
        self.nrm = [self._array(o, 'nrm') for _, o in group(self.d, self.secs[3])] if self.secs[3] else []
        self.clr = [self._array(o, 'clr') for _, o in group(self.d, self.secs[4])] if self.secs[4] else []
        self.uv = [self._array(o, 'uv') for _, o in group(self.d, self.secs[5])] if self.secs[5] else []

    # -- definitions: envelopes and draw order
    def _defs(self):
        d = self.d
        self.envelopes = {}   # matrix id -> [(bone index, weight)]
        self.draw = []        # (material index, object index, bone index)
        for name, o in group(d, self.secs[0]):
            p = o
            while True:
                c = d[p]
                if c == 1:
                    break
                if c == 2:
                    p += 5
                elif c == 3:
                    mid, n = be('HB', d, p + 1)
                    ws = []
                    for k in range(n):
                        m2, w = be('Hf', d, p + 4 + 6 * k)
                        ws.append((self.mtx_node[m2], w))
                    self.envelopes[mid] = ws
                    p += 4 + 6 * n
                elif c == 4:
                    mat, obj, bone, pr = be('HHHB', d, p + 1)
                    self.draw.append((mat, obj, bone, name))
                    p += 8
                elif c == 5:
                    p += 5
                elif c == 6:
                    p += 5
                else:
                    break

    # -- objects (display lists)
    def _objects(self):
        d = self.d
        self.objects = []
        for name, o in group(d, self.secs[10]):
            mid = be('i', d, o + 8)[0]
            vcd_lo, vcd_hi = be('II', d, o + 0x0C)
            dl_size = be('I', d, o + 0x28)[0]
            dl_off = o + 0x24 + be('i', d, o + 0x2C)[0]  # (relative to the buffer info at 0x24)
            vg, ng = be('hh', d, o + 0x48)
            cg = be('2h', d, o + 0x4C)
            tg = be('8h', d, o + 0x50)
            tri, mtx_slots = self._decode_dl(d, dl_off, dl_size, vcd_lo, vcd_hi)
            self.objects.append(dict(name=name, mid=mid, tri=tri, vg=vg, ng=ng, cg=cg[0], tg=tg[0]))

    def _decode_dl(self, d, p, size, lo, hi):
        end = p + size
        att = [(lo >> 0) & 1]  # PNMTXIDX
        texmtx = [(lo >> (1 + k)) & 1 for k in range(8)]
        fmt = lambda x: x & 3
        P, N, C0, C1 = fmt(lo >> 9), fmt(lo >> 11), fmt(lo >> 13), fmt(lo >> 15)
        T = [fmt(hi >> (2 * k)) for k in range(8)]
        slots = {}
        tris = []  # each vertex: (mtx id or None, pos, nrm, clr, uv)
        def rd(f, q):
            if f == 2:
                return d[q], q + 1
            if f == 3:
                return be('H', d, q)[0], q + 2
            return None, q
        while p < end:
            c = d[p]
            if c == 0:
                p += 1; continue
            if c == 0x08:
                p += 6; continue
            if c == 0x10:
                n = (be('H', d, p + 1)[0] + 1); p += 5 + 4 * n; continue
            if c in (0x20, 0x28, 0x30, 0x38):
                idx, a = be('HH', d, p + 1)
                if c == 0x20:
                    slots[(a & 0xFFF) // 12] = idx
                p += 5; continue
            if c & 0x80:
                prim = c & 0xF8
                n = be('H', d, p + 1)[0]; p += 3
                vs = []
                for _ in range(n):
                    m = None
                    if att[0]:
                        m = slots.get(d[p] // 3); p += 1
                    for k in range(8):
                        if texmtx[k]:
                            p += 1
                    pi, p = rd(P, p); ni, p = rd(N, p); ci, p = rd(C0, p); _, p = rd(C1, p)
                    ti = None
                    for k in range(8):
                        v, p = rd(T[k], p)
                        if k == 0:
                            ti = v
                    vs.append((m, pi, ni, ci, ti))
                if prim == 0x90:
                    tris += [vs[i:i + 3] for i in range(0, n - 2, 3)]
                elif prim == 0x98:
                    for i in range(n - 2):
                        tris.append([vs[i], vs[i + 1], vs[i + 2]] if i % 2 == 0 else [vs[i + 1], vs[i], vs[i + 2]])
                elif prim == 0xA0:
                    for i in range(1, n - 1):
                        tris.append([vs[0], vs[i], vs[i + 1]])
                elif prim == 0x80:
                    for i in range(0, n - 3, 4):
                        tris += [[vs[i], vs[i + 1], vs[i + 2]], [vs[i], vs[i + 2], vs[i + 3]]]
                continue
            break
        return tris, slots

    def _texlinks(self):
        """material offset -> first texture name."""
        d = self.d
        self.mat_tex = {}
        self.mat_texs = {}
        mats = group(d, self.secs[8]) if self.secs[8] else []
        self.mat_names = [n for n, _ in mats]
        mat_off = {o: i for i, (_, o) in enumerate(mats)}
        if self.secs[11]:
            for tname, o in group(d, self.secs[11]):
                n = be('I', d, o)[0]
                for k in range(n):
                    mo_, lo_ = be('ii', d, o + 4 + 8 * k)
                    mi = mat_off.get(o + mo_)
                    if mi is not None:
                        self.mat_texs.setdefault(mi, []).append(tname)
        # (a material's colour texture: not its light/reflection map, lm_*)
        for mi, names in self.mat_texs.items():
            col = [n for n in names if not n.lower().startswith('lm_') and 'env' not in n.lower()]
            self.mat_tex[mi] = (col or names)[0]

    # -- posing
    def pose(self, local=None):
        """World matrices of the bones; local: {bone index: 4x4 local matrix} (default: the bind pose)."""
        W = [None] * len(self.bones)
        ssc = getattr(local, 'ssc', ())
        def loc(i):
            b = self.bones[i]
            return local[i] if local and i in local else srt(b['s'], b['r'], b['t'])
        def get(i):
            if W[i] is None:
                b = self.bones[i]
                L = loc(i)
                if b['parent'] < 0:
                    W[i] = L
                elif i in ssc:
                    # segment scale compensate: the parent's scale moves this bone (translation) but does not
                    # scale or turn it (W = parent @ T @ S_parent^-1 @ R S)
                    sp = np.linalg.norm(loc(b['parent'])[:3, :3], axis=0)
                    T = np.eye(4); T[:3, 3] = L[:3, 3]
                    RS = np.eye(4); RS[:3, :3] = L[:3, :3]
                    W[i] = get(b['parent']) @ T @ np.diag([1 / max(v, 1e-6) for v in sp] + [1.0]) @ RS
                else:
                    W[i] = get(b['parent']) @ L
            return W[i]
        for i in range(len(self.bones)):
            get(i)
        return W

    def mesh(self, W):
        """Triangles of the posed model: list of (material, positions (n,3,3), normals, uvs, colors)."""
        skin = [W[i] @ self.bones[i]['inv'] for i in range(len(self.bones))]
        def mtx_of(mid):
            node = self.mtx_node[mid] if mid is not None and mid < len(self.mtx_node) else -1
            if node >= 0:
                # (a vertex bound to one bone is stored in that bone's own space; envelopes are in model space)
                return W[node]
            ws = self.envelopes.get(mid)
            if ws:
                return sum(w * skin[b] for b, w in ws)
            return np.eye(4)
        out = []
        obj_mat = {}
        for mat, obj, bone, _ in self.draw:
            obj_mat.setdefault(obj, (mat, bone))
        for oi, ob in enumerate(self.objects):
            mat, bone = obj_mat.get(oi, (0, 0))
            P = self.pos[ob['vg']] if ob['vg'] >= 0 else None
            N = self.nrm[ob['ng']] if ob['ng'] >= 0 and self.nrm else None
            U = self.uv[ob['tg']] if ob['tg'] >= 0 and self.uv else None
            Cc = self.clr[ob['cg']] if ob['cg'] >= 0 and self.clr else None
            single = None
            if ob['mid'] >= 0:
                # (a singly bound object: its vertices are in its bone's space)
                node = self.mtx_node[ob['mid']]
                single = W[node] if node >= 0 else mtx_of(ob['mid'])
            ps, ns, us, cs = [], [], [], []
            for t in ob['tri']:
                pp, nn, uu, cc = [], [], [], []
                for (m, pi, ni, ci, ti) in t:
                    M = single if single is not None else mtx_of(m)
                    pv = P[pi] if len(P[pi]) == 3 else np.append(P[pi], 0.0)  # (2D positions: z 0)
                    v = M @ np.append(pv, 1.0)
                    pp.append(v[:3])
                    nn.append((M[:3, :3] @ N[ni]) if N is not None and ni is not None else [0, 0, 1])
                    uu.append(U[ti] if U is not None and ti is not None else [0, 0])
                    cc.append(Cc[ci] if Cc is not None and ci is not None else [1, 1, 1, 1])
                ps.append(pp); ns.append(nn); us.append(uu); cs.append(cc)
            out.append((self.mat_tex.get(mat), np.array(ps), np.array(ns), np.array(us), np.array(cs)))
        return out


# ---- CHR0
def _hermite(f, f0, v0, t0, f1, v1, t1):
    if f1 == f0:
        return v0
    s = (f - f0) / (f1 - f0)
    d = f1 - f0
    return (2 * s ** 3 - 3 * s ** 2 + 1) * v0 + (s ** 3 - 2 * s ** 2 + s) * t0 * d + \
           (-2 * s ** 3 + 3 * s ** 2) * v1 + (s ** 3 - s ** 2) * t1 * d


def _track(d, o, fmt, nframes):
    """value(frame) function of a CHR0 keyframe track at o, format fmt (1..6)."""
    if fmt in (1, 2, 3):
        n = be('H', d, o)[0]
        keys = []
        if fmt == 3:
            for k in range(n):
                keys.append(be('3f', d, o + 8 + 12 * k))
        elif fmt == 2:
            step, base = be('ff', d, o + 8)
            for k in range(n):
                fr, v, t = be('HHh', d, o + 16 + 6 * k)
                keys.append((fr / 32.0, base + step * v, t / 256.0))
        else:
            step, base = be('ff', d, o + 8)
            for k in range(n):
                w = be('I', d, o + 16 + 4 * k)[0]
                fr = w >> 24; v = (w >> 12) & 0xFFF; t = w & 0xFFF
                if t & 0x800:
                    t -= 0x1000
                keys.append((float(fr), base + step * v, t / 32.0))
        def val(f):
            if f <= keys[0][0]:
                return keys[0][1]
            for a, b in zip(keys, keys[1:]):
                if a[0] <= f <= b[0]:
                    return _hermite(f, *a, *b)
            return keys[-1][1]
        return val
    if fmt in (4, 5, 6):
        if fmt == 6:
            vals = [be('f', d, o + 4 * k)[0] for k in range(nframes + 1)]
        else:
            step, base = be('ff', d, o)
            sz = 1 if fmt == 4 else 2
            vals = [base + step * (d[o + 8 + k] if sz == 1 else be('H', d, o + 8 + 2 * k)[0]) for k in range(nframes + 1)]
        def val(f):
            i = int(math.floor(f)); fr = f - i
            a = vals[min(i, len(vals) - 1)]; b = vals[min(i + 1, len(vals) - 1)]
            return a + (b - a) * fr
        return val
    return lambda f: 0.0


class _Local(dict):
    def __init__(self):
        super().__init__()
        self.ssc = set()


class Chr0:
    def __init__(self, d, o):
        self.d = d
        ver = be('I', d, o + 8)[0]
        dgo = o + be('i', d, o + 0x10)[0]
        hdr = 0x20 if ver >= 5 else 0x1C   # (v5 has a user data offset before the names)
        self.frames, self.nnodes = be('HH', d, o + hdr)
        self.loop = be('I', d, o + hdr + 4)[0]
        self.nodes = {}
        for name, no in group(d, dgo):
            code = be('I', d, no + 4)[0]
            p = no + 8
            tr = {}
            def comp(key, fixed, fmt):
                nonlocal p
                if fixed:
                    v = be('f', d, p)[0]; tr[key] = (lambda f, v=v: v)
                else:
                    off = be('i', d, p)[0]; tr[key] = _track(d, no + off, fmt, self.frames)
                p += 4
            sfmt, rfmt, tfmt = (code >> 25) & 3, (code >> 27) & 7, (code >> 30) & 3
            if code & (1 << 22):  # scale
                if code & (1 << 4):  # isotropic
                    comp('s', code & (1 << 13), sfmt)
                    tr['sx'] = tr['sy'] = tr['sz'] = tr.pop('s')
                else:
                    for k, bit in (('sx', 13), ('sy', 14), ('sz', 15)):
                        comp(k, code & (1 << bit), sfmt)
            if code & (1 << 23):  # rotation
                for k, bit in (('rx', 16), ('ry', 17), ('rz', 18)):
                    comp(k, code & (1 << bit), rfmt)
            if code & (1 << 24):  # translation
                for k, bit in (('tx', 19), ('ty', 20), ('tz', 21)):
                    comp(k, code & (1 << bit), tfmt)  # (translation: 1-3 = interpolated 4/6/12)
            self.nodes[name] = (code, tr)

    def local(self, model, f):
        out = _Local()
        for name, (code, tr) in self.nodes.items():
            i = model.bone_by_name.get(name)
            if i is None:
                continue
            b = model.bones[i]
            s = [tr[k](f) if k in tr else (1.0 if code & (1 << 3) else b['s'][j]) for j, k in enumerate(('sx', 'sy', 'sz'))]
            r = [tr[k](f) if k in tr else (0.0 if code & (1 << 5) else b['r'][j]) for j, k in enumerate(('rx', 'ry', 'rz'))]
            t = [tr[k](f) if k in tr else (0.0 if code & (1 << 6) else b['t'][j]) for j, k in enumerate(('tx', 'ty', 'tz'))]
            out[i] = srt(s, r, t)
            if code & (1 << 10):  # (ScaleCompensateApply)
                out.ssc.add(i)
        return out
