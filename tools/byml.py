"""Minimal BYML (little endian, v2-v4) reader -> python objects."""
import struct
def load(d):
    assert d[:2] == b'YB', d[:2]
    ver, hk, st, root = struct.unpack_from('<HIII', d, 2)
    def strtab(off):
        if not off: return []
        n = struct.unpack_from('<I', d, off)[0] >> 8
        offs = struct.unpack_from('<%dI' % (n + 1), d, off + 4)
        return [d[off + offs[i]:d.index(b'\0', off + offs[i])].decode('utf8', 'replace') for i in range(n)]
    keys, strs = strtab(hk), strtab(st)
    def node(t, v):
        if t == 0xA0: return strs[v]
        if t == 0xD0: return bool(v)
        if t == 0xD1: return struct.unpack('<i', struct.pack('<I', v))[0]
        if t == 0xD2: return struct.unpack('<f', struct.pack('<I', v))[0]
        if t == 0xD3: return v
        if t == 0xD4: return struct.unpack_from('<q', d, v)[0]
        if t == 0xD5: return struct.unpack_from('<Q', d, v)[0]
        if t == 0xD6: return struct.unpack_from('<d', d, v)[0]
        if t == 0xFF: return None
        if t in (0xC0, 0xC1): return container(v)
        return ('?', hex(t), v)
    def container(off):
        t = d[off]; n = struct.unpack_from('<I', d, off)[0] >> 8
        if t == 0xC0:
            types = d[off + 4:off + 4 + n]
            vo = off + 4 + ((n + 3) & ~3)
            return [node(types[i], struct.unpack_from('<I', d, vo + 4 * i)[0]) for i in range(n)]
        if t == 0xC1:
            out = {}
            for i in range(n):
                e = off + 4 + 8 * i
                k = struct.unpack_from('<I', d, e)[0] & 0xFFFFFF
                out[keys[k]] = node(d[e + 3], struct.unpack_from('<I', d, e + 4)[0])
            return out
        raise ValueError(hex(t))
    return container(root) if root else None
