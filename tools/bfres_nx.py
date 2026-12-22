"""Just enough of a Switch BFRES (v0.9) reader/writer to replace a shape's vertices and indices in place (no change
in the file's size or layout): models, shapes, vertex buffers and attributes, meshes, skeletons.

Layout notes (worked out on SMM2's WU_Player_MarioMdl, 2026-12-20):
  header +0x28 model array (FMDL, 0x78 each), +0x980 (offset from header field 0xb0) memory pool info:
    u32 flags, u32 size, u64 offset -> the buffer data (vertex and index buffers)
  FMDL +0x08 name, +0x18 FSKL, +0x20 FVTX array, +0x28 FSHP array (0x60 each), +0x38 FMAT array,
       +0x68 u16 vertex buffer count, shape count, material count
  FVTX +0x08 attribute array (0x10: u64 name, u32 format, u16 offset, u16 buffer), +0x30 buffer info array
       (0x10: u32 size), +0x38 stride array (0x10: u32 stride), +0x48 u32 data offset in the pool,
       +0x4c u8 attribute count, u8 buffer count, +0x50 u32 vertex count, +0x54 u8 skin count;
       buffers follow each other from the data offset, each aligned to 8
  FSHP +0x08 name, +0x10 FVTX, +0x18 mesh array, +0x20 skin bone index list, +0x38 bounding boxes,
       +0x40 bounding spheres, +0x58 u16 bone index?, u8 skin count ...
  mesh +0x00 sub-mesh array (u32 offset, u32 count), +0x18 index buffer size info (u32 size),
       +0x20 u32 index data offset in the pool, +0x24 u32 primitive (3 triangles), +0x28 u32 format (1 u16),
       +0x2c u32 index count, +0x30 u32 first vertex, +0x34 u16 sub-mesh count
  FSKL +0x10 bone array (0x60 each: u64 name, ..., +0x28 u16 index, i16 parent, i16 smooth index,
       i16 rigid index; +0x38 scale, +0x44 rotation (quaternion), +0x54 translation), +0x18 smooth
       matrix -> bone list (u16), +0x20 inverse bind matrices, +0x38 u16 bone count, u16 smooth count"""
import struct
import numpy as np


