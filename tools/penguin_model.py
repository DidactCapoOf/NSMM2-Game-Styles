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


def wii_vertices(m, want_tex=None):
    """Unique corner vertices of the model's objects (those drawn with texture `want_tex`, if given), in model space:
    -> positions, normals, uvs, colors, bone names, triangle indices"""
    W = m.pose()
    obj_mat = {}
    for mat, obj, bone, _ in m.draw:
        obj_mat.setdefault(obj, mat)
    key = {}
    P, N, U, C, Bn, T = [], [], [], [], [], []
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
                    n = M[:3, :3] @ Na[ni] if Na is not None and ni is not None else np.array([0, 1.0, 0])
                    N.append(n / max(np.linalg.norm(n), 1e-9))
                    U.append(Ua[ti] if Ua is not None and ti is not None else (0, 0))
                    C.append(Ca[ci] if Ca is not None and ci is not None else (1, 1, 1, 1))
                    Bn.append(m.bones[node]['name'])
                t.append(key[k])
            T.append(t)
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
    n = len(P)
    idx = np.zeros((n, 4)); idx[:, 0] = [smooth_of(b) for b in Bn]
    wt = np.zeros((n, 4)); wt[:, 0] = 1.0
    B.write_shape(fs, {'_p0': P, '_n0': N, '_c0': C, '_i0': idx, '_w0': wt, '_u0': U}, T)
    log.append('body: %d vertices, %d triangles, bones %s' % (n, len(T) // 3, sorted(set(Bn))))
    # -- head (the face shape; the eyes stay SMM2's)
    fs = B.shapes(M['MMH_model'])['player_head__mat_player_face']
    P, N, U, C, Bn, T = wii_vertices(W['PMH_model'], 'player_phead')
    B.write_shape(fs, {'_p0': P, '_n0': N, '_c0': C, '_u0': U}, T)
    log.append('head: %d vertices, %d triangles' % (len(P), len(T) // 3))
    # -- textures
    b = B.b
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
