"""Mario of the NSMB Wii style, small/big/fire/propeller (2026-12-25).
Finding: SMM2's NSMBU Mario (WU_Player_MarioMdl) IS NSMB Wii's Mario: same meshes (every vertex within 0.0004 and
the same UVs) for the small and big bodies, the faces, hair and eyes, the propeller head, and the same textures
(body/head .0 normal, .1 fire, eyes, propeller; differences 1.6-3.6 of 255 = texture compression). What NSMBU
changed: the cap of big and small Mario (MH/SMH polygon3, up to 1.9 units off). Those two shapes get the Wii's
meshes here, like the penguin (penguin_model.py): white vertex
colours, UVs kept inside the texture (the Wii clamps), triangles reversed (the Wii's front faces are clockwise)."""
import sys
sys.path.insert(0, '/home/claude/tools'); sys.path.insert(0, '/home/claude/mwii')
import numpy as np, struct
from mario_wii_common import wii_obj
import bfres_nx, penguin_model as pm, mdl0
from sarc import sarc, sarc_rebuild


def build(mario_raw):
    files = sarc(mario_raw)
    B = bfres_nx.Bfres(files['output.bfres'])
    M = B.models()
    br, _ = pm.wii_models()
    g = mdl0.brres_group(br, '3DModels(NW4R)')
    log = []
    # -- the caps (rigid on player_head, whose bone space is the head model's space)
    for mn in ('MH_model', 'SMH_model'):
        m = mdl0.Model(br, g[mn])
        P, N, U, Bn, T = wii_obj(m, 3, True)
        U = np.clip(U, 0.5 / 128, 1 - 0.5 / 128)
        T = T.reshape(-1, 3)[:, [0, 2, 1]].reshape(-1)
        B.write_shape(B.shapes(M[mn])['polygon3'], {'_p0': P, '_n0': N, '_c0': np.ones((len(P), 4)), '_u0': U}, T)
        log.append('%s cap: %d vertices, %d triangles' % (mn, len(P), len(T) // 3))
    # (the propeller body PLMB is NOT replaced: SMM2's is the Wii's with the same vertices; the 46 vertices that
    # looked different were the Wii's envelope-weighted ones, which this extraction put on one wrong bone (a flap
    # sticking out of the body in the render). SMM2 already has them right, with two weights.)
    files['output.bfres'] = bytes(B.b)
    return sarc_rebuild(mario_raw, files), log
