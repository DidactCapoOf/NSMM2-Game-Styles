import sys; sys.path.insert(0,'/home/claude/tools')
import numpy as np, struct
import bfres_nx, penguin_model as pm, mdl0
from sarc import sarc

def wii_obj(m, oi, local):
    """unique vertices of one Wii object: P (local bone space or model space), N, U, bone names, tris"""
    W = m.pose()
    ob = m.objects[oi]
    Pa = m.pos[ob['vg']]
    Na = m.nrm[ob['ng']] if ob['ng'] >= 0 and m.nrm else None
    Ua = m.uv[ob['tg']] if ob['tg'] >= 0 and m.uv else None
    single = m.mtx_node[ob['mid']] if ob['mid'] >= 0 else None
    key = {}; P = []; N = []; U = []; Bn = []; T = []
    for tri in ob['tri']:
        t = []
        for (mid, pi, ni, ci, ti) in tri:
            node = single if single is not None else m.mtx_node[mid]
            k = (node, pi, ni, ti)  # (colours dropped: set to white anyway)
            if k not in key:
                Mx = np.eye(4) if local else W[node]
                key[k] = len(P)
                P.append((Mx @ np.append(Pa[pi], 1.0))[:3])
                n = np.array(Na[ni], np.float64) if Na is not None and ni is not None else np.array([0, 1.0, 0])
                n = Mx[:3, :3] @ n
                N.append(n / max(np.linalg.norm(n), 1e-9))
                U.append(Ua[ti] if Ua is not None and ti is not None else (0, 0))
                Bn.append(m.bones[node]['name'])
            t.append(key[k])
        T.append(t)
    return np.array(P), np.array(N), np.array(U, np.float64), Bn, np.array(T, np.int64).reshape(-1)

def load_smm2(raw):
    f = sarc(raw); B = bfres_nx.Bfres(f['output.bfres']); return f, B, B.models()

def smm2_pos(B, fshp):
    fv = B.fvtx(fshp); fmt, r = B.read_attr(fv, '_p0'); return B.decode(fmt, r)[:, :3], fv
