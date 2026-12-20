"""Minimal BFLYT reader: the pane tree with names, kinds, positions and sizes."""
import struct

def sections(d):
    e = '<' if d[4:6] == b'\xff\xfe' else '>'
    hs = struct.unpack_from(e + 'H', d, 6)[0]
    n = struct.unpack_from(e + 'H', d, 0x10)[0]
    o = hs
    out = []
    for _ in range(n):
        magic = d[o:o + 4]; size = struct.unpack_from(e + 'I', d, o + 4)[0]
        out.append((magic, o, size)); o += size
    return e, out

def pane_info(d, e, o):
    name = d[o + 0x0C:o + 0x24].split(b'\0')[0].decode()
    tx, ty, tz = struct.unpack_from(e + '3f', d, o + 0x2C)
    sx, sy = struct.unpack_from(e + '2f', d, o + 0x44)
    w, h = struct.unpack_from(e + '2f', d, o + 0x4C)
    return name, (tx, ty), (w, h), (sx, sy)

def tree(d):
    e, secs = sections(d)
    depth = 0; out = []
    for magic, o, size in secs:
        if magic == b'pas1': depth += 1
        elif magic == b'pae1': depth -= 1
        elif magic in (b'pan1', b'pic1', b'txt1', b'prt1', b'bnd1', b'wnd1', b'scr1', b'ali1'):
            name, t, wh, sc = pane_info(d, e, o)
            extra = ''
            if magic == b'prt1':
                # part pane: its layout name after the property table
                np = struct.unpack_from(e + 'I', d, o + 0x54)[0]
                lay = d[o + 0x68 + np * 0x28: o + 0x68 + np * 0x28 + 64].split(b'\0')[0]
                extra = ' layout=' + lay.decode('latin1', 'replace')
            out.append((depth, magic.decode(), name, t, wh, o, size, extra))
    return out
