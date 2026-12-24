"""Penguin Mario for the NSMB Wii style: the Super Acorn's body and head models of SMM2's NSMBU Mario
(WU_Player_MarioMdl: MMB_model, MMH_model's face) get NSMB Wii's Penguin Suit meshes (Mario.arc: PMB_model,
PMH_model) and textures (player_pbody, player_phead), written in place in the same file.

Both games use the same skeleton names (mario_all_root, skl_root, leg_l1 ... face_1). The Wii body's vertices are
each bound to one bone and stored in its space; here they go to the model space of the Wii bind pose and are skinned
to the same-named NSMBU bone with full weight, so at rest the suit has the Wii shape and moves with SMM2's animations.
UVs are the same convention in both (checked on the head: identical vertices have identical UVs)."""
import sys
import struct
import numpy as np
sys.path.insert(0, '/home/claude/tools')
import bfres_nx, wii_tex, mdl0, bntx_any

WII_ARC = '/mnt/user-data/uploads/Juegos/Mario Maker Mod/NSMBWii/DATA/files/Object/Mario.arc'


def wii_models():
    br = wii_tex.u8_files(open(WII_ARC, 'rb').read())['/g3d/model.brres']
    g = mdl0.brres_group(br, '3DModels(NW4R)')
    return br, {k: mdl0.Model(br, g[k]) for k in ('PMB_model', 'PMH_model')}


def wii_vertices(m, want_tex=None, local=False):
    """Unique corner vertices of the model's objects (those drawn with texture `want_tex`, if given), in model space:
    -> positions, normals, uvs, colors, bone names, triangle indices"""
    W = m.pose()
    obj_mat = {}
    for mat, obj, bone, _ in m.draw:
        obj_mat.setdefault(obj, mat)
    key = {}
    P, N, U, C, Bn, T = [], [], [], [], [], []
    PL, NL = [], []  # (the same in their bone's own space)
    for oi, ob in enumerate(m.objects):
        mat = obj_mat.get(oi, 0)
        if want_tex and m.mat_tex.get(mat) != want_tex:
            continue
        Pa = m.pos[ob['vg']]
        Na = m.nrm[ob['ng']] if ob['ng'] >= 0 and m.nrm else None
        Ua = m.uv[ob['tg']] if ob['tg'] >= 0 and m.uv else None
        Ca = m.clr[ob['cg']] if ob['cg'] >= 0 and m.clr else None
        single = m.mtx_node[ob['mid']] if ob['mid'] >= 0 else None
        for tri in ob['tri']:
            t = []
            for (mid, pi, ni, ci, ti) in tri:
                node = single if single is not None else m.mtx_node[mid]
                k = (node, pi, ni, ci, ti)
                if k not in key:
                    M = W[node]
                    key[k] = len(P)
                    P.append((M @ np.append(Pa[pi], 1.0))[:3])
                    PL.append(np.array(Pa[pi], np.float64))
                    nl = np.array(Na[ni], np.float64) if Na is not None and ni is not None else np.array([0, 1.0, 0])
                    NL.append(nl / max(np.linalg.norm(nl), 1e-9))
                    n = M[:3, :3] @ Na[ni] if Na is not None and ni is not None else np.array([0, 1.0, 0])
                    N.append(n / max(np.linalg.norm(n), 1e-9))
                    U.append(Ua[ti] if Ua is not None and ti is not None else (0, 0))
                    C.append(Ca[ci] if Ca is not None and ci is not None else (1, 1, 1, 1))
                    Bn.append(m.bones[node]['name'])
                t.append(key[k])
            T.append(t)
    if local:
        return np.array(PL), np.array(NL), Bn
    return (np.array(P), np.array(N), np.array(U, np.float64), np.array(C, np.float64), Bn,
            np.array(T, np.int64).reshape(-1))


