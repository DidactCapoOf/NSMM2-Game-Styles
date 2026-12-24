"""The belly slide of NSMB Wii's Penguin Suit for SMM2's Penguin Mario (2026-12-23).

The penguin is the Super Acorn's form, so in a slide (cState_Slip) SMM2 plays its M_slip animation (WU_Player_
CommonAnm): Mario sitting. SMM2's player animations come from the Wii's (M_slip's rest values are the Wii's 'slip'
exactly: Euler radians, the same bones), so the Wii's P_slip (P_rcha.arc) goes in its place: each bone's base scale,
rotation and translation become P_slip's at FRAME, and the bone's curves are dropped (a held pose, written in place:
the file keeps its size and layout)."""
import sys, struct
import numpy as np
sys.path.insert(0, '/home/claude/tools')
import bfres_nx, wii_tex, mdl0

P_RCHA = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/NSMBWii/DATA/files/Object/P_rcha.arc'
FRAME = 14


def fska(B, name):
    b = B.b
    i = 0
    while True:
        o = bytes(b).find(b'FSKA', i)
        if o < 0:
            return None
        try:
            if B.name(B.q(o + 8)) == name:
                return o
        except Exception:
            pass
        i = o + 4


def wii_pose(anim='P_slip', frame=FRAME):
    br2 = wii_tex.u8_files(open(P_RCHA, 'rb').read())['/g3d/model.brres']
    ch = mdl0.Chr0(br2, mdl0.brres_group(br2, 'AnmChr(NW4R)')[anim])
    out = {}
    for bn, (code, tr) in ch.nodes.items():
        g = lambda k, d: tr[k](frame) if k in tr else d
        out[bn] = (np.array([g('sx', 1.0), g('sy', 1.0), g('sz', 1.0)]),
                   np.radians([g('rx', 0.0), g('ry', 0.0), g('rz', 0.0)]),
                   None if not any(k in tr for k in ('tx', 'ty', 'tz')) else np.array([g('tx', 0.0), g('ty', 0.0), g('tz', 0.0)]))
    return out


def build(common_raw, target='M_slip', anim='P_slip'):
    from sarc import sarc, sarc_rebuild
    files = sarc(common_raw)
    B = bfres_nx.Bfres(files['output.bfres']); b = B.b
    o = fska(B, target)
    pose = wii_pose(anim)
    ba = B.q(o + 0x28); nb = struct.unpack_from('<H', b, o + 0x4c)[0]
    log = []
    for i in range(nb):
        e = ba + 0x38 * i
        nm = B.name(B.q(e))
        if nm not in pose:
            continue
        s, r, t = pose[nm]
        flags = struct.unpack_from('<I', b, e + 0x28)[0]
        p = B.q(e + 0x10)
        if flags & 0x08:
            struct.pack_into('<3f', b, p, *s); p += 12
        if flags & 0x10:
            struct.pack_into('<4f', b, p, r[0], r[1], r[2], 1.0); p += 16
        if flags & 0x20 and t is not None:
            struct.pack_into('<3f', b, p, *t); p += 12
        struct.pack_into('<I', b, e + 0x28, flags & ~0xffc0)   # (no curves: the base values hold)
        b[e + 0x2e] = 0
        log.append(nm)
    files['output.bfres'] = bytes(b)
    return sarc_rebuild(common_raw, files), log
