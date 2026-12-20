"""Render a posed NSMB Wii model (mdl0.Model) to a sprite: albedo RGBA + view-space normals, orthographic camera."""
import ctypes, math
import numpy as np
from PIL import Image

WRAP = 2
_lib = ctypes.CDLL('/home/claude/tools/raster.so')
_lib.draw.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                      ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int,
                      ctypes.c_int]


def rot_y(deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_x(deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def render(mesh, textures, view, W, H, center, scale, cull=False):
    """mesh: mdl0.Model.mesh(); textures: {name: PIL RGBA}; view: 3x3 rotation (model -> camera, +z to viewer);
    center: model point at the image centre; scale: pixels per model unit."""
    depth = np.full(W * H, -1e30, np.float32)
    rgba = np.zeros(W * H * 4, np.float32)
    nrm = np.zeros(W * H * 3, np.float32)
    for tname, P, N, U, C in mesh:
        if not len(P):
            continue
        p = (P.reshape(-1, 3) - center) @ view.T
        n = N.reshape(-1, 3) @ view.T
        v = np.zeros((len(p), 12), np.float32)
        v[:, 0] = W / 2 + p[:, 0] * scale
        v[:, 1] = H / 2 - p[:, 1] * scale
        v[:, 2] = p[:, 2]
        v[:, 3:5] = U.reshape(-1, 2)
        v[:, 5:8] = n
        v[:, 8:12] = C.reshape(-1, 4)
        tex = textures.get(tname)
        if tex is not None:
            ta = np.ascontiguousarray(np.asarray(tex.convert('RGBA'), np.uint8))
            tw, th = tex.size
        else:
            ta, tw, th = None, 1, 1
        v = np.ascontiguousarray(v)
        _lib.draw(v.ctypes.data, len(p) // 3, ta.ctypes.data if ta is not None else None, tw, th, WRAP, WRAP,
                  depth.ctypes.data, rgba.ctypes.data, nrm.ctypes.data, W, H, int(cull))
    return rgba.reshape(H, W, 4), nrm.reshape(H, W, 3)
