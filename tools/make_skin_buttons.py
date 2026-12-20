"""Add two game style buttons (L_SkinListBtn_05 / _06) to Extra Game Styles in Edit_LeftParts_00, and make room.

Input: the player's own romfs/Pack/LayoutEdit.pack. Output: a LayoutEdit.pack for mods/<id>/romfs/Pack/.
The rows move up a little so a second extra row fits the window's clip (N_Scissor_00 ends 241 px below the content):
  normal rows +30, the "Extra Game Styles" header +50, the extra rows +70.
"""
import struct
import sys

sys.path.insert(0, '/home/claude/tools')
from bflyt import sections, pane_info
from sarc import sarc, sarc_rebuild
from yaz0 import yaz0, yaz0_store
import bntx_add
from PIL import Image, ImageDraw

ROW = 89.0
MOVE = {'L_SkinListBtn_00': 30, 'L_SkinListBtn_01': 30, 'L_SkinListBtn_02': 30, 'L_SkinListBtn_03': 30,
        'P_Skin_00': 50, 'L_SkinListBtn_04': 70}
NEW = [('L_SkinListBtn_05', 111.0, -289.0 + 70, 'New Super Mario Bros. Wii', 'NSMB_LogoWii_00^c'),
       ('L_SkinListBtn_06', -52.0, -289.0 + 70 - ROW, 'New Super Mario Bros. DS', 'NSMB_LogoDS_00^c')]
LOGO_W, LOGO_H = 120.0, 64.0   # the button's picture area (P_Sample_00 of Edit_SkinListBtn_00)
TEX_W, TEX_H = 480, 256


