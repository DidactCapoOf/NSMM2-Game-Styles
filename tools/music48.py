"""NSMB Wii's music for SMM2 at 48 kHz: SMM2 plays its streams at 48 kHz whatever the file says (the Wii's 32 kHz
tracks played 1.5x fast, 2026-12-20), so each channel is decoded, resampled 32 -> 48 kHz and encoded to DSP-ADPCM
again (dspenc.c, with the channel's own coefficients)."""
import ctypes, sys
import numpy as np
from scipy.signal import resample_poly
sys.path.insert(0, '/home/claude/tools')
import brstm2bwav as B

_lib = ctypes.CDLL('/home/claude/tools/dspenc.so')


def decode(audio, coefs, h1, h2, n):
    out = np.zeros(n, np.int16)
    a = np.frombuffer(bytes(audio), np.uint8)
    c = np.asarray(coefs, np.int16)
    _lib.dsp_decode(a.ctypes.data, n, c.ctypes.data, int(h1), int(h2), out.ctypes.data)
    return out


def encode(pcm, coefs):
    pcm = np.ascontiguousarray(pcm, np.int16)
    out = np.zeros((len(pcm) + 13) // 14 * 8, np.uint8)
    hist = (ctypes.c_int * 2)()
    c = np.asarray(coefs, np.int16)
    _lib.dsp_encode(pcm.ctypes.data, len(pcm), c.ctypes.data, out.ctypes.data, hist)
    return out.tobytes()


def to48(s, rate=48000):
    """A read_brstm() track as the same track at `rate`, ready for B.build_pair."""
    up, down = rate // 8000, s['rate'] // 8000
    g = np.gcd(up, down); up //= g; down //= g
    out = dict(s)
    out['chans'] = []
    out['audio'] = []
    n = None
    for c in range(s['nch']):
        ch = s['chans'][c]
        pcm = decode(s['audio'][c], ch['coefs'], ch['h1'], ch['h2'], s['nsamples']).astype(np.float64)
        r = resample_poly(pcm, up, down)
        r = np.clip(np.round(r), -32768, 32767).astype(np.int16)
        n = len(r)
        enc = encode(r, ch['coefs'])
        out['audio'].append(enc)
        # (BWAV +0x44: the decoder's state at the loop start, like SMM2's own: the loop frame's header and the
        # two samples before it)
        ls = int(round(s['loop_start'] * up / down)) // 14 * 14
        dec = decode(enc, ch['coefs'], 0, 0, n)
        out['chans'].append(dict(ch, ps=enc[ls // 14 * 8], h1=int(dec[ls - 1]) if ls else 0,
                                 h2=int(dec[ls - 2]) if ls > 1 else 0))
    out['nsamples'] = n
    out['rate'] = rate
    out['loop_start'] = int(round(s['loop_start'] * up / down)) // 14 * 14
    return out
