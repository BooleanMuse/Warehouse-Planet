/* SPDX-License-Identifier: MPL-2.0
 * WPC1, the MOD MAKER cards' dot code: see wpcode.h for the layout. The reader:
 *   1. a grey image, at most 2000 px a side (box-averaged down), its integral image;
 *   2. dark against the local mean, the dark pixels in 4-connected pieces; a big hollow piece is a frame;
 *   3. its four corners (the farthest points), then the four outer edges fitted as lines, the corners where they meet;
 *   4. the frame's thickness gives the module size, the timing tracks count the modules (W = 2 * dark runs + 1);
 *   5. along each side the frame's inner edge and the timing track's edges are measured against where a flat
 *      perspective puts them: a Coons patch of those offsets bends the grid with the paper and the lens;
 *   6. every module read against the local mean, turned until the black corner block is top left (or mirrored),
 *      de-whitened, de-interleaved, Reed-Solomon corrected, the CRC checked. */
#include "wpcode.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SEED 0x57504331u
#ifdef WPC_DEBUG
#include <stdio.h>
#define DBG(...) fprintf(stderr, __VA_ARGS__)
#else
#define DBG(...) ((void)0)
#endif
#define MAXB 64
#define MISS 1e30f                     /* a value not measured (no NaN: the companion builds with -ffast-math) */
#define OK(v) ((v) < 1e29f)