def build(mario_raw):
    """mario_raw: WU_Player_MarioMdl's decompressed SARC. -> the same, with Penguin Mario in the acorn's place"""
    from sarc import sarc, sarc_rebuild
    files = sarc(mario_raw)
    B = bfres_nx.Bfres(files['output.bfres'])
    M = B.models()
    br, W = wii_models()
    log = []
    # -- body
    fs = B.shapes(M['MMB_model'])['polygon0']
    bones = B.bones(M['MMB_model'])
    byname = {b['name']: i for i, b in enumerate(bones)}

    def smooth_of(name):
        i = byname.get(name, 1)
        while i >= 0 and bones[i]['smooth'] < 0:
            i = bones[i]['parent']
        return max(bones[i]['smooth'], 0) if i >= 0 else 0
    P, N, U, C, Bn, T = wii_vertices(W['PMB_model'])
    # (2026-12-22: the vertices go to the model space of SMM2's own bind pose, not the Wii's: the two skeletons' rest
    # poses differ, and with the Wii's the arms came out as a ring round Mario in a jump. The bones' own spaces are
    # the same in both games (checked on the normal body: every vertex within 0.0003). So each vertex is its Wii
    # bone-space position put through the inverse of SMM2's inverse bind matrix of that bone.)
    PL, NL, _ = wii_vertices(W['PMB_model'], local=True)
    sk = B.q(M['MMB_model'] + 0x18)
    ns = struct.unpack_from('<H', B.b, sk + 0x3a)[0]
    inv = B.q(sk + 0x20)
    bind = []
    for k in range(ns):
        m = np.eye(4); m[:3] = np.array(struct.unpack_from('<12f', B.b, inv + 48 * k)).reshape(3, 4)
        bind.append(np.linalg.inv(m))
    n = len(P)
    sidx = [smooth_of(b) for b in Bn]
    for k in range(n):
        Mk = bind[sidx[k]]
        P[k] = (Mk @ np.append(PL[k], 1.0))[:3]
        nn = Mk[:3, :3] @ NL[k]; N[k] = nn / max(np.linalg.norm(nn), 1e-9)
    # (2026-12-23: the Wii's vertex colours are its baked shading (grey, 0.18..1); SMM2 lights the model itself and
    # its own vertex colours are all white: with the Wii's, Penguin Mario came out much too dark in the game)
    C = np.ones_like(C)
    # (the Wii's samplers clamp; SMM2's mirror or repeat: a coordinate just past 1 (the hood's beak, v 1.017) then
    # read the other edge of the texture: the beak came out blue in the game. Kept inside the texture.)
    U = np.clip(U, 0.5 / 128, 1 - 0.5 / 128)
    # (2026-12-24: the Wii's triangles go the other way round (front faces clockwise); SMM2 draws only the
    # counter-clockwise ones, so the game showed the inside of the suit's back and of the hood: Penguin Mario came out
    # purple and dark, lit from behind (Diego's capture 24-12 15:19). Each triangle reversed.)
    T = np.asarray(T).reshape(-1, 3)[:, [0, 2, 1]].reshape(-1)
    idx = np.zeros((n, 4)); idx[:, 0] = sidx
    wt = np.zeros((n, 4)); wt[:, 0] = 1.0
    B.write_shape(fs, {'_p0': P, '_n0': N, '_c0': C, '_i0': idx, '_w0': wt, '_u0': U}, T)
    log.append('body: %d vertices, %d triangles, bones %s' % (n, len(T) // 3, sorted(set(Bn))))
    # -- head (the face shape; the eyes stay SMM2's)
    fs = B.shapes(M['MMH_model'])['player_head__mat_player_face']
    P, N, U, C, Bn, T = wii_vertices(W['PMH_model'], 'player_phead')
    C = np.ones_like(C)
    U = np.clip(U, 0.5 / 128, 1 - 0.5 / 128)
    T = np.asarray(T).reshape(-1, 3)[:, [0, 2, 1]].reshape(-1)  # (the winding, as for the body)
    B.write_shape(fs, {'_p0': P, '_n0': N, '_c0': C, '_u0': U}, T)
    log.append('head: %d vertices, %d triangles' % (len(P), len(T) // 3))
    # -- the two materials clamp at the texture's edges, like the Wii's
    b = B.b
    for mn, sn in (('MMB_model', 'polygon0'), ('MMH_model', 'player_head__mat_player_face')):
        marr = B.q(M[mn] + 0x38)
        mi = struct.unpack_from('<H', b, B.shapes(M[mn])[sn] + 0x52)[0]
        samp = B.q(marr + 0xA8 * mi + 0x40)
        b[samp:samp + 3] = bytes([2, 2, 2])
    # -- textures
    bo = b.find(b'BNTX'); bs = struct.unpack_from('<I', b, bo + 0x1C)[0]
    t = bytearray(b[bo:bo + bs])
    nt = struct.unpack_from('<I', t, 0x24)[0]
    names = {bntx_any.info(t, i)['name']: i for i in range(nt)}
    wtex = wii_tex.brres_textures(br)
    for dst, src in (('player_mbody.0', 'player_pbody'), ('player_mhead.0', 'player_phead')):
        im = wtex[src]
        im = np.asarray(im.convert('RGBA')) if hasattr(im, 'convert') else im
        bntx_any.encode_into(t, names[dst], im)
    b[bo:bo + bs] = t
    files['output.bfres'] = bytes(b)
    return sarc_rebuild(mario_raw, files), log
