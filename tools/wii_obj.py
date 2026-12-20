"""NSMB Wii tileset objects (BG_unt/<name>.bin + _hd.bin): how the game itself builds terrain from tiles, rendered
at any size (Reggie's standard-object rule: rows/tiles flagged as repeating fill the middle, the others stay at
the start/end). Tiles are 3 bytes: flags (1 repeat X, 2 repeat Y, 0x80 slope), tile number, tileset slot; a row ends
with 0xFE, an object with 0xFF."""
import struct
from PIL import Image


def parse(unt, hd):
    objs = []
    for i in range(len(hd) // 4):
        off, w, h = struct.unpack_from('>HBB', hd, i * 4)
        rows, row, p = [], [], off
        while p < len(unt):
            b = unt[p]
            if b == 0xFF:
                break
            if b == 0xFE:
                rows.append(row); row = []; p += 1; continue
            if b & 0x80:  # slope control byte
                row.append(('slope', b)); p += 1; continue
            row.append((b, unt[p + 1], unt[p + 2])); p += 3
        if row:
            rows.append(row)
        objs.append(dict(w=w, h=h, rows=rows))
    return objs


def _split(items, flag):
    rep = [i for i, t in enumerate(items) if flag(t)]
    if not rep:
        return items, [], []
    return items[:rep[0]], items[rep[0]:rep[-1] + 1], items[rep[-1] + 1:]


def _fill(before, inrep, after, n):
    if not inrep:
        out = (before + after)
        return [out[i % len(out)] for i in range(n)] if out else []
    mid = max(0, n - len(before) - len(after))
    return (before + [inrep[i % len(inrep)] for i in range(mid)] + after)[:n] if n >= len(before) + len(after) \
        else (before + after)[:n]


def layout(obj, w, h):
    """[[ (tile number, slot) or None ]] of an object at w x h tiles (slopes: None)."""
    rows = [[t for t in r if t[0] != 'slope'] for r in obj['rows']]
    if any(r and r[0][0] == 'slope' for r in obj['rows']):
        return None
    b, m, a = _split(rows, lambda r: any(t[0] & 2 for t in r))
    grid = []
    for r in _fill(b, m, a, h):
        rb, rm, ra = _split(r, lambda t: t[0] & 1)
        grid.append([(t[1], t[2]) for t in _fill(rb, rm, ra, w)])
    return grid


def render(grid, tilesets, px=24):
    """tilesets: {slot: PIL 1024x256 tileset image}."""
    h = len(grid); w = max(len(r) for r in grid) if grid else 0
    out = Image.new('RGBA', (w * px, h * px), (0, 0, 0, 0))
    for y, r in enumerate(grid):
        for x, (tn, slot) in enumerate(r):
            ts = tilesets.get(slot & 3)
            if ts is None:
                continue
            c, rr = tn % 32, tn // 32
            out.paste(ts.crop((c * 32 + 4, rr * 32 + 4, c * 32 + 28, rr * 32 + 28)), (x * px, y * px))
    return out