/* ------------------------------------------------------------------ CRC-32 --- */
uint32_t wpc_crc32(const uint8_t *d, int n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (int i = 0; i < n; i++) {
        c ^= d[i];
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

/* ------------------------------------------------------ GF(256), Reed-Solomon --- */
static uint8_t gexp[512], glog[256];
static int ginit;
static void gf_init(void)
{
    if (ginit)
        return;
    int x = 1;
    for (int i = 0; i < 255; i++) {
        gexp[i] = (uint8_t)x;
        glog[x] = (uint8_t)i;
        x <<= 1;
        if (x & 0x100)
            x ^= 0x11D;
    }
    for (int i = 255; i < 512; i++)
        gexp[i] = gexp[i - 255];
    ginit = 1;
}
static uint8_t gmul(uint8_t a, uint8_t b) { return a && b ? gexp[glog[a] + glog[b]] : 0; }
static uint8_t gdiv(uint8_t a, uint8_t b) { return a ? gexp[(glog[a] + 255 - glog[b]) % 255] : 0; }
static uint8_t gpow(int e) { e %= 255; if (e < 0) e += 255; return gexp[e]; }

/* c[0..k-1] the data, c[k..k+p-1] the parity written; c(x) = sum c[i] x^(n-1-i), roots a^0 .. a^(p-1) */
static void rs_encode(uint8_t *c, int k, int p)
{
    uint8_t g[256] = {1}, r[256] = {0};
    for (int i = 0; i < p; i++) {                 /* g *= (x + a^i), low degree first */
        uint8_t a = gpow(i);
        for (int j = i + 1; j > 0; j--)
            g[j] = (uint8_t)(g[j - 1] ^ gmul(g[j], a));
        g[0] = gmul(g[0], a);
    }
    for (int i = 0; i < k; i++) {
        uint8_t fb = c[i] ^ r[0];
        memmove(r, r + 1, (size_t)p - 1);
        r[p - 1] = 0;
        if (fb)
            for (int j = 0; j < p; j++)
                r[j] ^= gmul(fb, g[p - 1 - j]);
    }
    memcpy(c + k, r, (size_t)p);
}

/* corrects c (n bytes, p of them parity) in place: the bytes fixed, or -1 */
static int rs_decode(uint8_t *c, int n, int p)
{
    uint8_t S[256], C[257] = {1}, B[257] = {1}, T[257];
    int any = 0;
    for (int j = 0; j < p; j++) {
        uint8_t s = 0, a = gpow(j);
        for (int i = 0; i < n; i++)
            s = gmul(s, a) ^ c[i];
        S[j] = s;
        any |= s;
    }
    if (!any)
        return 0;
    int L = 0, m = 1;
    uint8_t b = 1;
    for (int r = 0; r < p; r++) {
        uint8_t d = S[r];
        for (int i = 1; i <= L; i++)
            d ^= gmul(C[i], S[r - i]);
        if (!d) {
            m++;
            continue;
        }
        uint8_t f = gdiv(d, b);
        if (2 * L <= r) {
            memcpy(T, C, sizeof T);
            for (int i = 0; i + m <= p; i++)
                C[i + m] ^= gmul(f, B[i]);
            L = r + 1 - L;
            memcpy(B, T, sizeof B);
            b = d;
            m = 1;
        } else {
            for (int i = 0; i + m <= p; i++)
                C[i + m] ^= gmul(f, B[i]);
            m++;
        }
    }
    if (2 * L > p)
        return -1;
    uint8_t O[256] = {0};                         /* Omega = S * Lambda mod x^p */
    for (int i = 0; i < p; i++)
        for (int j = 0; j <= L && j <= i; j++)
            O[i] ^= gmul(S[i - j], C[j]);
    int found = 0;
    for (int i = 0; i < n; i++) {                 /* Chien: X = a^i is the byte n-1-i */
        uint8_t xi = gpow(-i), v = 0, xp = 1;
        for (int j = 0; j <= L; j++) {
            v ^= gmul(C[j], xp);
            xp = gmul(xp, xi);
        }
        if (v)
            continue;
        uint8_t om = 0, dl = 0;
        xp = 1;
        for (int j = 0; j < p; j++) {
            om ^= gmul(O[j], xp);
            xp = gmul(xp, xi);
        }
        xp = 1;                                    /* Lambda'(x): the odd terms, one power down */
        for (int j = 1; j <= L; j += 2) {
            dl ^= gmul(C[j], xp);
            xp = gmul(xp, gmul(xi, xi));
        }
        if (!dl)
            return -1;
        c[n - 1 - i] ^= gmul(gpow(i), gdiv(om, dl));
        found++;
    }
    if (found != L)
        return -1;
    return found;
}

/* --------------------------------------------------------------- the layout --- */
typedef struct { int nbytes, nb, len[MAXB], k[MAXB], D; } lay_t;

static int is_block(int x, int y, int w, int h)
{
    int bx = (x >= 4 && x <= 6) ? 0 : (x >= w - 7 && x <= w - 5) ? 1 : -1;
    int by = (y >= 4 && y <= 6) ? 0 : (y >= h - 7 && y <= h - 5) ? 1 : -1;
    return bx >= 0 && by >= 0;
}
static int layout(int w, int h, lay_t *L)
{
    if (w < 21 || h < 21 || w > 251 || h > 251 || !(w & 1) || !(h & 1))
        return -1;
    L->nbytes = ((w - 8) * (h - 8) - 36) / 8;
    L->nb = (L->nbytes + 254) / 255;
    L->D = 0;
    for (int i = 0; i < L->nb; i++) {
        L->len[i] = L->nbytes / L->nb + (i < L->nbytes % L->nb);
        int p = (L->len[i] / 4) & ~1;
        if (p < 4)
            p = 4;
        L->k[i] = L->len[i] - p;
        L->D += L->k[i];
    }
    return 0;
}
int wpc_capacity(int w, int h)
{
    lay_t L;
    return layout(w, h, &L) ? -1 : L.D - 6;
}
static uint32_t xs(uint32_t s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

int wpc_encode(const uint8_t *data, int n, int w, int h, uint8_t *m)
{
    lay_t L;
    gf_init();
    if (layout(w, h, &L))
        return -1;
    if (n < 0 || n > L.D - 6)
        return -2;
    uint8_t *msg = (uint8_t *)calloc((size_t)L.D, 1), *cw = (uint8_t *)malloc((size_t)L.nbytes);
    uint8_t blk[255];
    msg[0] = (uint8_t)n;
    msg[1] = (uint8_t)(n >> 8);
    memcpy(msg + 2, data, (size_t)n);
    uint32_t crc = wpc_crc32(msg, n + 2);
    for (int i = 0; i < 4; i++)
        msg[n + 2 + i] = (uint8_t)(crc >> 8 * i);
    int off = 0;
    for (int i = 0; i < L.nb; i++) {
        memcpy(blk, msg + off, (size_t)L.k[i]);
        rs_encode(blk, L.k[i], L.len[i] - L.k[i]);
        for (int j = 0; j < L.len[i]; j++) {       /* byte j of block i goes after byte j of the blocks before */
            int pos = 0;
            for (int q = 0; q < L.nb; q++)
                pos += j < L.len[q] ? j : L.len[q];
            for (int q = 0; q < i; q++)
                pos += j < L.len[q];
            cw[pos] = blk[j];
        }
        off += L.k[i];
    }
    uint32_t s = SEED;
    int b = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t v;
            if (x < 2 || y < 2 || x >= w - 2 || y >= h - 2)
                v = 1;
            else if (x == 2 || y == 2 || x == w - 3 || y == h - 3)
                v = 0;
            else if (y == 3 || y == h - 4)
                v = (x - 3) % 2 == 0;
            else if (x == 3 || x == w - 4)
                v = (y - 3) % 2 == 0;
            else if (is_block(x, y, w, h))
                v = x <= 6 && y <= 6;
            else
                v = 2;                              /* data: below */
            m[y * w + x] = v;
        }
    for (int y = 4; y <= h - 5; y++)
        for (int x = 4; x <= w - 5; x++) {
            if (is_block(x, y, w, h))
                continue;
            int bit = b < L.nbytes * 8 ? cw[b >> 3] >> (7 - (b & 7)) & 1 : 0;
            b++;
            s = xs(s);
            m[y * w + x] = (uint8_t)(bit ^ (s & 1));
        }
    free(msg);
    free(cw);
    return 0;
}

/* the eight ways round: o & 3 turns, o & 4 first transposes (read through the mirror). The turned grid's size,
   and where its (x2, y2) is in g (W x H) */
static void dims8(int W, int H, int o, int *w, int *h)
{
    if (o & 4) { int t = W; W = H; H = t; }
    *w = (o & 1) ? H : W;
    *h = (o & 1) ? W : H;
}
static int at8(const uint8_t *g, int W, int H, int o, int x2, int y2)
{
    int w = W, h = H, x, y;
    if (o & 4) { w = H; h = W; }                   /* the transposed grid: w x h, T(x, y) = g(y, x) */
    switch (o & 3) {
    case 0: x = x2; y = y2; break;
    case 1: x = y2; y = h - 1 - x2; break;
    case 2: x = w - 1 - x2; y = h - 1 - y2; break;
    default: x = w - 1 - y2; y = x2; break;
    }
    return (o & 4) ? g[x * W + y] & 1 : g[y * W + x] & 1;
}

/* the modules read (W x H, 1 black, in any of the eight ways round) to the bytes */
static int grid_bytes(const uint8_t *g, int W, int H, uint8_t *out, int outmax, wpc_info_t *info)
{
    for (int o = 0; o < 8; o++) {
        int w, h;
        dims8(W, H, o, &w, &h);
#define AT(x2, y2) at8(g, W, H, o, x2, y2)
        lay_t L;
        if (layout(w, h, &L))
            continue;
        int tl = 0, rest = 0;
        for (int y = 4; y <= 6; y++)
            for (int x = 4; x <= 6; x++) {
                tl += AT(x, y);
                rest += AT(w - 1 - x, y) + AT(x, h - 1 - y) + AT(w - 1 - x, h - 1 - y);
            }
        DBG("  o%d %dx%d tl %d rest %d\n", o, w, h, tl, rest);
        if (tl < 6 || rest > 9)
            continue;
        uint8_t *cw = (uint8_t *)calloc((size_t)L.nbytes, 1), *msg = (uint8_t *)malloc((size_t)L.D);
        uint8_t blk[255];
        uint32_t s = SEED;
        int b = 0, fixed = 0, bad = 0;
        for (int y = 4; y <= h - 5; y++)
            for (int x = 4; x <= w - 5; x++) {
                if (is_block(x, y, w, h))
                    continue;
                s = xs(s);
                if (b < L.nbytes * 8 && (AT(x, y) ^ (s & 1)))
                    cw[b >> 3] |= (uint8_t)(0x80 >> (b & 7));
                b++;
            }
        int off = 0;
        for (int i = 0; i < L.nb && !bad; i++) {
            for (int j = 0; j < L.len[i]; j++) {
                int pos = 0;
                for (int q = 0; q < L.nb; q++)
                    pos += j < L.len[q] ? j : L.len[q];
                for (int q = 0; q < i; q++)
                    pos += j < L.len[q];
                blk[j] = cw[pos];
            }
            int f = rs_decode(blk, L.len[i], L.len[i] - L.k[i]);
            if (f < 0) {
                bad = 1;
                DBG("  block %d/%d failed\n", i, L.nb);
            }
            fixed += f;
            memcpy(msg + off, blk, (size_t)L.k[i]);
            off += L.k[i];
        }
        int n = msg[0] | msg[1] << 8, res = -1;
        if (!bad && n <= L.D - 6 && n <= outmax) {
            uint32_t crc = (uint32_t)msg[n + 2] | (uint32_t)msg[n + 3] << 8 | (uint32_t)msg[n + 4] << 16 | (uint32_t)msg[n + 5] << 24;
            if (crc == wpc_crc32(msg, n + 2)) {
                memcpy(out, msg + 2, (size_t)n);
                res = n;
                if (info) {
                    info->w = w;
                    info->h = h;
                    info->fixed = fixed;
                    info->mirrored = o >= 4;
                }
            }
        }
        free(cw);
        free(msg);
        if (res >= 0)
            return res;
#undef AT
    }
    return -1;
}

/* --------------------------------------------------------------- the image --- */
typedef struct { uint8_t *g; int w, h; uint32_t *ii; } im_t;   /* ii: only the small image's (finding) */

static float pix(const im_t *m, float x, float y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > m->w - 1.001f) x = m->w - 1.001f;
    if (y > m->h - 1.001f) y = m->h - 1.001f;
    int ix = (int)x, iy = (int)y;
    float fx = x - ix, fy = y - iy;
    const uint8_t *p = m->g + iy * m->w + ix;
    float a = p[0] + (p[1] - p[0]) * fx, b = p[m->w] + (p[m->w + 1] - p[m->w]) * fx;
    return a + (b - a) * fy;
}
static float meanbox(const im_t *m, int cx, int cy, int r)
{
    int x0 = cx - r, y0 = cy - r, x1 = cx + r + 1, y1 = cy + r + 1, W1 = m->w + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > m->w) x1 = m->w;
    if (y1 > m->h) y1 = m->h;
    if (x1 <= x0 || y1 <= y0)
        return 128;
    uint32_t s = m->ii[y1 * W1 + x1] - m->ii[y0 * W1 + x1] - m->ii[y1 * W1 + x0] + m->ii[y0 * W1 + x0];
    return (float)s / (float)((x1 - x0) * (y1 - y0));
}