def logo_texture(path, cover=False):
    """The logo on its own background, the button's shape (rounded corners), TEX_W x TEX_H."""
    im = Image.open(path).convert('RGBA')
    bg = im.getpixel((2, 2))
    canvas = Image.new('RGBA', (TEX_W, TEX_H), bg)
    s_ = (max if cover else min)(TEX_W / im.width, TEX_H / im.height) * (1.0 if cover else 0.92)
    r = im.resize((max(1, round(im.width * s_)), max(1, round(im.height * s_))), Image.LANCZOS)
    canvas.alpha_composite(r, ((TEX_W - r.width) // 2, (TEX_H - r.height) // 2))
    mask = Image.new('L', (TEX_W, TEX_H), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, TEX_W - 1, TEX_H - 1], radius=TEX_H // 8, fill=255)
    canvas.putalpha(mask)
    return canvas


def set_balloon_text(p, e, text):
    """The part pane p (prt1 bytes): its T_Balloon_00 override gets `text`. The new string goes at the end of that
    override's txt1 (its old one stays, unused), so only offsets after it within the part move."""
    p = bytearray(p)
    np_ = struct.unpack_from(e + 'I', p, 0x54)[0]
    props = [0x60 + k * 0x28 for k in range(np_)]
    tgt = next(q for q in props if p[q:q + 24].split(b'\0')[0] == b'T_Balloon_00')
    t = struct.unpack_from(e + 'I', p, tgt + 28)[0]
    tsize = struct.unpack_from(e + 'I', p, t + 4)[0]
    enc = text.encode('utf-16-le') + b'\0\0'
    pad = (-len(enc)) % 4
    add = enc + b'\0' * pad
    ins = t + tsize
    for q in props:  # offsets after the override move
        for k in range(3):
            v = struct.unpack_from(e + 'I', p, q + 28 + 4 * k)[0]
            if v >= ins:
                struct.pack_into(e + 'I', p, q + 28 + 4 * k, v + len(add))
    p = p[:ins] + add + p[ins:]
    struct.pack_into(e + 'I', p, t + 4, tsize + len(add))            # the override's size
    struct.pack_into(e + 'HH', p, t + 0x54, len(enc), len(enc))     # text buffer / string bytes
    struct.pack_into(e + 'I', p, t + 0x64, tsize)                   # text offset (from the txt1's start)
    struct.pack_into(e + 'I', p, 4, len(p))                         # the part pane's size
    return bytes(p)


def rebuild_list_section(d, e, off, size, items, rel_to_offsets):
    """txl1 (names, offsets from the offset table) or mat1 (blobs, offsets from the section start)."""
    magic = d[off:off + 4]
    n = len(items)
    head = 12 + 4 * n
    body = bytearray()
    offs = []
    for it in items:
        offs.append((head - 12 if rel_to_offsets else head) + len(body))
        body += it
    sec = bytearray(magic + b'\0' * 4 + struct.pack(e + 'HH', n, 0))
    sec += struct.pack(e + '%dI' % n, *offs) + body
    sec += b'\0' * ((-len(sec)) % 4)
    struct.pack_into(e + 'I', sec, 4, len(sec))
    return bytes(sec)


def edit_flyt(d):
    e, secs = sections(d)
    d = bytearray(d)
    src = None
    for i, (m, o, s) in enumerate(secs):
        if m in (b'pan1', b'pic1', b'prt1', b'txt1', b'wnd1'):
            name = pane_info(d, e, o)[0]
            if name in MOVE:
                ty = struct.unpack_from(e + 'f', d, o + 0x30)[0]
                struct.pack_into(e + 'f', d, o + 0x30, ty + MOVE[name])
            if name == 'L_SkinListBtn_04':
                src = i
    assert src is not None and secs[src + 1][0] == b'usd1'
    m, o, s = secs[src]
    m2, o2, s2 = secs[src + 1]
    pair = bytes(d[o:o2 + s2])  # the part pane and its user data
    insert_at = o2 + s2
    add = b''
    for name, x, y, text, _tex in NEW:
        psize = struct.unpack_from(e + 'I', pair, 4)[0]
        p = bytearray(set_balloon_text(pair[:psize], e, text) + pair[psize:])
        nm = name.encode()
        p[0x0C:0x0C + 24] = nm + b'\0' * (24 - len(nm))
        struct.pack_into(e + 'ff', p, 0x2C, x, y)
        add += p
    # the logos: a texture name each (txl1), a material each (mat1, a copy of P_Area_00's: one texture, no tint)
    txl = next((o, s_) for m, o, s_ in secs if m == b'txl1')
    nt = struct.unpack_from(e + 'H', d, txl[0] + 8)[0]
    toffs = struct.unpack_from(e + '%dI' % nt, d, txl[0] + 12)
    tnames = [bytes(d[txl[0] + 12 + x:d.index(b'\0', txl[0] + 12 + x) + 1]) for x in toffs]
    mat = next((o, s_) for m, o, s_ in secs if m == b'mat1')
    nm = struct.unpack_from(e + 'H', d, mat[0] + 8)[0]
    moffs = list(struct.unpack_from(e + '%dI' % nm, d, mat[0] + 12)) + [mat[1]]
    mats = [bytes(d[mat[0] + moffs[k]:mat[0] + moffs[k + 1]]) for k in range(nm)]
    tmpl = next(mt for mt in mats if mt[:9] == b'P_Area_00')
    pic_tmpl = None
    for m, o, s_ in secs:
        if m == b'pic1' and pane_info(d, e, o)[0] == 'P_Area_00':
            pic_tmpl = bytes(d[o:o + s_])
    for name, x, y, text, tex in NEW:
        tnames.append(tex.encode() + b'\0')
        mt = bytearray(tmpl)
        mname = ('P_' + name[2:]).encode()[:27]
        mt[0:28] = mname + b'\0' * (28 - len(mname))
        # (after the 28-byte name: flags u32, u32, black color +36, white color +40, first texture map +44)
        struct.pack_into(e + 'I', mt, 36, 0x00000000)          # black color: transparent black
        struct.pack_into(e + 'I', mt, 40, 0xFFFFFFFF)          # white color: white
        struct.pack_into(e + 'H', mt, 44, len(tnames) - 1)     # its texture
        mats.append(bytes(mt))
        pc = bytearray(pic_tmpl)
        pname = ('P_' + name[2:]).encode()
        pc[0x0C:0x0C + 24] = pname + b'\0' * (24 - len(pname))
        # (P_Area_00 starts hidden and fully transparent - the game shows it by code: ours are visible and opaque)
        pc[8] = 0x03      # visible, alpha passed to children
        pc[10] = 0xFF     # alpha
        struct.pack_into(e + 'fff', pc, 0x2C, x, y, 0.0)
        struct.pack_into(e + 'ff', pc, 0x4C, LOGO_W, LOGO_H)
        struct.pack_into(e + 'H', pc, 0x64, len(mats) - 1)
        add += pc
    new_txl = rebuild_list_section(d, e, txl[0], txl[1], tnames, True)
    new_mat = rebuild_list_section(d, e, mat[0], mat[1], mats, False)
    out = bytes(d[:insert_at]) + add + bytes(d[insert_at:])
    # (txl1 and mat1 come before the panes: replace them, in order from the later one)
    out = out[:mat[0]] + new_mat + out[mat[0] + mat[1]:]
    out = out[:txl[0]] + new_txl + out[txl[0] + txl[1]:]
    out = bytearray(out)
    struct.pack_into(e + 'I', out, 0x0C, len(out))                       # file size
    struct.pack_into(e + 'H', out, 0x10, len(secs) + 3 * len(NEW))      # section count (part, user data, logo)
    return bytes(out)


def build(pack_path, out_path):
    pack = open(pack_path, 'rb').read()
    files = sarc(pack)
    key = 'Layout/Edit_LeftParts_00.Nin_NX_NVN.szs'
    outer_raw = yaz0(files[key])
    outer = sarc(outer_raw)
    (arc_name, arc), = outer.items()
    inner = sarc(arc)
    inner['blyt/Edit_LeftParts_00.bflyt'] = edit_flyt(inner['blyt/Edit_LeftParts_00.bflyt'])
    inner['timg/__Combined.bntx'] = bntx_add.add_textures(inner['timg/__Combined.bntx'], [
        (NEW[0][4], logo_texture(LOGOS[0])), (NEW[1][4], logo_texture(LOGOS[1]))])
    outer[arc_name] = sarc_rebuild(arc, inner)
    files[key] = yaz0_store(sarc_rebuild(outer_raw, outer), struct.unpack_from('>I', files[key], 8)[0])
    open(out_path, 'wb').write(sarc_rebuild(pack, files))


LOGOS = ['/mnt/user-data/outputs/iconos/logo_nsmbwii.png', '/mnt/user-data/outputs/iconos/logo_nsmbds_recorte.png']

if __name__ == '__main__':
    build(sys.argv[1], sys.argv[2])