class Bfres:
    def __init__(self, data):
        self.b = bytearray(data)
        pi = struct.unpack_from('<Q', self.b, 0xb0)[0] or 0x980  # (the memory pool info: its place is in the header)
        flags, size, off = struct.unpack_from('<IIQ', self.b, pi)
        self.pool = off
        self.pool_size = size

    def name(self, off):
        n = struct.unpack_from('<H', self.b, off)[0]
        return self.b[off + 2:off + 2 + n].decode()

    def q(self, off):
        return struct.unpack_from('<Q', self.b, off)[0]

    def models(self):
        arr = self.q(0x28)
        out = {}
        o = arr
        while self.b[o:o + 4] == b'FMDL':
            out[self.name(self.q(o + 8))] = o
            o += 0x78
        return out

    def shapes(self, fmdl):
        arr = self.q(fmdl + 0x28)
        n = struct.unpack_from('<H', self.b, fmdl + 0x6A)[0]
        return {self.name(self.q(arr + 0x60 * i + 8)): arr + 0x60 * i for i in range(n)}

    def fvtx(self, fshp):
        v = self.q(fshp + 0x10)
        attrs = {}
        na = self.b[v + 0x4C]
        for i in range(na):
            e = self.q(v + 8) + 0x10 * i
            fmt, off, buf = struct.unpack_from('<IHH', self.b, e + 8)
            attrs[self.name(self.q(e))] = (fmt, off, buf)
        nb = self.b[v + 0x4D]
        sizes = [struct.unpack_from('<I', self.b, self.q(v + 0x30) + 0x10 * i)[0] for i in range(nb)]
        strides = [struct.unpack_from('<I', self.b, self.q(v + 0x38) + 0x10 * i)[0] for i in range(nb)]
        start = self.pool + struct.unpack_from('<I', self.b, v + 0x48)[0]
        offs = []
        for s in sizes:
            offs.append(start)
            start += (s + 7) // 8 * 8
        count = struct.unpack_from('<I', self.b, v + 0x50)[0]
        return dict(off=v, attrs=attrs, sizes=sizes, strides=strides, bufs=offs, count=count, skin=self.b[v + 0x54])

    def mesh(self, fshp):
        m = self.q(fshp + 0x18)
        ioff, prim, fmt, cnt, first = struct.unpack_from('<IIIII', self.b, m + 0x20)
        return dict(off=m, data=self.pool + ioff, prim=prim, fmt=fmt, count=cnt, first=first,
                    sub=self.q(m), size_info=self.q(m + 0x18))

    def bones(self, fmdl):
        sk = self.q(fmdl + 0x18)
        n, ns = struct.unpack_from('<HH', self.b, sk + 0x38)
        arr = self.q(sk + 0x10)
        out = []
        for i in range(n):
            e = arr + 0x60 * i
            idx, par, sm, rg = struct.unpack_from('<Hhhh', self.b, e + 0x28)
            out.append(dict(name=self.name(self.q(e)), parent=par, smooth=sm, rigid=rg))
        return out

    # ---- reading a shape's vertices
    def read_attr(self, fv, name, count=None):
        fmt, off, buf = fv['attrs'][name]
        n = fv['count'] if count is None else count
        st = fv['strides'][buf]
        base = fv['bufs'][buf] + off
        raw = np.frombuffer(bytes(self.b[base:base + st * n]), np.uint8).reshape(n, st)
        return fmt, raw

    # (attribute formats: high byte the layout, low byte the type: 01 unorm, 02 snorm, 03 uint, 04 sint, 05 float)
    LAYOUT = {0x02: (1, 1), 0x09: (2, 1), 0x0b: (4, 1), 0x0e: (3, None), 0x12: (2, 2), 0x15: (4, 2), 0x17: (2, 4),
              0x18: (3, 4), 0x19: (4, 4)}

    @classmethod
    def decode(cls, fmt, raw):
        lay, ty = fmt >> 8, fmt & 0xFF
        if lay == 0x0e:
            w = raw[:, :4].copy().view('<u4').reshape(-1)
            out = []
            for k in range(3):
                v = ((w >> (10 * k)) & 0x3FF).astype(np.int64)
                if ty == 2:
                    v = np.where(v >= 512, v - 1024, v)
                    out.append(v / 511.0)
                else:
                    out.append(v / 1023.0)
            return np.stack(out, 1)
        n, sz = cls.LAYOUT[lay]
        dt = {(1, 1): 'u1', (1, 2): 'i1', (1, 3): 'u1', (1, 4): 'i1', (2, 1): '<u2', (2, 2): '<i2', (2, 3): '<u2',
              (2, 4): '<i2', (2, 5): '<f2', (4, 3): '<u4', (4, 4): '<i4', (4, 5): '<f4'}[(sz, ty)]
        v = raw[:, :n * sz].copy().view(dt).reshape(-1, n)
        if ty == 1:
            return v / float(np.iinfo(dt).max)
        if ty == 2:
            return v / float(np.iinfo(dt).max)
        return v.astype(np.float64) if ty == 5 else v.astype(np.int64)

    @classmethod
    def encode(cls, fmt, vals):
        vals = np.asarray(vals, np.float64)
        lay, ty = fmt >> 8, fmt & 0xFF
        if lay == 0x0e:
            if ty == 2:
                v = np.clip(np.round(vals[:, :3] * 511), -511, 511).astype(np.int64) & 0x3FF
            else:
                v = np.clip(np.round(vals[:, :3] * 1023), 0, 1023).astype(np.int64)
            w = v[:, 0] | (v[:, 1] << 10) | (v[:, 2] << 20)
            return w.astype('<u4').tobytes(), 4
        n, sz = cls.LAYOUT[lay]
        dt = {(1, 1): 'u1', (1, 2): 'i1', (1, 3): 'u1', (1, 4): 'i1', (2, 1): '<u2', (2, 2): '<i2', (2, 3): '<u2',
              (2, 4): '<i2', (2, 5): '<f2', (4, 3): '<u4', (4, 4): '<i4', (4, 5): '<f4'}[(sz, ty)]
        v = np.zeros((len(vals), n))
        v[:, :min(n, vals.shape[1])] = vals[:, :n]
        if ty in (1, 2):
            mx = float(np.iinfo(dt).max)
            v = np.clip(np.round(v * mx), -mx if ty == 2 else 0, mx)
        return v.astype(dt).tobytes(), n * sz

    # ---- writing a shape again, in place
    def write_shape(self, fshp, attrs, idx):
        """attrs: {attribute name: values (n rows)}; idx: triangle indices. The new vertices and indices must fit in
        the shape's own buffers; what is left of them is zeroed. Bounding boxes and spheres are set again."""
        fv = self.fvtx(fshp)
        n = len(next(iter(attrs.values())))
        for name, (fmt, off, buf) in fv['attrs'].items():
            st = fv['strides'][buf]
            if n * st > fv['sizes'][buf]:
                raise ValueError('%s: %d vertices do not fit (%d)' % (name, n, fv['sizes'][buf] // st))
            vals = attrs.get(name)
            if vals is None:  # (an attribute the caller did not give: a second UV set gets the first one's, else 0)
                vals = attrs['_u0'] if name.startswith('_u') and '_u0' in attrs else \
                    (np.ones((n, 4)) if name.startswith('_c') else np.zeros((n, 4)))
            data, sz = self.encode(fmt, vals)
            base = fv['bufs'][buf]
            if st == sz and off == 0:
                self.b[base:base + n * st] = data
            else:  # (interleaved: one attribute at a time)
                for i in range(n):
                    self.b[base + i * st + off:base + i * st + off + sz] = data[i * sz:(i + 1) * sz]
            if off == 0:
                self.b[base + n * st:base + fv['sizes'][buf]] = bytes(fv['sizes'][buf] - n * st)
        struct.pack_into('<I', self.b, fv['off'] + 0x50, n)
        me = self.mesh(fshp)
        idx = np.asarray(idx, '<u2').reshape(-1)
        isz = struct.unpack_from('<I', self.b, me['size_info'])[0]
        if len(idx) * 2 > isz:
            raise ValueError('%d indices do not fit (%d)' % (len(idx), isz // 2))
        self.b[me['data']:me['data'] + len(idx) * 2] = idx.tobytes()
        self.b[me['data'] + len(idx) * 2:me['data'] + isz] = bytes(isz - len(idx) * 2)
        struct.pack_into('<I', self.b, me['off'] + 0x2C, len(idx))
        nsub = struct.unpack_from('<H', self.b, me['off'] + 0x34)[0]
        for k in range(nsub):  # (one sub-mesh with everything; any others empty)
            struct.pack_into('<II', self.b, me['sub'] + 8 * k, 0, len(idx) if k == 0 else 0)
        P = np.asarray(attrs['_p0'], np.float64)
        lo, hi = P.min(0), P.max(0)
        c, ext = (lo + hi) / 2, (hi - lo) / 2
        bb = self.q(fshp + 0x38)
        nbb = nsub + 1
        for k in range(nbb):
            struct.pack_into('<6f', self.b, bb + 0x18 * k, *c, *ext)
        bs = self.q(fshp + 0x40)
        r = float(np.linalg.norm(ext))
        for k in range(nbb):
            if struct.unpack_from('<f', self.b, bs + 4 * k)[0] > 0:
                struct.pack_into('<f', self.b, bs + 4 * k, r)