/* the unit square onto a quad (Heckbert): q = x0 y0 .. x3 y3 for (0,0) (1,0) (1,1) (0,1) */
typedef struct { double a, b, c, d, e, f, g, h; } hom_t;
static int hom_sq(hom_t *H, const float *q)
{
    double sx = q[0] - q[2] + q[4] - q[6], sy = q[1] - q[3] + q[5] - q[7];
    double dx1 = q[2] - q[4], dx2 = q[6] - q[4], dy1 = q[3] - q[5], dy2 = q[7] - q[5];
    double den = dx1 * dy2 - dx2 * dy1;
    if (fabs(den) < 1e-9)
        return -1;
    H->g = (sx * dy2 - dx2 * sy) / den;
    H->h = (dx1 * sy - sx * dy1) / den;
    H->a = q[2] - q[0] + H->g * q[2];
    H->b = q[6] - q[0] + H->h * q[6];
    H->c = q[0];
    H->d = q[3] - q[1] + H->g * q[3];
    H->e = q[7] - q[1] + H->h * q[7];
    H->f = q[1];
    return 0;
}
static void hom_map(const hom_t *H, double u, double v, float *x, float *y)
{
    double z = H->g * u + H->h * v + 1;
    *x = (float)((H->a * u + H->b * v + H->c) / z);
    *y = (float)((H->d * u + H->e * v + H->f) / z);
}

typedef struct { const im_t *m; hom_t H; int W, Hh; } fit_t;
static float at_mod(const fit_t *f, double x, double y)
{
    float ix, iy;
    hom_map(&f->H, x / f->W, y / f->Hh, &ix, &iy);
    return pix(f->m, ix, iy);
}

