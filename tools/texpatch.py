"""Texture patches for textures the game loads once (StaticModel.pack: palette icons, style logo): the estilos mod
finds each texture's bytes in the game's memory and writes the other look over them (the recomp re-uploads
textures whose memory changed).

File (fuentes\\texturas.bin): b'WTEX', u32 count, then per patch: u32 length, u32 anchor offset, u32 anchor
length, original bytes [length], new bytes [length]. The anchor (inside the original bytes, 16-byte aligned) is
unique in its file: the mod looks for it, then checks all the original bytes around it."""
import struct


def diff_ranges(a, b, gap=1024):
    assert len(a) == len(b)
    out, i, n = [], 0, len(a)
    while i < n:
        if a[i] == b[i]:
            i += 1; continue
        j = i
        last = i
        while j < n and j - last < gap:
            if a[j] != b[j]:
                last = j
            j += 1
        out.append((i & ~15, (last + 16) & ~15))
        i = last + 1
    return out


def best_anchor(orig, s, e, whole, alen=48):
    """A window of `orig[s:e]` (16-aligned) that is unique in `whole` and has many distinct bytes."""
    best = None
    for o in range(s, max(s + 1, e - alen), 16):
        w = orig[o:o + alen]
        if len(w) < alen:
            break
        score = len(set(w))
        if best and score <= best[0]:
            continue
        if whole.count(w) == 1:
            best = (score, o)
            if score >= 40:
                break
    return None if best is None else best[1]


def records(orig, new):
    out = []
    for s, e in diff_ranges(orig, new):
        a = best_anchor(orig, s, e, orig)
        if a is None:
            print('no anchor for', hex(s), hex(e)); continue
        out.append((orig[s:e], new[s:e], a - s))
    return out


def write(path, recs, alen=48):
    with open(path, 'wb') as f:
        f.write(b'WTEX' + struct.pack('<I', len(recs)))
        for o, n, a in recs:
            f.write(struct.pack('<III', len(o), a, alen) + o + n)
