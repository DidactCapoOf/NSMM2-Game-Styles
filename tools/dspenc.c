// DSP-ADPCM (Nintendo GC/Wii/Switch) encoder for one channel of 16-bit PCM, with given coefficients (8 pairs).
// Each 14-sample frame: the coefficient pair and scale with the least error, predicted from the decoded history
// (so the decoder's history follows the encoder's exactly).
// Build: gcc -O3 -shared -fPIC -o dspenc.so dspenc.c
#include <stdint.h>
#include <string.h>

static inline int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

// pcm: n samples; coefs: 16 int16 (8 pairs); out: (n+13)/14*8 bytes; h1, h2: start history (0)
// returns the history at the end in hist_out[2]
void dsp_encode(const int16_t *pcm, int n, const int16_t *coefs, uint8_t *out, int *hist_out) {
    int h1 = 0, h2 = 0;
    int frames = (n + 13) / 14;
    for (int f = 0; f < frames; f++) {
        int16_t s[14];
        for (int i = 0; i < 14; i++) s[i] = (f * 14 + i < n) ? pcm[f * 14 + i] : 0;
        long long best_err = -1;
        uint8_t best[8];
        int best_h1 = 0, best_h2 = 0;
        for (int p = 0; p < 8; p++) {
            int c1 = coefs[2 * p], c2 = coefs[2 * p + 1];
            // first guess of the scale from the largest residual with the encoder's own history
            int a1 = h1, a2 = h2, maxr = 0;
            for (int i = 0; i < 14; i++) {
                int pred = (c1 * a1 + c2 * a2 + 1024) >> 11;
                int r = s[i] - pred;
                if (r < 0) r = -r;
                if (r > maxr) maxr = r;
                a2 = a1; a1 = s[i];
            }
            int sc0 = 0;
            while (sc0 < 12 && (7 << sc0) < maxr) sc0++;
            for (int sc = sc0 > 0 ? sc0 - 1 : 0; sc <= sc0 + 1 && sc <= 12; sc++) {
                uint8_t fr[8];
                int x1 = h1, x2 = h2;
                long long err = 0;
                fr[0] = (uint8_t)((p << 4) | sc);
                for (int i = 0; i < 14; i++) {
                    int pred = (c1 * x1 + c2 * x2 + 1024) >> 11;  // (the decoder: ((nib<<sc)<<11 + 1024 + c1*h1 + c2*h2) >> 11)
                    int r = s[i] - pred;
                    // nibble q with (q << sc) closest to r
                    int q = r >= 0 ? (r + (1 << sc >> 1)) >> sc : -((-r + (1 << sc >> 1)) >> sc);
                    if (q > 7) q = 7;
                    if (q < -8) q = -8;
                    int dec = clamp16((((q << sc) << 11) + 1024 + c1 * x1 + c2 * x2) >> 11);
                    long long e = (long long)(s[i] - dec);
                    err += e * e;
                    if (i & 1) fr[1 + i / 2] |= (uint8_t)(q & 15);
                    else fr[1 + i / 2] = (uint8_t)((q & 15) << 4);
                    x2 = x1; x1 = dec;
                }
                if (best_err < 0 || err < best_err) {
                    best_err = err;
                    memcpy(best, fr, 8);
                    best_h1 = x1; best_h2 = x2;
                }
            }
        }
        memcpy(out + 8 * f, best, 8);
        h1 = best_h1; h2 = best_h2;
    }
    hist_out[0] = h1; hist_out[1] = h2;
}

void dsp_decode(const uint8_t *in, int n, const int16_t *coefs, int h1, int h2, int16_t *out) {
    int i = 0, p = 0;
    while (i < n) {
        int hdr = in[p++];
        int scale = 1 << (hdr & 15), ci = hdr >> 4;
        int c1 = coefs[2 * ci], c2 = coefs[2 * ci + 1];
        for (int k = 0; k < 14 && i < n; k++) {
            int b = in[p + k / 2];
            int nib = (k & 1) ? (b & 15) : (b >> 4);
            if (nib >= 8) nib -= 16;
            int v = clamp16((((nib * scale) << 11) + 1024 + c1 * h1 + c2 * h2) >> 11);
            out[i++] = (int16_t)v; h2 = h1; h1 = v;
        }
        p += 7;
    }
}