/* a profile's dark-to-light (dir 1) or light-to-dark (dir 0) crossing nearest index e, within +-win; -1 none */
static float crossing(const float *p, int n, int e, int win, int dir)
{
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < n; i++) {
        if (p[i] < lo) lo = p[i];
        if (p[i] > hi) hi = p[i];
    }
    if (hi - lo < 20)
        return -1;
    float t = (lo + hi) / 2, best = -1, bd = 1e9f;
    for (int i = 1; i < n; i++) {
        int up = p[i - 1] < t && p[i] >= t, down = p[i - 1] >= t && p[i] < t;
        if (dir ? !up : !down)
            continue;
        float s = i - 1 + (t - p[i - 1]) / (p[i] - p[i - 1]);
        float d = fabsf(s - e);
        if (d <= win && d < bd) { bd = d; best = s; }
    }
    return best;
}

/* the runs of a profile, black against its moving min/max envelope (k samples each way): the dark runs' count,
   and the transitions (position, 1 dark-to-light) into tp/td */
static int runs(const float *p, int n, int k, int minrun, float *tp, int *td, int *nt)
{
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    for (int i = 0; i < n; i++) {
        float lo = 1e9f, hi = -1e9f;
        for (int j = i - k; j <= i + k; j++) {
            if (j < 0 || j >= n) continue;
            if (p[j] < lo) lo = p[j];
            if (p[j] > hi) hi = p[j];
        }
        b[i] = hi - lo >= 20 ? p[i] < (lo + hi) / 2 : (i > 0 ? b[i - 1] : 0);
    }
    int count = 0, i = 0, m = 0;
    while (i < n) {                                /* drop specks: runs shorter than minrun join their neighbours */
        int j = i;
        while (j < n && b[j] == b[i]) j++;
        if (j - i < minrun && i > 0 && j < n)
            for (int q = i; q < j; q++) b[q] = b[i - 1];
        i = j;
    }
    for (i = 0; i < n; i++) {
        if (b[i] && (i == 0 || !b[i - 1]))
            count++;
        if (i > 0 && b[i] != b[i - 1] && tp && m < *nt) {
            tp[m] = i - 0.5f;
            td[m] = !b[i];
            m++;
        }
    }
    if (nt)
        *nt = m;
    free(b);
    return count;
}

/* missing (nan) values filled from the neighbours, ends held, then a median of five; all zero if too few */
static void fill_smooth(float *a, int n)
{
    int ok = 0;
    for (int i = 0; i < n; i++) ok += OK(a[i]);
    if (ok < n / 3) {
        for (int i = 0; i < n; i++) a[i] = 0;
        return;
    }
    for (int i = 0; i < n; i++) {
        if (OK(a[i])) continue;
        int l = i - 1, r = i + 1;
        while (l >= 0 && !OK(a[l])) l--;
        while (r < n && !OK(a[r])) r++;
        if (l < 0) a[i] = a[r];
        else if (r >= n) a[i] = a[l];
        else a[i] = a[l] + (a[r] - a[l]) * (float)(i - l) / (float)(r - l);
    }
    float *c = (float *)malloc(sizeof(float) * (size_t)n);
    memcpy(c, a, sizeof(float) * (size_t)n);
    for (int i = 0; i < n; i++) {
        float w[5];
        int k = 0;
        for (int j = i - 2; j <= i + 2; j++) w[k++] = c[j < 0 ? 0 : j >= n ? n - 1 : j];
        for (int x = 1; x < 5; x++)
            for (int y = x; y > 0 && w[y] < w[y - 1]; y--) { float t = w[y]; w[y] = w[y - 1]; w[y - 1] = t; }
        a[i] = w[2];
    }
    free(c);
}

/* one side's offsets (module units) from the flat perspective, at each module along it: perp (across the side,
   from the frame's inner edge) and along (from the timing track's edges). side 0 top, 1 bottom, 2 left, 3 right */
static void side_offsets(const fit_t *f, int side, float *perp, float *along)
{
    int W = f->W, H = f->Hh, horiz = side < 2, n = horiz ? W : H;
    float p[64];
    for (int i = 0; i < n; i++) perp[i] = along[i] = MISS;
    (void)W; (void)H;
    /* the frame's inner edge, crossed dark to light going in; followed along the side from where the last one was
       (the lens bends a side by more than a module at the middle) */
    float expect = 0;
    for (int i = 3; i <= n - 4; i++) {
        double c = i + 0.5, edge = side == 0 || side == 2 ? 2 : side == 1 ? H - 2 : W - 2, dirn = side == 0 || side == 2 ? 1 : -1;
        for (int k = 0; k < 61; k++) {               /* from 1.5 modules outside the edge to 1.5 in */
            double a = edge + dirn * (-1.5 + 3.0 * k / 60.0);
            p[k] = horiz ? at_mod(f, c, a) : at_mod(f, a, c);
        }
        float s = crossing(p, 61, (int)(30 + expect * 20 + 0.5f), 10, 1);
        if (s >= 0) {
            float v = (float)(-1.5 + 3.0 * s / 60.0);
            if (fabsf(v - expect) < 0.5f) { perp[i] = (float)(dirn * v); expect = v; }
        }
    }
    fill_smooth(perp, n);
    int ns = (n - 4) * 10 + 1;                     /* the timing track, from module 2 to n-2 in tenths */
    float *q = (float *)malloc(sizeof(float) * (size_t)ns), *tp = (float *)malloc(sizeof(float) * (size_t)ns);
    int *td = (int *)malloc(sizeof(int) * (size_t)ns), nt = ns;
    double row = side == 0 ? 3.5 : side == 1 ? H - 3.5 : side == 2 ? 3.5 : W - 3.5;
    for (int k = 0; k < ns; k++) {
        double a = 2.0 + k / 10.0;
        int ia = (int)a;
        if (ia > n - 1) ia = n - 1;
        double r = row + perp[ia];
        q[k] = horiz ? at_mod(f, a, r) : at_mod(f, r, a);
    }
    runs(q, ns, 30, 3, tp, td, &nt);
    float *disp = (float *)malloc(sizeof(float) * (size_t)(n + 1));
    for (int b = 0; b <= n; b++) disp[b] = MISS;
    for (int b = 3; b <= n - 3; b++) {             /* the boundary at b: module b-1 | module b */
        int dir;                                    /* 1: dark to light */
        if (b == 3) dir = 0;
        else if (b == n - 3) dir = 1;
        else dir = (b - 4) % 2 == 0;
        float best = 1e9f;
        for (int t = 0; t < nt; t++) {
            if (td[t] != dir) continue;
            float pos = 2.0f + tp[t] / 10.0f, d = pos - b;
            if (fabsf(d) < 0.45f && fabsf(d) < fabsf(best)) best = d;
        }
        if (best < 1e8f) disp[b] = best;
    }
    for (int i = 0; i < n; i++) {
        float a = disp[i], b = disp[i + 1];
        along[i] = OK(a) && OK(b) ? (a + b) / 2 : OK(a) ? a : b;
    }
    fill_smooth(along, n);
    free(q); free(tp); free(td); free(disp);
}

