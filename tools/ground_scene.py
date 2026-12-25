"""A small test scene drawn from a ground atlas the way SMM2 tiles ground (each tile picks the atlas cell whose
open sides match its empty neighbours): stairs, a one-block-high platform, a block of ground. For checking the
converted NSMB Wii ground against the original game's look."""
import sys
sys.path.insert(0, '/home/claude/tools')
from PIL import Image

SCENE = [
    "..........................",
    "..........................",
    "..................#####...",
    "..........................",
    "........######............",
    "..........................",
    "......##..........#.......",
    ".....###.........###......",
    "....####........#####.....",
    "...#####..##...#######....",
    "##########################",
    "##########################",
]


BOTH, FILL = (13, 11), (12, 4)  # (grass on both sides: under a 1-wide pillar; plain fill)


def pick(cells, f, inner=None):
    best = None
    for r, c, ff, w, inn in cells:
        if ff == f and (inn == inner):
            if best is None or (r, c) < best[:2]:
                best = (r, c)
    if best is None:
        for r, c, ff, w, inn in cells:
            if ff == f:
                return r, c
    return best


def render(atlas, cells, bg=(110, 170, 230, 255)):
    H, W = len(SCENE), len(SCENE[0])
    g = lambda y, x: 0 <= y < H and 0 <= x < W and SCENE[y][x] == '#'
    out = Image.new('RGBA', (W * 64, H * 64), bg)
    for y in range(H):
        for x in range(W):
            if not g(y, x):
                continue
            f = {'T': not g(y - 1, x), 'B': not g(y + 1, x) and y + 1 < H, 'L': not g(y, x - 1) and x > 0,
                 'R': not g(y, x + 1) and x + 1 < W}
            inner = None
            rc = None
            if not any(f.values()):
                # (v4 fix: the atlas labels an inner cell by where NSMBU's leaves are: 'ir' = leaves on the left =
                # the cell under a pillar's LEFT column (open up-left). This picker had it the other way round.)
                ul, ur = not g(y - 1, x - 1), not g(y - 1, x + 1)
                if ul and ur:
                    rc = BOTH
                elif ul: inner = 'ir'
                elif ur: inner = 'il'
                else:
                    rc = FILL
            rc = rc or pick(cells, f, inner)
            if rc:
                r, c = rc
                out.alpha_composite(atlas.crop((c * 64, r * 64, c * 64 + 64, r * 64 + 64)), (x * 64, y * 64))
    return out


def role_of(g, y, x):
    T, B, L, R = not g(y - 1, x), not g(y + 1, x), not g(y, x - 1), not g(y, x + 1)
    if T and L: return 'tl'
    if T and R: return 'tr'
    if B and L: return 'bl'
    if B and R: return 'br'
    if T: return 'top'
    if B: return 'bottom'
    if L: return 'left'
    if R: return 'right'
    if not g(y - 1, x - 1): return 'il'   # (the step's inner corner: open up-left)
    if not g(y - 1, x + 1): return 'ir'
    if not g(y + 1, x - 1): return 'ibl'
    if not g(y + 1, x + 1): return 'ibr'
    return 'fill'


def render_wii(roles, bg=(110, 170, 230, 255), px=24):
    """The scene the NSMB Wii way, from the tileset's own 24 px role tiles."""
    H, W = len(SCENE), len(SCENE[0])
    g = lambda y, x: (y >= H or (0 <= y and 0 <= x < W and SCENE[y][x] == '#')) if 0 <= x < W else (0 <= y < H and SCENE[y][min(max(x, 0), W - 1)] == '#')
    out = Image.new('RGBA', (W * px, H * px), bg)
    for y in range(H):
        for x in range(W):
            if SCENE[y][x] != '#':
                continue
            ro = role_of(g, y, x)
            ro = {'il': 'ir', 'ir': 'il'}.get(ro, ro)  # (v4: the Wii's object 9 ('il') has its tuft on the right: it is
            lst = roles[ro]                            # the cell with the grass side on the right, open up-right)
            out.alpha_composite(lst[(x + y) % len(lst)].convert('RGBA'), (x * px, y * px))
    return out
