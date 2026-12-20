// Small software rasterizer for sprite rendering: textured triangles with a depth buffer, perspective-free
// (orthographic), writing albedo RGBA and the view-space normal. Called from Python through ctypes.
#include <math.h>
#include <stdint.h>
typedef struct { float x, y, z, u, v, nx, ny, nz, r, g, b, a; } V;
static inline float edge(float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}
void draw(const V *tri, int ntri, const uint8_t *tex, int tw, int th, int wrap_s, int wrap_t,
          float *depth, float *rgba, float *nrm, int W, int H, int cull) {
    for (int t = 0; t < ntri; t++) {
        const V *a = &tri[3 * t], *b = &tri[3 * t + 1], *c = &tri[3 * t + 2];
        float area = edge(a->x, a->y, b->x, b->y, c->x, c->y);
        if (fabsf(area) < 1e-9f) continue;
        if (cull && area > 0) continue;
        int x0 = (int)floorf(fminf(a->x, fminf(b->x, c->x))), x1 = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x)));
        int y0 = (int)floorf(fminf(a->y, fminf(b->y, c->y))), y1 = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y)));
        if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > W - 1) x1 = W - 1; if (y1 > H - 1) y1 = H - 1;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                float px = x + .5f, py = y + .5f;
                float w0 = edge(b->x, b->y, c->x, c->y, px, py) / area;
                float w1 = edge(c->x, c->y, a->x, a->y, px, py) / area;
                float w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                float z = w0 * a->z + w1 * b->z + w2 * c->z;
                int i = y * W + x;
                if (z <= depth[i]) continue;
                float u = w0 * a->u + w1 * b->u + w2 * c->u, v = w0 * a->v + w1 * b->v + w2 * c->v;
                float tr = 1, tg = 1, tb = 1, ta = 1;
                if (tex) {
                    float fu = u * tw, fv = v * th;
                    int iu = (int)floorf(fu), iv = (int)floorf(fv);
                    if (wrap_s == 2) { int p = ((iu % (2 * tw)) + 2 * tw) % (2 * tw); iu = p < tw ? p : 2 * tw - 1 - p; }
                    else if (wrap_s == 1) iu = ((iu % tw) + tw) % tw; else iu = iu < 0 ? 0 : iu >= tw ? tw - 1 : iu;
                    if (wrap_t == 2) { int p = ((iv % (2 * th)) + 2 * th) % (2 * th); iv = p < th ? p : 2 * th - 1 - p; }
                    else if (wrap_t == 1) iv = ((iv % th) + th) % th; else iv = iv < 0 ? 0 : iv >= th ? th - 1 : iv;
                    const uint8_t *s = &tex[4 * (iv * tw + iu)];
                    tr = s[0] / 255.f; tg = s[1] / 255.f; tb = s[2] / 255.f; ta = s[3] / 255.f;
                }
                float vr = w0 * a->r + w1 * b->r + w2 * c->r, vg = w0 * a->g + w1 * b->g + w2 * c->g;
                float vb = w0 * a->b + w1 * b->b + w2 * c->b, va = w0 * a->a + w1 * b->a + w2 * c->a;
                float al = ta * va;
                if (al < .25f) continue;   // (alpha test, low like NW4R materials: the goomba's brows are alpha 72)
                depth[i] = z;
                rgba[4 * i] = tr * vr; rgba[4 * i + 1] = tg * vg; rgba[4 * i + 2] = tb * vb; rgba[4 * i + 3] = 1;
                float nx = w0 * a->nx + w1 * b->nx + w2 * c->nx, ny = w0 * a->ny + w1 * b->ny + w2 * c->ny;
                float nz = w0 * a->nz + w1 * b->nz + w2 * c->nz, l = sqrtf(nx * nx + ny * ny + nz * nz) + 1e-9f;
                nrm[3 * i] = nx / l; nrm[3 * i + 1] = ny / l; nrm[3 * i + 2] = nz / l;
            }
    }
}