/* every module read, through the bent grid; 1 black */
static void read_grid(const fit_t *f, uint8_t *g)
{
    int W = f->W, H = f->Hh;
    float *pt = (float *)malloc(sizeof(float) * 8 * 256), *at = pt + 256, *pb = pt + 512, *ab = pt + 768,
          *pl = pt + 1024, *al = pt + 1280, *pr = pt + 1536, *ar = pt + 1792;
    side_offsets(f, 0, pt, at);
    side_offsets(f, 1, pb, ab);
    side_offsets(f, 2, pl, al);
    side_offsets(f, 3, pr, ar);
    /* the patch's corners: the sides' ends, each the mean of the two that meet there */
    float c00x = (at[3] + pl[3]) / 2, c00y = (pt[3] + al[3]) / 2;
    float c10x = (at[W - 4] + pr[3]) / 2, c10y = (pt[W - 4] + ar[3]) / 2;
    float c01x = (ab[3] + pl[H - 4]) / 2, c01y = (pb[3] + al[H - 4]) / 2;
    float c11x = (ab[W - 4] + pr[H - 4]) / 2, c11y = (pb[W - 4] + ar[H - 4]) / 2;
    float *v = (float *)malloc(sizeof(float) * (size_t)(W * H));
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float s = (float)(x - 3) / (float)(W - 7), t = (float)(y - 3) / (float)(H - 7);
            if (s < 0) s = 0;
            if (s > 1) s = 1;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            float dx = (1 - t) * at[x] + t * ab[x] + (1 - s) * pl[y] + s * pr[y]
                     - ((1 - s) * (1 - t) * c00x + s * (1 - t) * c10x + (1 - s) * t * c01x + s * t * c11x);
            float dy = (1 - t) * pt[x] + t * pb[x] + (1 - s) * al[y] + s * ar[y]
                     - ((1 - s) * (1 - t) * c00y + s * (1 - t) * c10y + (1 - s) * t * c01y + s * t * c11y);
            double cx = x + 0.5 + dx, cy = y + 0.5 + dy;
            v[y * W + x] = (at_mod(f, cx, cy) * 2 + at_mod(f, cx - 0.2, cy) + at_mod(f, cx + 0.2, cy) +
                            at_mod(f, cx, cy - 0.2) + at_mod(f, cx, cy + 0.2)) / 6;
        }
    /* black against the mean of the modules around (the data is whitened: half and half) */
    double *ii = (double *)calloc((size_t)(W + 1) * (H + 1), sizeof(double));
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            ii[(y + 1) * (W + 1) + x + 1] = v[y * W + x] + ii[y * (W + 1) + x + 1] + ii[(y + 1) * (W + 1) + x] - ii[y * (W + 1) + x];
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int x0 = x - 4, y0 = y - 4, x1 = x + 5, y1 = y + 5;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > W) x1 = W;
            if (y1 > H) y1 = H;
            double s = ii[y1 * (W + 1) + x1] - ii[y0 * (W + 1) + x1] - ii[y1 * (W + 1) + x0] + ii[y0 * (W + 1) + x0];
            g[y * W + x] = v[y * W + x] < s / ((x1 - x0) * (y1 - y0));
        }
    free(ii);
    free(v);
    free(pt);
}

