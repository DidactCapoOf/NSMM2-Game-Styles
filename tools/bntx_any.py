"""Read and replace (in place, same size and format) any texture of a BNTX: R8G8B8A8, R8G8, BC1/3/4/5/7.
Block-linear (Tegra) layout with the format's element = a pixel or a 4x4 block."""
import struct
import numpy as np
import etcpak, texture2ddecoder

# format high byte: (bytes per element, block width, block height)
FMT = {0x0b: (4, 1, 1), 0x09: (2, 1, 1), 0x1a: (8, 4, 4), 0x1c: (16, 4, 4), 0x1d: (8, 4, 4), 0x1e: (16, 4, 4),
       0x20: (16, 4, 4), 0x02: (1, 1, 1)}


def info(b, i):
    ptrs = struct.unpack_from('<Q', b, 0x28)[0]
    inf = struct.unpack_from('<Q', b, ptrs + 8 * i)[0]
    fmt, _, w, h = struct.unpack_from('<IIII', b, inf + 0x1C)
    bhl = struct.unpack_from('<I', b, inf + 0x34)[0]
    mip = struct.unpack_from('<Q', b, struct.unpack_from('<Q', b, inf + 0x70)[0])[0]
    np_ = struct.unpack_from('<Q', b, inf + 0x60)[0]
    l = struct.unpack_from('<H', b, np_)[0]
    return dict(fmt=fmt, w=w, h=h, bhl=bhl, mip=mip, name=b[np_ + 2:np_ + 2 + l].decode(), info=inf)


