"""Add RGBA8 textures to a Switch BNTX (nn::gfx ResTextureFile), keeping every texture already in it.

add_textures(bntx_bytes, [(name, PIL.Image RGBA), ...]) -> new bntx bytes

How: the file is rebuilt by inserting bytes at a few places (the texture pointer array, the strings, the
dictionary, the texture infos, the texture data) and moving every pointer listed in its relocation table (_RLT) to
match; the dictionary and the relocation table are written again. New textures are R8G8B8A8_UNORM, one mip level,
block-linear (Tegra) swizzled.
"""
import struct
import sys

sys.path.insert(0, '/home/claude/tools')
import resdic

BRTI_SIZE = 0x2A8


def swizzle_rgba8(img):
    """(swizzled bytes, block height log2) of an RGBA PIL image."""
    w, h = img.size
    bpp = 4
    gobs_h = (h + 7) // 8
    bh = 1
    while bh < 16 and bh < gobs_h:
        bh *= 2
    width_gobs = (w * bpp + 63) // 64
    h_al = (h + 8 * bh - 1) // (8 * bh) * (8 * bh)
    out = bytearray(width_gobs * 512 * bh * (h_al // (8 * bh)))
    px = img.tobytes()
    for y in range(h):
        row = px[y * w * 4:(y + 1) * w * 4]
        gy = (y // (8 * bh)) * 512 * bh * width_gobs + (y % (8 * bh) // 8) * 512
        for xb in range(0, w * 4, 16):  # 16-byte runs stay together in a GOB
            a = gy + (xb // 64) * 512 * bh + ((xb % 64) // 32) * 256 + ((y % 8) // 2) * 64 + ((xb % 32) // 16) * 32 + (y % 2) * 16
            out[a:a + 16] = row[xb:xb + 16].ljust(16, b'\0')
    return bytes(out), bh.bit_length() - 1


def read_relocs(b):
    """[(slot offset, section index)] of every pointer in the relocation table."""
    rlt = struct.unpack_from('<I', b, 0x18)[0]
    nsec = struct.unpack_from('<I', b, rlt + 8)[0]
    secs = [struct.unpack_from('<QIIII', b, rlt + 0x10 + 0x18 * i) for i in range(nsec)]
    ents = rlt + 0x10 + 0x18 * nsec
    slots = []
    for si, (_, _, _, ei, ec) in enumerate(secs):
        for k in range(ei, ei + ec):
            o, sc, oc, pc = struct.unpack_from('<IHBB', b, ents + 8 * k)
            for s in range(sc):
                for j in range(oc):
                    slots.append((o + 8 * (s * (oc + pc) + j), si))
    return secs, slots


def add_textures(b, textures):
    b = bytes(b)
    nx = 0x20
    count = struct.unpack_from('<I', b, nx + 4)[0]
    ptrs = struct.unpack_from('<Q', b, nx + 8)[0]
    brtd = struct.unpack_from('<Q', b, nx + 0x10)[0]
    dic = struct.unpack_from('<Q', b, nx + 0x18)[0]
    rlt = struct.unpack_from('<I', b, 0x18)[0]
    strb = struct.unpack_from('<H', b, 0x16)[0]
    infos = [struct.unpack_from('<Q', b, ptrs + 8 * i)[0] for i in range(count)]
    last_info_end = infos[-1] + BRTI_SIZE
    brtd_size = struct.unpack_from('<Q', b, brtd + 8)[0]
    data_end = brtd + brtd_size
    secs, slots = read_relocs(b)
    n_new = len(textures)

    def sget(ptr):
        l = struct.unpack_from('<H', b, ptr)[0]
        return b[ptr + 2:ptr + 2 + l]

    old_nodes = count + 1
    # ---- the pieces to insert (at old offsets), each (at, bytes)
    # 1. texture pointer array: n_new slots (filled later)
    ins_ptrs = (ptrs + 8 * count, bytearray(8 * n_new))
    # 2. strings: appended where the dictionary starts
    strs = bytearray()
    str_rel = []
    for name, _ in textures:
        nb = name.encode()
        str_rel.append(len(strs))
        e = struct.pack('<H', len(nb)) + nb + b'\0'
        strs += e + b'\0' * ((-len(e)) % 4)
    strs += b'\0' * ((-len(strs)) % 8)
    ins_strs = (dic, strs)
    # 3. dictionary: n_new more nodes, at its end
    dic_end = dic + 8 + 16 * old_nodes
    ins_dic = (dic_end, bytearray(16 * n_new))
    # 4. texture infos after the last one, padded so the texture data keeps its 0x1000 alignment
    infos_blob = bytearray(BRTI_SIZE * n_new)
    pad = (-(len(infos_blob) + len(strs) + 16 * n_new + 8 * n_new)) % 0x1000
    ins_infos = (last_info_end, infos_blob + bytearray(pad))
    # 5. texture data at the end of the data block
    datas = []
    blob = bytearray()
    for name, img in textures:
        sw, bhl = swizzle_rgba8(img.convert('RGBA'))
        blob += b'\0' * ((-(data_end + len(blob))) % 0x200)
        datas.append((len(blob), len(sw), bhl, img.size))
        blob += sw
    blob += b'\0' * ((-(data_end + len(blob))) % 0x1000)
    ins_data = (data_end, blob)
    inserts = sorted([ins_ptrs, ins_strs, ins_dic, ins_infos, ins_data], key=lambda x: x[0])

    def m(o):  # old offset -> new offset (offsets at an insertion point move past it)
        return o + sum(len(blob_) for at, blob_ in inserts if at <= o)

    def m_end(o):  # an end offset: inserts exactly at it stay after
        return o + sum(len(blob_) for at, blob_ in inserts if at < o)

    # ---- assemble
    out = bytearray()
    prev = 0
    for at, blob_ in inserts:
        out += b[prev:at] + blob_
        prev = at
    out += b[prev:rlt]  # (the old relocation table is dropped: written again below)

    # ---- move every pointer
    new_slots = []
    for so, si in slots:
        v = struct.unpack_from('<Q', b, so)[0]
        struct.pack_into('<Q', out, m(so), m(v) if v else 0)
        new_slots.append((m(so), si))

    # header fields
    struct.pack_into('<I', out, 0x10, m(struct.unpack_from('<I', b, 0x10)[0]))
    struct.pack_into('<H', out, 0x16, m(strb))
    struct.pack_into('<I', out, nx + 4, count + n_new)
    # strings block: count and sizes (it runs up to the first texture info)
    s_new = m(strb)
    struct.pack_into('<I', out, s_new + 0x10, struct.unpack_from('<I', b, strb + 0x10)[0] + n_new)
    first_info_new = m(infos[0])
    struct.pack_into('<I', out, s_new + 4, first_info_new - s_new)
    struct.pack_into('<I', out, s_new + 8, first_info_new - s_new)
    str_new_at = m_end(dic)  # (an insert starts where m_end puts its insertion point)

    # new texture infos: copies of the first one, changed
    tmpl = b[infos[0]:infos[0] + BRTI_SIZE]
    infos_new_at = m_end(last_info_end)
    brtd_new = m(brtd)
    data_new_at = m_end(data_end)
    all_names = [sget(struct.unpack_from('<Q', b, i + 0x60)[0]) for i in infos]
    name_ptrs = [m(struct.unpack_from('<Q', b, i + 0x60)[0]) for i in infos]
    for k, ((name, img), (doff, dsize, bhl, (w, h))) in enumerate(zip(textures, datas)):
        at = infos_new_at + BRTI_SIZE * k
        t = bytearray(tmpl)
        struct.pack_into('<I', t, 4, BRTI_SIZE)
        struct.pack_into('<H', t, 0x16, 1)                        # mip levels
        struct.pack_into('<I', t, 0x1C, 0x0B01)                   # R8G8B8A8_UNORM
        struct.pack_into('<IIIII', t, 0x24, w, h, 1, 1, bhl)      # width, height, depth, array, block height log2
        struct.pack_into('<I', t, 0x50, dsize)                    # image size
        struct.pack_into('<I', t, 0x54, 0x200)                    # alignment
        t[0x58:0x5C] = bytes([2, 3, 4, 5])                        # channels: R G B A
        struct.pack_into('<Q', t, 0x60, str_new_at + str_rel[k])  # name
        struct.pack_into('<Q', t, 0x68, nx)                       # parent
        struct.pack_into('<Q', t, 0x70, at + 0x2A0)               # its mip pointer array
        struct.pack_into('<Q', t, 0x80, at + 0xA0)                # texture (runtime area)
        struct.pack_into('<Q', t, 0x88, at + 0x1A0)               # texture view (runtime area)
        struct.pack_into('<Q', t, 0x2A0, data_new_at + doff)      # mip 0's data
        out[at:at + BRTI_SIZE] = t
        for off, si in ((0x60, 0), (0x68, 0), (0x70, 0), (0x80, 0), (0x88, 0), (0x2A0, 1)):
            new_slots.append((at + off, si))
        struct.pack_into('<Q', out, m(ptrs) + 8 * (count + k), at)  # the texture pointer array
        new_slots.append((m(ptrs) + 8 * (count + k), 0))
        all_names.append(name.encode())
        name_ptrs.append(str_new_at + str_rel[k])
    # the last old info now leads to the first new one, the last new one to the data block
    struct.pack_into('<I', out, m(infos[-1]) + 4, infos_new_at - m(infos[-1]))
    struct.pack_into('<I', out, infos_new_at + BRTI_SIZE * (n_new - 1) + 4,
                     brtd_new - (infos_new_at + BRTI_SIZE * (n_new - 1)))
    # data block size
    struct.pack_into('<Q', out, brtd_new + 8, brtd_size + len(blob))

    # dictionary, written again for all names
    d_new = m(dic)
    root_key = struct.unpack_from('<Q', b, dic + 8 + 8)[0]
    nodes = resdic.build(all_names)
    struct.pack_into('<i', out, d_new + 4, len(nodes) - 1)
    dic_slots = {d_new + 8 + 16 * k + 8 for k in range(len(nodes))}
    new_slots = [(so, si) for so, si in new_slots if so not in dic_slots]
    for k, (ref, l, r, key) in enumerate(nodes):
        kp = m(root_key) if k == 0 else name_ptrs[all_names.index(key)]
        struct.pack_into('<iHHQ', out, d_new + 8 + 16 * k, ref, l, r, kp)
        new_slots.append((d_new + 8 + 16 * k + 8, 0))
    assert all(resdic.find(nodes, n) == i for i, n in enumerate(all_names))

    # ---- relocation table: one entry per pointer, sections as before (moved)
    rlt_new = len(out)
    sec_new = []
    for si, (ptr, off, size, _, _) in enumerate(secs):
        end = m_end(off + size)
        if off + size == last_info_end:  # (the section of the infos takes the new ones too)
            end = infos_new_at + BRTI_SIZE * n_new
        sec_new.append((m(off), end - m(off)))
    entries = []
    rows = []
    for si in range(len(secs)):
        mine = sorted(so for so, s in new_slots if s == si)
        rows.append((len(entries), len(mine)))
        entries += mine
    out += b'_RLT' + struct.pack('<III', rlt_new, len(secs), 0)
    for si, ((off, size), (ei, ec)) in enumerate(zip(sec_new, rows)):
        out += struct.pack('<QIIII', 0, off, size, ei, ec)
    for so in entries:
        out += struct.pack('<IHBB', so, 1, 1, 0)
    struct.pack_into('<I', out, 0x18, rlt_new)
    struct.pack_into('<I', out, 0x1C, len(out))
    return bytes(out)


def read_texture_names(b):
    count = struct.unpack_from('<I', b, 0x24)[0]
    ptrs = struct.unpack_from('<Q', b, 0x28)[0]
    out = []
    for i in range(count):
        info = struct.unpack_from('<Q', b, ptrs + 8 * i)[0]
        np_ = struct.unpack_from('<Q', b, info + 0x60)[0]
        l = struct.unpack_from('<H', b, np_)[0]
        out.append(b[np_ + 2:np_ + 2 + l].decode())
    return out


def read_rgba8(b, index=0):
    """(PIL image, info) of texture `index` of a BNTX, R8G8B8A8 (unorm or srgb), block-linear, mip 0."""
    from PIL import Image
    ptrs = struct.unpack_from('<Q', b, 0x28)[0]
    info = struct.unpack_from('<Q', b, ptrs + 8 * index)[0]
    fmt, _, w, h = struct.unpack_from('<IIII', b, info + 0x1C)
    bhl = struct.unpack_from('<I', b, info + 0x34)[0]
    mip = struct.unpack_from('<Q', b, struct.unpack_from('<Q', b, info + 0x70)[0])[0]
    assert fmt >> 8 == 0x0B, hex(fmt)
    bh = 1 << bhl
    width_gobs = (w * 4 + 63) // 64
    out = bytearray(w * h * 4)
    for y in range(h):
        gy = (y // (8 * bh)) * 512 * bh * width_gobs + (y % (8 * bh) // 8) * 512
        for xb in range(0, w * 4, 16):
            a = mip + gy + (xb // 64) * 512 * bh + ((xb % 64) // 32) * 256 + ((y % 8) // 2) * 64 + ((xb % 32) // 16) * 32 + (y % 2) * 16
            out[y * w * 4 + xb:y * w * 4 + xb + 16] = b[a:a + 16]
    return Image.frombytes('RGBA', (w, h), bytes(out)), dict(fmt=fmt, w=w, h=h, bhl=bhl, info=info, mip=mip)
