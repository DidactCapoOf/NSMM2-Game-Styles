"""NSMB Wii BRSTM (DSP-ADPCM, interleaved blocks) -> SMM2 BWAV (same DSP-ADPCM data, channels one after another).
No re-encoding: the Wii's own ADPCM frames, coefficients and loop points are kept as they are (32 kHz)."""
import struct, sys

def be(fmt, d, o): return struct.unpack_from('>' + fmt, d, o)

def read_brstm(d):
    assert d[:4] == b'RSTM', d[:4]
    head_off = be('I', d, 0x10)[0]; data_off = be('I', d, 0x20)[0]
    h = head_off
    assert d[h:h + 4] == b'HEAD'
    base = h + 8
    p1 = be('I', d, base + 4)[0] + base   # (part offsets are relative to HEAD+8, after a 0x01000000 marker)
    p3 = be('I', d, base + 0x14)[0] + base
    codec, loop, nch = d[p1], d[p1 + 1], d[p1 + 2]
    rate = be('H', d, p1 + 4)[0]
    loop_start, nsamples = be('II', d, p1 + 8)
    data_ptr, nblocks, block_size, block_samples, last_size, last_samples, last_padded = be('IIIIIII', d, p1 + 0x10)
    assert codec == 2, 'not DSP-ADPCM'
    chans = []
    n3 = d[p3]
    for c in range(n3):
        co = be('I', d, p3 + 8 + 8 * c)[0] + base
        ci = be('I', d, co + 4)[0] + base   # (channel info: marker, offset)
        coefs = be('16h', d, ci)
        gain, ps, h1, h2, lps, lh1, lh2 = be('HHhhHhh', d, ci + 0x20)
        chans.append(dict(coefs=coefs, ps=ps, h1=h1, h2=h2, lps=lps, lh1=lh1, lh2=lh2))
    # de-interleave
    dd = data_off + 0x20  # (DATA chunk header 0x20: the audio starts after it)
    audio = [bytearray() for _ in range(nch)]
    pos = dd
    for b in range(nblocks):
        last = b == nblocks - 1
        sz, pad = (last_size, last_padded) if last else (block_size, block_size)
        for c in range(nch):
            audio[c] += d[pos:pos + sz]
            pos += pad
    return dict(loop=loop, nch=nch, rate=rate, loop_start=loop_start, nsamples=nsamples, chans=chans, audio=audio)

def frames_bytes(nsamples):
    full, rem = divmod(nsamples, 14)
    return full * 8 + ((rem + 1) // 2 + 1 if rem else 0)

def write_bwav(s, nch_out, prefetch=0, pans=None):
    """nch_out channels: the Wii channels first, then silence (a layer the Wii track has not got)."""
    ns = s['nsamples']
    nbytes = frames_bytes(ns)
    if prefetch:
        nbytes_pf = frames_bytes(prefetch)
    hdr = 0x10 + 0x4C * nch_out
    hdr_al = (hdr + 0x3F) & ~0x3F
    per = nbytes if not prefetch else nbytes_pf
    stride = (per + 0x3F) & ~0x3F
    out = bytearray(hdr_al + stride * nch_out)
    struct.pack_into('<4sHHIHH', out, 0, b'BWAV', 0xFEFF, 1, 0, 1 if prefetch else 0, nch_out)
    for c in range(nch_out):
        src = s['chans'][c] if c < s['nch'] else dict(coefs=(0,) * 16, ps=0, h1=0, h2=0, lps=0, lh1=0, lh2=0)
        a = s['audio'][c][:nbytes] if c < s['nch'] else bytes(nbytes)
        o = 0x10 + 0x4C * c
        pan = pans[c] if pans else (c & 1)
        struct.pack_into('<HHIII', out, o, 1, pan, s['rate'], ns, prefetch if prefetch else ns)
        struct.pack_into('<16h', out, o + 0x10, *src['coefs'])
        off = hdr_al + stride * c
        struct.pack_into('<IIIII', out, o + 0x30, off, off, 1 if s['loop'] else 0, ns, s['loop_start'] if s['loop'] else 0)
        struct.pack_into('<HhhH', out, o + 0x44, src['ps'], src['h1'], src['h2'], 0)
        chunk = a[:per]
        out[off:off + len(chunk)] = chunk
    return bytes(out)

if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    s = read_brstm(d)
    print('ch', s['nch'], 'rate', s['rate'], 'samples', s['nsamples'], 'loop', s['loop'], s['loop_start'])

def decode(audio, coefs, ps0, h1, h2, ns):
    import numpy as np
    out = np.zeros(ns, np.int16)
    i = 0; p = 0
    while i < ns:
        hdr = audio[p]; p += 1
        scale = 1 << (hdr & 0xF); ci = hdr >> 4
        c1, c2 = coefs[ci * 2], coefs[ci * 2 + 1]
        for k in range(14):
            if i >= ns: break
            b = audio[p + k // 2]
            nib = (b >> 4) if k % 2 == 0 else (b & 0xF)
            if nib >= 8: nib -= 16
            v = ((nib * scale) << 11) + 1024 + c1 * h1 + c2 * h2
            v >>= 11
            v = max(-32768, min(32767, v))
            out[i] = v; h2 = h1; h1 = v; i += 1
        p += 7
    return out


def build_pair(s, nch_out, crc, prefetch_samples=14336, rate=None):
    """(stream BWAV, prefetch BWAV) for a Wii track: channels beyond the Wii's are silent; same CRC in both (the
    game pairs a prefetch with its stream)."""
    ns = s['nsamples']
    nb = frames_bytes(ns); nbp = frames_bytes(prefetch_samples)
    hdr_al = (0x10 + 0x4C * nch_out + 0x3F) & ~0x3F
    st = (nb + 0x3F) & ~0x3F; sp = (nbp + 0x3F) & ~0x3F
    stream = bytearray(hdr_al + st * nch_out); pre = bytearray(hdr_al + sp * nch_out)
    for buf, pf in ((stream, 0), (pre, 1)):
        struct.pack_into('<4sHHIHH', buf, 0, b'BWAV', 0xFEFF, 1, crc, pf, nch_out)
    silent = dict(coefs=(0,) * 16, ps=0, h1=0, h2=0)
    for c in range(nch_out):
        src = s['chans'][c] if c < s['nch'] else silent
        a = bytes(s['audio'][c][:nb]) if c < s['nch'] else bytes(nb)
        so, po = hdr_al + st * c, hdr_al + sp * c
        for buf, pfn, own in ((stream, ns, so), (pre, prefetch_samples, po)):
            o = 0x10 + 0x4C * c
            struct.pack_into('<HHIII', buf, o, 1, c & 1, rate or s['rate'], ns, pfn)
            struct.pack_into('<16h', buf, o + 0x10, *src['coefs'])
            struct.pack_into('<IIIII', buf, o + 0x30, so, own, 1 if s['loop'] else 0, ns,
                             s['loop_start'] if s['loop'] else 0)
            struct.pack_into('<HhhH', buf, o + 0x44, src['ps'], src['h1'], src['h2'], 0)
        stream[so:so + len(a)] = a
        pre[po:po + nbp] = a[:nbp]
    return bytes(stream), bytes(pre)