def _addrs(wb, hb, bpe, bhl):
    """Byte offset of each element (row-major over wb x hb elements) in the block-linear layout."""
    bh = 1 << bhl
    width_gobs = (wb * bpe + 63) // 64
    ys, xs = np.mgrid[0:hb, 0:wb]
    xb = xs * bpe
    gy = (ys // (8 * bh)) * 512 * bh * width_gobs + (ys % (8 * bh) // 8) * 512
    a = gy + (xb // 64) * 512 * bh + ((xb % 64) // 32) * 256 + ((ys % 8) // 2) * 64 + ((xb % 32) // 16) * 32 \
        + (ys % 2) * 16 + (xb % 16)
    return a.ravel()


def raw_linear(b, t):
    bpe, bw, bhh = FMT[t['fmt'] >> 8]
    wb, hb = (t['w'] + bw - 1) // bw, (t['h'] + bhh - 1) // bhh
    a = _addrs(wb, hb, bpe, t['bhl']) + t['mip']
    buf = np.frombuffer(b, np.uint8)
    idx = (a[:, None] + np.arange(bpe)[None, :]).ravel()
    return buf[idx].tobytes(), wb, hb


def decode(b, i):
    """RGBA uint8 array (h, w, 4) of texture i."""
    t = info(b, i)
    raw, wb, hb = raw_linear(b, t)
    f = t['fmt'] >> 8
    W, H = wb * FMT[f][1], hb * FMT[f][2]
    if f == 0x0b:
        a = np.frombuffer(raw, np.uint8).reshape(H, W, 4)
    elif f == 0x09:
        rg = np.frombuffer(raw, np.uint8).reshape(H, W, 2)
        a = np.dstack([rg, np.zeros((H, W), np.uint8), np.full((H, W), 255, np.uint8)])
    else:
        dec = {0x1a: texture2ddecoder.decode_bc1, 0x1c: texture2ddecoder.decode_bc3, 0x1d: texture2ddecoder.decode_bc4,
               0x1e: texture2ddecoder.decode_bc5, 0x20: texture2ddecoder.decode_bc7}[f]
        bgra = np.frombuffer(dec(raw, W, H), np.uint8).reshape(H, W, 4)
        a = bgra[..., [2, 1, 0, 3]]
    return np.ascontiguousarray(a[:t['h'], :t['w']]), t


def encode_into(b, i, rgba):
    """Write rgba (h, w, 4 uint8, the texture's own size) into texture i of bytearray b, in its own format."""
    t = info(b, i)
    f = t['fmt'] >> 8
    bpe, bw, bhh = FMT[f]
    wb, hb = (t['w'] + bw - 1) // bw, (t['h'] + bhh - 1) // bhh
    W, H = wb * bw, hb * bhh
    img = np.zeros((H, W, 4), np.uint8)
    img[:t['h'], :t['w']] = rgba
    # (edge padding so the blocks past the image don't drag the colours)
    img[t['h']:, :] = img[t['h'] - 1:t['h'], :]
    img[:, t['w']:] = img[:, t['w'] - 1:t['w']]
    if f == 0x0b:
        raw = img.tobytes()
    elif f == 0x09:
        raw = img[..., :2].tobytes()
    else:
        bgra = np.ascontiguousarray(img).tobytes()  # (etcpak takes RGBA)
        enc = {0x1a: etcpak.compress_bc1, 0x1c: etcpak.compress_bc3, 0x1d: etcpak.compress_bc4,
               0x1e: etcpak.compress_bc5, 0x20: etcpak.compress_bc7}[f]
        raw = enc(bgra, W, H)
    a = _addrs(wb, hb, bpe, t['bhl']) + t['mip']
    src = np.frombuffer(raw, np.uint8).reshape(-1, bpe)
    out = np.frombuffer(bytes(b), np.uint8).copy()
    out[(a[:, None] + np.arange(bpe)[None, :]).ravel()] = src.ravel()
    b[:] = out.tobytes()


def mip_count(b, i):
    t = info(b, i)
    return struct.unpack_from('<H', b, t['info'] + 0x16)[0]


def _mip_layout(b, i, k):
    """(offset, w, h, block height log2) of mip level k of texture i."""
    t = info(b, i)
    off = struct.unpack_from('<Q', b, struct.unpack_from('<Q', b, t['info'] + 0x70)[0] + 8 * k)[0]
    w, h = max(1, t['w'] >> k), max(1, t['h'] >> k)
    bpe, bw, bhh = FMT[t['fmt'] >> 8]
    hb = (h + bhh - 1) // bhh
    bh = 1 << t['bhl']
    while bh > 1 and hb <= bh * 4:  # (the Tegra rule: smaller mips use shorter blocks)
        bh >>= 1
    return off, w, h, bh.bit_length() - 1


def decode_mip(b, i, k):
    t = dict(info(b, i))
    off, w, h, bhl = _mip_layout(b, i, k)
    t.update(mip=off, w=w, h=h, bhl=bhl)
    raw, wb, hb = raw_linear(b, t)
    f = t['fmt'] >> 8
    W, H = wb * FMT[f][1], hb * FMT[f][2]
    if f == 0x0b:
        a = np.frombuffer(raw, np.uint8).reshape(H, W, 4)
    else:
        dec = {0x1a: texture2ddecoder.decode_bc1, 0x1c: texture2ddecoder.decode_bc3, 0x1d: texture2ddecoder.decode_bc4,
               0x1e: texture2ddecoder.decode_bc5, 0x20: texture2ddecoder.decode_bc7}[f]
        a = np.frombuffer(dec(raw, W, H), np.uint8).reshape(H, W, 4)[..., [2, 1, 0, 3]]
    return np.ascontiguousarray(a[:h, :w])


def encode_all_mips(b, i, rgba):
    """encode_into for every mip level (each a resize of rgba): the far mips kept the old picture otherwise."""
    from PIL import Image
    t = info(b, i)
    n = mip_count(b, i)
    base = Image.fromarray(np.asarray(rgba, np.uint8), 'RGBA')
    f = t['fmt'] >> 8
    bpe, bw, bhh = FMT[f]
    for k in range(n):
        off, w, h, bhl = _mip_layout(b, i, k)
        im = np.asarray(base.resize((w, h), Image.LANCZOS) if k else base)
        wb, hb = (w + bw - 1) // bw, (h + bhh - 1) // bhh
        W, H = wb * bw, hb * bhh
        img = np.zeros((H, W, 4), np.uint8)
        img[:h, :w] = im
        img[h:, :] = img[h - 1:h, :]
        img[:, w:] = img[:, w - 1:w]
        if f == 0x0b:
            raw = img.tobytes()
        elif f == 0x09:
            raw = img[..., :2].tobytes()
        else:
            enc = {0x1a: etcpak.compress_bc1, 0x1c: etcpak.compress_bc3, 0x1d: etcpak.compress_bc4,
                   0x1e: etcpak.compress_bc5, 0x20: etcpak.compress_bc7}[f]
            raw = enc(np.ascontiguousarray(img).tobytes(), W, H)
        a = _addrs(wb, hb, bpe, bhl) + off
        src = np.frombuffer(raw, np.uint8).reshape(-1, bpe)
        out = np.frombuffer(bytes(b), np.uint8).copy()
        out[(a[:, None] + np.arange(bpe)[None, :]).ravel()] = src.ravel()
        b[:] = out.tobytes()