/* the frame's outer edges, each fitted as a line through points found across it; the corners where they meet */
static void refine_corners(const im_t *m, float *q)
{
    float cx = (q[0] + q[2] + q[4] + q[6]) / 4, cy = (q[1] + q[3] + q[5] + q[7]) / 4;
    double lx[4], ly[4], ldx[4], ldy[4];
    int okl[4];
    for (int s = 0; s < 4; s++) {
        float ax = q[2 * s], ay = q[2 * s + 1], bx = q[2 * ((s + 1) % 4)], by = q[2 * ((s + 1) % 4) + 1];
        float len = sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
        okl[s] = 0;
        if (len < 10) continue;
        float ux = (bx - ax) / len, uy = (by - ay) / len, nx = uy, ny = -ux;
        float mx = (ax + bx) / 2, my = (ay + by) / 2;
        if (nx * (mx - cx) + ny * (my - cy) < 0) { nx = -nx; ny = -ny; }
        float reach = 0.012f * len + 4;
        double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
        int np = 0;
        float prof[64];
        for (int k = 0; k < 40; k++) {
            float t = 0.1f + 0.8f * k / 39.0f, px = ax + (bx - ax) * t, py = ay + (by - ay) * t;
            for (int j = 0; j < 64; j++) {
                float o = reach - 2 * reach * j / 63.0f;
                prof[j] = pix(m, px + nx * o, py + ny * o);
            }
            float s0 = crossing(prof, 64, 0, 63, 0);
            if (s0 < 0) {
                float lo = 1e9f;
                for (int j = 0; j < 64; j++) if (prof[j] < lo) lo = prof[j];
                (void)lo;
                continue;
            }
            /* the first light-to-dark crossing from outside (crossing() took the nearest to the start) */
            float o = reach - 2 * reach * s0 / 63.0f, ex = px + nx * o, ey = py + ny * o;
            sx += ex; sy += ey; sxx += ex * ex; syy += ey * ey; sxy += ex * ey; np++;
        }
        if (np < 8) continue;
        double mxx = sx / np, myy = sy / np, cxx = sxx / np - mxx * mxx, cyy = syy / np - myy * myy, cxy = sxy / np - mxx * myy;
        double ang = 0.5 * atan2(2 * cxy, cxx - cyy);
        lx[s] = mxx; ly[s] = myy; ldx[s] = cos(ang); ldy[s] = sin(ang);
        okl[s] = 1;
    }
    float r[8];
    memcpy(r, q, sizeof r);
    for (int c = 0; c < 4; c++) {                   /* corner c: side c-1 meets side c */
        int a = (c + 3) % 4, b = c;
        if (!okl[a] || !okl[b]) continue;
        double den = ldx[a] * ldy[b] - ldy[a] * ldx[b];
        if (fabs(den) < 1e-6) continue;
        double t = ((lx[b] - lx[a]) * ldy[b] - (ly[b] - ly[a]) * ldx[b]) / den;
        float x = (float)(lx[a] + ldx[a] * t), y = (float)(ly[a] + ldy[a] * t);
        float d = (x - q[2 * c]) * (x - q[2 * c]) + (y - q[2 * c + 1]) * (y - q[2 * c + 1]);
        if (d < 400) { r[2 * c] = x; r[2 * c + 1] = y; }
    }
    memcpy(q, r, sizeof r);
}

static int odd(float v) { return 2 * (int)floorf((v - 1) / 2 + 0.5f) + 1; }   /* the nearest odd number */

/* how well a grid read matches the parts every code has: the frame, the ring, the timing tracks (0..1) */
static float known_score(const uint8_t *g, int W, int H)
{
    int good = 0, all = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int v;
            if (x < 2 || y < 2 || x >= W - 2 || y >= H - 2) v = 1;
            else if (x == 2 || y == 2 || x == W - 3 || y == H - 3) v = 0;
            else if (y == 3 || y == H - 4) v = (x - 3) % 2 == 0;
            else if (x == 3 || x == W - 4) v = (y - 3) % 2 == 0;
            else continue;
            all++;
            good += g[y * W + x] == v;
        }
    return all ? (float)good / (float)all : 0;
}

