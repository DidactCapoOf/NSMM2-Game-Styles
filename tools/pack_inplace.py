"""A pack (SARC) with some entries replaced but the exact layout of the original: each new entry, zstd-compressed,
goes in the original entry's place and is padded with a zstd skippable frame. The game reads WU_Model.pack once at
boot and keeps it in memory, so the estilos mod switches models by writing the changed bytes over that copy
(texpatch.py records); the layout must not move for that."""
import struct
import zstandard

SKIP = 0x184D2A50


def pad(c, size):
    left = size - len(c)
    if left == 0:
        return c
    if left < 8:
        return None
    return c + struct.pack('<II', SKIP, left - 8) + bytes(left - 8)


def entries(pack):
    """name -> (start, end) of each entry's data in the file."""
    assert pack[:4] == b'SARC'
    hdr = struct.unpack_from('<H', pack, 4)[0]
    data0 = struct.unpack_from('<I', pack, 0xC)[0]
    sfat = hdr
    n = struct.unpack_from('<H', pack, sfat + 6)[0]
    sfnt = sfat + 0xC + 0x10 * n
    names0 = sfnt + 8
    out = {}
    for i in range(n):
        h, attr, b, e = struct.unpack_from('<IIII', pack, sfat + 0xC + 0x10 * i)
        no = names0 + (attr & 0xFFFF) * 4
        name = pack[no:pack.index(b'\0', no)].decode()
        out[name] = (data0 + b, data0 + e)
    return out


def build(orig, new_raw, levels=(22, 19, 21, 20, 18)):
    """orig: the original pack; new_raw: {name: decompressed new contents}. -> (pack bytes, [names that fit],
    [names that did not])"""
    out = bytearray(orig)
    ent = entries(orig)
    ok, bad = [], []
    for name, raw in new_raw.items():
        s, e = ent[name]
        slot = None
        for lv in levels:
            c = zstandard.ZstdCompressor(level=lv).compress(raw)
            slot = pad(c, e - s)
            if slot is not None:
                break
        if slot is None:
            bad.append(name); continue
        out[s:e] = slot
        ok.append(name)
    return bytes(out), ok, bad
