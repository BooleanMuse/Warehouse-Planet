/* SPDX-License-Identifier: MPL-2.0
 * WPC1 test: payloads coded, drawn on a card at 600 dpi with art around, "photographed" (turned, in perspective,
 * the lens bending it, blurred, noisy, lit unevenly, a coffee ring and a fold on it) and read back.
 *   gcc -O2 -I../src wpc_test.c ../src/wpcode.c -lm -o wpc_test && ./wpc_test [cases] [outdir]
 * Exit 0 when nine in ten read back right (the harshest: dots under 5 px and a heavy blur). */
#include "wpcode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static uint32_t rs = 12345;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static double fr(double a, double b) { return a + (b - a) * (rnd() % 100000) / 100000.0; }
static double gauss(void) { double u = fr(1e-6, 1), v = fr(0, 1); return sqrt(-2 * log(u)) * cos(6.2831853 * v); }

/* 3x3 homography from 4 points (src -> dst) by solving the 8x8 system */
static void homog(const double *s, const double *d, double *H)
{
    double A[8][9];
    for (int i = 0; i < 4; i++) {
        double x = s[2 * i], y = s[2 * i + 1], u = d[2 * i], v = d[2 * i + 1];
        double r1[9] = {x, y, 1, 0, 0, 0, -u * x, -u * y, u}, r2[9] = {0, 0, 0, x, y, 1, -v * x, -v * y, v};
        memcpy(A[2 * i], r1, sizeof r1);
        memcpy(A[2 * i + 1], r2, sizeof r2);
    }
    for (int c = 0; c < 8; c++) {
        int p = c;
        for (int r = c + 1; r < 8; r++) if (fabs(A[r][c]) > fabs(A[p][c])) p = r;
        for (int k = 0; k < 9; k++) { double t = A[c][k]; A[c][k] = A[p][k]; A[p][k] = t; }
        for (int r = 0; r < 8; r++) {
            if (r == c) continue;
            double f = A[r][c] / A[c][c];
            for (int k = c; k < 9; k++) A[r][k] -= f * A[c][k];
        }
    }
    for (int i = 0; i < 8; i++) H[i] = A[i][8] / A[i][i];
    H[8] = 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int cases = argc > 1 ? atoi(argv[1]) : 40;
    const char *dir = argc > 2 ? argv[2] : NULL;
    const int CW = 1500, CH = 2100;                    /* the card at 600 dpi */
    uint8_t *card = malloc(CW * CH), *mods = malloc(251 * 251), data[8000], got[8000];
    int ok = 0, PW = 2400, PH = 1800;
    uint8_t *photo = malloc(PW * PH);
    float *tmp = malloc(sizeof(float) * PW * PH);
    for (int c = 0; c < cases; c++) {
        /* the code: a module 8..14 px (0.34..0.59 mm), the panel 56 x 40..66 mm */
        int mpx = 8 + (int)(rnd() % 7), pw = 1320, ph = 940 + (int)(rnd() % 620);
        int W = (pw / mpx) | 1, H = (ph / mpx) | 1;
        if (W > 251) W = 251;
        if (H > 251) H = 251;
        int cap = wpc_capacity(W, H), n = (int)(cap * fr(0.3, 1.0));
        for (int i = 0; i < n; i++) data[i] = (uint8_t)rnd();
        if (wpc_encode(data, n, W, H, mods)) { printf("encode failed\n"); return 1; }
        /* the card: paper, art strokes everywhere but the code's quiet zone, the code as round dots */
        int ox = (CW - W * mpx) / 2, oy = CH - 90 - H * mpx, q = 4 * mpx;
        for (int i = 0; i < CW * CH; i++) card[i] = 235;
        for (int k = 0; k < 60; k++) {
            int x0 = rnd() % CW, y0 = rnd() % CH, r = 20 + rnd() % 160, t = 6 + rnd() % 14;
            for (int y = y0 - r - t; y <= y0 + r + t; y++)
                for (int x = x0 - r - t; x <= x0 + r + t; x++) {
                    if (x < 0 || y < 0 || x >= CW || y >= CH) continue;
                    if (x > ox - q && x < ox + W * mpx + q && y > oy - q && y < oy + H * mpx + q) continue;
                    double d = hypot(x - x0, y - y0);
                    if (fabs(d - r) < t / 2.0) card[y * CW + x] = 30;
                }
        }
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (!mods[y * W + x]) continue;
                int solid = x < 2 || y < 2 || x >= W - 2 || y >= H - 2 || (x >= 4 && x <= 6 && y >= 4 && y <= 6);
                for (int j = 0; j < mpx; j++)
                    for (int i = 0; i < mpx; i++) {
                        double dx = i + 0.5 - mpx / 2.0, dy = j + 0.5 - mpx / 2.0;
                        if (solid || dx * dx + dy * dy <= (0.46 * mpx) * (0.46 * mpx))
                            card[(oy + y * mpx + j) * CW + ox + x * mpx + i] = 25;
                    }
            }
        /* the photo: the card somewhere in it, turned any way, in perspective */
        double sc = fr(0.55, 0.95) * PH / CH, ang = fr(0, 6.2831853), cx = PW / 2 + fr(-150, 150), cy = PH / 2 + fr(-100, 100);
        double src[8] = {0, 0, CW, 0, CW, CH, 0, CH}, dst[8];
        for (int i = 0; i < 4; i++) {
            double x = (src[2 * i] - CW / 2) * sc, y = (src[2 * i + 1] - CH / 2) * sc;
            double tilt = 1 + fr(-0.12, 0.12);
            dst[2 * i] = cx + (x * cos(ang) - y * sin(ang)) * tilt;
            dst[2 * i + 1] = cy + (x * sin(ang) + y * cos(ang)) * tilt;
        }
        {   /* the code all inside the photo, with room around it */
            double cx0[4] = {ox - q, ox + W * mpx + q, ox + W * mpx + q, ox - q}, cy0[4] = {oy - q, oy - q, oy + H * mpx + q, oy + H * mpx + q};
            double Hf[9];
            homog(src, dst, Hf);
            int out = 0;
            for (int i = 0; i < 4; i++) {
                double z = Hf[6] * cx0[i] + Hf[7] * cy0[i] + Hf[8], X = (Hf[0] * cx0[i] + Hf[1] * cy0[i] + Hf[2]) / z, Y = (Hf[3] * cx0[i] + Hf[4] * cy0[i] + Hf[5]) / z;
                out |= X < 20 || Y < 20 || X > PW - 20 || Y > PH - 20;
            }
            if (out) { c--; continue; }
        }
        double Hi[9];
        homog(dst, src, Hi);                          /* photo -> card */
        double k1 = fr(-0.06, 0.06), blur = fr(0.6, 1.8), noise = fr(2, 9), g0 = fr(0.55, 1), g1 = fr(0.55, 1);
        double ringx = ox + W * mpx * fr(0.2, 0.8), ringy = oy + H * mpx * fr(0.2, 0.8), ringr = fr(100, 300);
        double fa = fr(0, 3.14), fd = fr(-300, 300);
        for (int y = 0; y < PH; y++)
            for (int x = 0; x < PW; x++) {
                /* the lens: the point the photo shows here sits nearer or farther from the middle */
                double nx = (x - PW / 2.0) / PW, ny = (y - PH / 2.0) / PW, r2 = nx * nx + ny * ny;
                double ux = PW / 2.0 + nx * (1 + k1 * r2) * PW, uy = PH / 2.0 + ny * (1 + k1 * r2) * PW;
                double z = Hi[6] * ux + Hi[7] * uy + Hi[8], X = (Hi[0] * ux + Hi[1] * uy + Hi[2]) / z, Y = (Hi[3] * ux + Hi[4] * uy + Hi[5]) / z;
                double v = 70;                            /* the table */
                if (X >= 0 && Y >= 0 && X < CW - 1 && Y < CH - 1) {
                    /* a small box filter over the card pixels this photo pixel covers */
                    int n2 = 0; double s = 0, rad = 0.5 / sc;
                    for (double yy = Y - rad; yy <= Y + rad; yy += 1)
                        for (double xx = X - rad; xx <= X + rad; xx += 1) {
                            int ix = (int)xx, iy = (int)yy;
                            if (ix < 0 || iy < 0 || ix >= CW || iy >= CH) continue;
                            s += card[iy * CW + ix]; n2++;
                        }
                    v = n2 ? s / n2 : 235;
                    double d = hypot(X - ringx, Y - ringy);
                    if (fabs(d - ringr) < 25) v *= 0.72;  /* the coffee ring */
                    else if (d < ringr) v *= 0.93;
                    if (fabs((X - CW / 2) * cos(fa) + (Y - CH / 2) * sin(fa) - fd) < 3) v *= 0.6;   /* the fold */
                }
                v *= g0 + (g1 - g0) * (double)x / PW;    /* the light */
                tmp[y * PW + x] = (float)v;
            }
        /* the blur (a box, three times: near a gaussian) and the noise */
        int br = (int)(blur + 0.5);
        for (int pass = 0; pass < 3 && br > 0; pass++) {
            for (int y = 0; y < PH; y++) {
                float row[2400];
                for (int x = 0; x < PW; x++) {
                    float s = 0; int n2 = 0;
                    for (int k = -br; k <= br; k++) { int xx = x + k; if (xx >= 0 && xx < PW) { s += tmp[y * PW + xx]; n2++; } }
                    row[x] = s / n2;
                }
                memcpy(tmp + y * PW, row, sizeof(float) * PW);
            }
            for (int x = 0; x < PW; x++) {
                static float col[1800];
                for (int y = 0; y < PH; y++) {
                    float s = 0; int n2 = 0;
                    for (int k = -br; k <= br; k++) { int yy = y + k; if (yy >= 0 && yy < PH) { s += tmp[yy * PW + x]; n2++; } }
                    col[y] = s / n2;
                }
                for (int y = 0; y < PH; y++) tmp[y * PW + x] = col[y];
            }
        }
        for (int i = 0; i < PW * PH; i++) {
            double v = tmp[i] + gauss() * noise;
            photo[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        wpc_info_t info;
        memset(&info, 0, sizeof info);
        int r = wpc_decode(photo, PW, PH, got, sizeof got, &info);
        int good = r == n && !memcmp(got, data, n);
        ok += good;
        printf("%2d  grid %3dx%-3d  %4d bytes  module %2d px -> %.1f px  k1 %+.3f  blur %.1f  noise %.0f  %s (fixed %d)\n",
               c, W, H, n, mpx, mpx * sc, k1, blur, noise, good ? "ok" : r < 0 ? "NOT READ" : "WRONG", info.fixed);
        if (dir && (!good || c < 2)) {
            char p[512];
            snprintf(p, sizeof p, "%s/case%02d.pgm", dir, c);
            FILE *f = fopen(p, "wb");
            fprintf(f, "P5 %d %d 255\n", PW, PH);
            fwrite(photo, 1, PW * PH, f);
            fclose(f);
        }
    }
    printf("%d of %d read\n", ok, cases);
    return ok * 10 >= cases * 9 ? 0 : 1;           /* the harshest photos (dots under 5 px, heavy blur) may fail */
}