/* a frame's quad to the bytes: the module count measured, a few near counts tried */
static int try_quad(const im_t *m, float *q, uint8_t *out, int outmax, wpc_info_t *info)
{
    refine_corners(m, q);
    fit_t f;
    f.m = m;
    if (hom_sq(&f.H, q)) return -1;
    /* the frame's thickness (two modules): its outer edge to its inner edge, across each side at five places */
    float th[4] = {0, 0, 0, 0};
    float prof[801];
    for (int sd = 0; sd < 4; sd++) {
        float v5[5];
        int nv = 0;
        for (int k = 0; k < 5; k++) {
            double c = 0.2 + 0.15 * k;
            for (int j = 0; j <= 800; j++) {
                double a = -0.05 + 0.2 * j / 800.0, u, v;
                if (sd == 0) { u = c; v = a; } else if (sd == 1) { u = c; v = 1 - a; }
                else if (sd == 2) { u = a; v = c; } else { u = 1 - a; v = c; }
                float ix, iy;
                hom_map(&f.H, u, v, &ix, &iy);
                prof[j] = pix(m, ix, iy);
            }
            float lo = 1e9f, hi = -1e9f;
            for (int j = 0; j <= 800; j++) { if (prof[j] < lo) lo = prof[j]; if (prof[j] > hi) hi = prof[j]; }
            float t = (lo + hi) / 2;
            /* the outer edge: the light-to-dark crossing nearest the quad's side (index 200) */
            int j = -1;
            for (int i = 1; i <= 800; i++)
                if (prof[i - 1] >= t && prof[i] < t && (j < 0 || abs(i - 200) < abs(j - 200))) j = i;
            if (j < 0 || abs(j - 200) > 120) continue;
            float a0 = j - 1 + (prof[j - 1] - t) / (prof[j - 1] - prof[j]);
            /* the inner edge: against the ring's own light (blur dims a ring one module wide) */
            float fmin = 1e9f;
            int k2 = j;
            while (k2 <= 800 && prof[k2] < t) { if (prof[k2] < fmin) fmin = prof[k2]; k2++; }
            while (k2 < 800 && prof[k2] < fmin + 0.25f * (hi - fmin)) k2++;
            int pk = k2;
            while (pk < 800 && prof[pk + 1] >= prof[pk] - 0.5f) pk++;
            float t2 = (fmin + prof[pk]) / 2;
            j = pk;
            while (j > 0 && prof[j - 1] >= t2) j--;
            if (j == 0 || pk >= 800 || prof[pk] - fmin < 15) continue;
            float a1 = j - 1 + (t2 - prof[j - 1]) / (prof[j] - prof[j - 1]);
            v5[nv++] = 0.2f * (a1 - a0) / 800.0f;
        }
        if (nv < 3) return -1;
        for (int a = 1; a < nv; a++)
            for (int b = a; b > 0 && v5[b] < v5[b - 1]; b--) { float x = v5[b]; v5[b] = v5[b - 1]; v5[b - 1] = x; }
        th[sd] = v5[nv / 2];
    }
    float West = 4.0f / (th[2] + th[3]), Hest = 4.0f / (th[0] + th[1]);
    if (West < 14 || Hest < 14 || West > 300 || Hest > 300) return -1;
    /* the timing tracks counted: W = 2 * dark runs + 1 */
    int Wc[3], Hc[3];
    for (int s = 0; s < 4; s++) {
        int horiz = s < 2;
        float est = horiz ? West : Hest, other = horiz ? Hest : West;
        int ns = (int)(est * 10) + 50;
        float *p = (float *)malloc(sizeof(float) * (size_t)ns);
        double r = 3.5 / other;
        for (int j = 0; j < ns; j++) {
            double a = (double)j / (ns - 1), u, v;
            if (s == 0) { u = a; v = r; } else if (s == 1) { u = a; v = 1 - r; }
            else if (s == 2) { u = r; v = a; } else { u = 1 - r; v = a; }
            float ix, iy;
            hom_map(&f.H, u, v, &ix, &iy);
            p[j] = pix(m, ix, iy);
        }
        int k = (int)(ns / est * 3), nt = 0;
        int n = 2 * runs(p, ns, k, (int)(ns / est * 0.3f), NULL, NULL, &nt) + 1;
        free(p);
        if (horiz) Wc[s] = n; else Hc[s - 2] = n;
    }
    Wc[2] = odd(West);
    Hc[2] = odd(Hest);
    DBG("quad %.0f,%.0f %.0f,%.0f %.0f,%.0f %.0f,%.0f  est %.1f x %.1f  W %d %d %d  H %d %d %d\n", q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7],
        West, Hest, Wc[0], Wc[1], Wc[2], Hc[0], Hc[1], Hc[2]);
    /* the sizes to try: the counts, and every odd number near the thickness's estimate; each read, scored by its
       frame and timing tracks, the best read through to the bytes */
    int ws[16], hs[16], nw = 0, nh = 0;
    for (int a = 0; a < 2; a++) {                   /* a count both sides agree on stands, whatever the estimate */
        if (fabsf(Wc[a] - West) <= 0.08f * West + 2 || Wc[0] == Wc[1]) ws[nw++] = Wc[a];
        if (fabsf(Hc[a] - Hest) <= 0.08f * Hest + 2 || Hc[0] == Hc[1]) hs[nh++] = Hc[a];
    }
    for (int v = odd(West * 0.93f); v <= odd(West * 1.08f) && nw < 16; v += 2) ws[nw++] = v;
    for (int v = odd(Hest * 0.93f); v <= odd(Hest * 1.08f) && nh < 16; v += 2) hs[nh++] = v;
    typedef struct { int W, H; float sc; } try_t;
    try_t t[256];
    int nt = 0;
    uint8_t *g = (uint8_t *)malloc(251 * 251);
    for (int a = 0; a < nw; a++)
        for (int b = 0; b < nh; b++) {
            int W = ws[a], H = hs[b], seen = 0;
            if (W < 21 || H < 21 || W > 251 || H > 251) continue;
            for (int i = 0; i < nt; i++) seen |= t[i].W == W && t[i].H == H;
            if (seen) continue;
            f.W = W; f.Hh = H;
            read_grid(&f, g);
            t[nt].W = W; t[nt].H = H; t[nt].sc = known_score(g, W, H);
            nt++;
        }
    for (int a = 1; a < nt; a++)
        for (int b = a; b > 0 && t[b].sc > t[b - 1].sc; b--) { try_t x = t[b]; t[b] = t[b - 1]; t[b - 1] = x; }
    for (int a = 0; a < nt && a < 3; a++) {
        DBG("  try %dx%d score %.3f\n", t[a].W, t[a].H, t[a].sc);
        if (t[a].sc < 0.7f) break;
        f.W = t[a].W; f.Hh = t[a].H;
        read_grid(&f, g);
        int n = grid_bytes(g, f.W, f.Hh, out, outmax, info);
        if (n >= 0) {
            if (info) memcpy(info->corner, q, sizeof info->corner);
            free(g);
            return n;
        }
    }
    free(g);
    return -1;
}

typedef struct { int id, n; int x0, y0, x1, y1; float area, q[8]; } cand_t;

