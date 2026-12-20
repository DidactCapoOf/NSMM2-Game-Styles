import struct
def sarc(d):
    e = '<' if d[6:8] == b'\xff\xfe' else '>'
    sfat = struct.unpack_from(e + 'H', d, 4)[0]
    n = struct.unpack_from(e + 'H', d, sfat + 6)[0]
    nb = sfat + 12 + n * 16 + 8
    data = struct.unpack_from(e + 'I', d, 0xC)[0]
    out = {}
    for i in range(n):
        h, attr, s, en = struct.unpack_from(e + 'IIII', d, sfat + 12 + 16 * i)
        no = nb + (attr & 0xffff) * 4
        out[d[no:d.index(b'\0', no)].decode()] = d[data + s:data + en]
    return out


def sarc_rebuild(orig, files):
    """Rebuild a SARC with the same entries (names, hashes, order) as orig but the data of `files` (name -> bytes).
    Each file keeps the alignment its original offset had (largest power of two dividing it, up to 0x2000)."""
    e = '<' if orig[6:8] == b'\xff\xfe' else '>'
    sfat = struct.unpack_from(e + 'H', orig, 4)[0]
    n = struct.unpack_from(e + 'H', orig, sfat + 6)[0]
    nb = sfat + 12 + n * 16 + 8
    data_old = struct.unpack_from(e + 'I', orig, 0xC)[0]
    entries = []
    for i in range(n):
        h, attr, s, en = struct.unpack_from(e + 'IIII', orig, sfat + 12 + 16 * i)
        no = nb + (attr & 0xffff) * 4
        name = orig[no:orig.index(b'\0', no)].decode()
        a = data_old + s
        align = 1
        while align < 0x2000 and a % (align * 2) == 0:
            align *= 2
        entries.append((h, attr, name, max(align, 4)))
    head = bytearray(orig[:data_old])
    maxalign = max(a for *_, a in entries)
    data_start = (len(head) + maxalign - 1) // maxalign * maxalign
    head += b'\0' * (data_start - len(head))
    body = bytearray()
    for i, (h, attr, name, align) in enumerate(entries):
        while (data_start + len(body)) % align:
            body.append(0)
        s = len(body)
        body += files[name]
        struct.pack_into(e + 'IIII', head, sfat + 12 + 16 * i, h, attr, s, len(body))
    struct.pack_into(e + 'I', head, 0xC, data_start)
    out = bytes(head) + bytes(body)
    out = bytearray(out)
    struct.pack_into(e + 'I', out, 8, len(out))
    return bytes(out)


def sarc_build(orig, files, new_align=0x80):
    """A SARC like orig (endianness, hash key, the old files' alignment) holding `files` (name -> bytes), new names
    included: entries sorted by name hash, names in the SFNT table."""
    e = '<' if orig[6:8] == b'\xff\xfe' else '>'
    sfat = struct.unpack_from(e + 'H', orig, 4)[0]
    n = struct.unpack_from(e + 'H', orig, sfat + 6)[0]
    key = struct.unpack_from(e + 'I', orig, sfat + 8)[0]
    nb = sfat + 12 + n * 16 + 8
    data_old = struct.unpack_from(e + 'I', orig, 0xC)[0]
    align_of = {}
    for i in range(n):
        h, attr, s, en = struct.unpack_from(e + 'IIII', orig, sfat + 12 + 16 * i)
        no = nb + (attr & 0xffff) * 4
        a = data_old + s
        al = 1
        while al < 0x2000 and a % (al * 2) == 0:
            al *= 2
        align_of[orig[no:orig.index(b'\0', no)].decode()] = max(al, 4)
    def hsh(name):
        v = 0
        for ch in name.encode():
            v = (v * key + (ch if ch < 128 else ch - 256)) & 0xFFFFFFFF
        return v
    names = sorted(files, key=hsh)
    sfnt = bytearray()
    noff = {}
    for nm in names:
        noff[nm] = len(sfnt)
        sfnt += nm.encode() + b'\0'
        sfnt += b'\0' * ((-len(sfnt)) % 4)
    hdr = bytearray(0x14)
    hdr[0:4] = b'SARC'
    struct.pack_into(e + 'H', hdr, 4, 0x14)
    hdr[6:8] = orig[6:8]
    struct.pack_into(e + 'H', hdr, 0x10, struct.unpack_from(e + 'H', orig, 0x10)[0])
    fat = bytearray(b'SFAT' + struct.pack(e + 'HHI', 0xC, len(names), key))
    fat += b'\0' * (16 * len(names))
    fnt = bytearray(b'SFNT' + struct.pack(e + 'HH', 8, 0)) + sfnt
    head = hdr + fat + fnt
    maxal = max([align_of.get(nm, new_align) for nm in names] + [4])
    data_start = (len(head) + maxal - 1) // maxal * maxal
    head += b'\0' * (data_start - len(head))
    body = bytearray()
    for i, nm in enumerate(names):
        al = align_of.get(nm, new_align)
        while (data_start + len(body)) % al:
            body.append(0)
        s = len(body)
        body += files[nm]
        struct.pack_into(e + 'IIII', head, 0x14 + 12 + 16 * i, hsh(nm), 0x01000000 | (noff[nm] // 4), s, len(body))
    struct.pack_into(e + 'I', head, 0xC, data_start)
    out = bytearray(head + body)
    struct.pack_into(e + 'I', out, 8, len(out))
    return bytes(out)