int wpc_decode(const uint8_t *gray, int iw, int ih, uint8_t *out, int outmax, wpc_info_t *info)
{
    gf_init();
    if (iw < 32 || ih < 32) return -1;
    int fdiv = 1;
    while (iw / fdiv > 1800 || ih / fdiv > 1800) fdiv++;
    im_t m;
    m.w = iw / fdiv;
    m.h = ih / fdiv;
    m.g = (uint8_t *)malloc((size_t)m.w * m.h);
    for (int y = 0; y < m.h; y++)
        for (int x = 0; x < m.w; x++) {
            unsigned s = 0;
            for (int j = 0; j < fdiv; j++)
                for (int i = 0; i < fdiv; i++) s += gray[(y * fdiv + j) * iw + x * fdiv + i];
            m.g[y * m.w + x] = (uint8_t)(s / (unsigned)(fdiv * fdiv));
        }
    int W1 = m.w + 1, N = m.w * m.h;
    m.ii = (uint32_t *)calloc((size_t)W1 * (m.h + 1), sizeof(uint32_t));
    for (int y = 0; y < m.h; y++) {
        uint32_t row = 0;
        for (int x = 0; x < m.w; x++) {
            row += m.g[y * m.w + x];
            m.ii[(y + 1) * W1 + x + 1] = m.ii[y * W1 + x + 1] + row;
        }
    }
    int res = -1;
    int32_t *lab = (int32_t *)malloc(sizeof(int32_t) * (size_t)N), *stk = (int32_t *)malloc(sizeof(int32_t) * (size_t)N);
    int r = (m.w < m.h ? m.w : m.h) / 24;
    if (r < 4) r = 4;
    for (int pass = 0; pass < 2 && res < 0; pass++) {
        float k = pass ? 0.7f : 0.85f;
        for (int y = 0; y < m.h; y++)
            for (int x = 0; x < m.w; x++) {
                float mean = meanbox(&m, x, y, r), v = m.g[y * m.w + x];
                lab[y * m.w + x] = v < mean * k && mean - v > 8 ? -1 : 0;
            }
        cand_t cs[8];
        int nc = 0, id = 0;
        int minside = (m.w < m.h ? m.w : m.h) / 10;
        if (minside < 24) minside = 24;
        for (int i = 0; i < N; i++) {
            if (lab[i] != -1) continue;
            id++;
            int sp = 0, n = 0, x0 = m.w, y0 = m.h, x1 = 0, y1 = 0;
            stk[sp++] = i;
            lab[i] = id;
            while (sp) {
                int p = stk[--sp], x = p % m.w, y = p / m.w;
                n++;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
                if (x > 0 && lab[p - 1] == -1) { lab[p - 1] = id; stk[sp++] = p - 1; }
                if (x < m.w - 1 && lab[p + 1] == -1) { lab[p + 1] = id; stk[sp++] = p + 1; }
                if (y > 0 && lab[p - m.w] == -1) { lab[p - m.w] = id; stk[sp++] = p - m.w; }
                if (y < m.h - 1 && lab[p + m.w] == -1) { lab[p + m.w] = id; stk[sp++] = p + m.w; }
            }
            if (x1 - x0 < minside || y1 - y0 < minside) continue;
            /* the corners: the farthest from the middle, the farthest from that, the farthest each side of the line */
            double mx = 0, my = 0;
            int cnt = 0;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++)
                    if (lab[y * m.w + x] == id) { mx += x; my += y; cnt++; }
            mx /= cnt; my /= cnt;
            float p[8] = {0};
            double best = -1;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++)
                    if (lab[y * m.w + x] == id) {
                        double d = (x - mx) * (x - mx) + (y - my) * (y - my);
                        if (d > best) { best = d; p[0] = (float)x; p[1] = (float)y; }
                    }
            best = -1;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++)
                    if (lab[y * m.w + x] == id) {
                        double d = (x - p[0]) * (x - p[0]) + (y - p[1]) * (y - p[1]);
                        if (d > best) { best = d; p[2] = (float)x; p[3] = (float)y; }
                    }
            double bp = 0, bn = 0;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++)
                    if (lab[y * m.w + x] == id) {
                        double d = (p[2] - p[0]) * (y - p[1]) - (p[3] - p[1]) * (x - p[0]);
                        if (d > bp) { bp = d; p[4] = (float)x; p[5] = (float)y; }
                        if (d < bn) { bn = d; p[6] = (float)x; p[7] = (float)y; }
                    }
            if (bp <= 0 || bn >= 0) continue;
            /* clockwise on the screen (y down), as the unit square's corners go */
            float cx = (p[0] + p[2] + p[4] + p[6]) / 4, cy = (p[1] + p[3] + p[5] + p[7]) / 4, ang[4];
            int ord[4] = {0, 1, 2, 3};
            for (int c = 0; c < 4; c++) ang[c] = atan2f(p[2 * c + 1] - cy, p[2 * c] - cx);
            for (int a = 1; a < 4; a++)
                for (int b = a; b > 0 && ang[ord[b]] < ang[ord[b - 1]]; b--) { int t = ord[b]; ord[b] = ord[b - 1]; ord[b - 1] = t; }
            cand_t c;
            for (int a = 0; a < 4; a++) { c.q[2 * a] = p[2 * ord[a]]; c.q[2 * a + 1] = p[2 * ord[a] + 1]; }
            float area = 0;
            for (int a = 0; a < 4; a++) {
                int b = (a + 1) % 4;
                area += c.q[2 * a] * c.q[2 * b + 1] - c.q[2 * b] * c.q[2 * a + 1];
            }
            area = fabsf(area) / 2;
            int ccx = (int)cx, ccy = (int)cy;
            if (area < 400 || n > 0.45f * area || lab[ccy * m.w + ccx] == id) continue;
            c.id = id; c.n = n; c.area = area;
            if (nc < 8) cs[nc++] = c;
            else {
                int s = 0;
                for (int a = 1; a < 8; a++) if (cs[a].area < cs[s].area) s = a;
                if (cs[s].area < area) cs[s] = c;
            }
        }
        for (int a = 1; a < nc; a++)
            for (int b = a; b > 0 && cs[b].area > cs[b - 1].area; b--) { cand_t t = cs[b]; cs[b] = cs[b - 1]; cs[b - 1] = t; }
        /* found small, read at full size */
        im_t full = {(uint8_t *)gray, iw, ih, NULL};
        for (int a = 0; a < nc && res < 0; a++) {
            for (int i = 0; i < 8; i++) cs[a].q[i] = (cs[a].q[i] + 0.5f) * (float)fdiv - 0.5f;
            res = try_quad(&full, cs[a].q, out, outmax, info);
        }
    }
    free(lab);
    free(stk);
    free(m.ii);
    free(m.g);
    return res;
}
