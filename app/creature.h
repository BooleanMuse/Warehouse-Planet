/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: a sound's creature and its tag. In place of its name, every sound shows a small original creature
 * (a flat, bright, mirrored totem, mask or blob, after the way 90s computer artists and rave flyers drew theirs) and a
 * graffiti tag: letters made of thick slanted strokes, two-tone, outlined, with a 3D shadow, never meant to be read.
 * Both come from the sound's name (cr_seed), so a sound is the same creature wherever it shows, on the FM-1 and in the
 * companion app (which includes this file as it is: plain C that C++ also takes).
 *   cr_make(&img, seed, ms, level 0..1000) draws the creature's frame at that time (it bobs, steps, waves, blinks,
 *   and opens its mouth with the sound) into 20 x 20 palette indices; tag_make(seed, w, h) draws the tag. */
#pragma once
#include <stdint.h>

#ifndef CR_POOL
#define CR_POOL                          /* (the FM-1 puts the buffers in its pool: PLAT_POOL) */
#endif
#define CR_W 20
#define CR_H 20
#define TAG_MAXW 96
#define TAG_MAXH 24

typedef struct {
    uint8_t px[CR_H][CR_W];              /* 0: clear, 1: outline, 2..6: its five colours, 7: eye white */
    uint8_t rgb[8][3];
} cr_img_t;

static uint32_t cr_s = 1u;
static uint32_t cr_r(void)
{
    cr_s ^= cr_s << 13;
    cr_s ^= cr_s >> 17;
    cr_s ^= cr_s << 5;
    return cr_s;
}
static int cr_n(int n) { return n > 0 ? (int)(cr_r() % (uint32_t)n) : 0; }

static uint32_t cr_seed(const char *name, int len)   /* a sound's seed: its name */
{
    uint32_t h = 2166136261u;
    int i;
    for (i = 0; i < len && name[i]; i++)
        h = (h ^ (uint8_t)name[i]) * 16777619u;
    return h ? h : 1u;
}

static void cr_start(uint32_t seed, uint32_t salt)
{
    cr_s = (seed * 2654435761u) ^ salt;
    if (!cr_s)
        cr_s = 1u;
    cr_r();
    cr_r();
}

/* the bright, flat colours: yellows, magentas, cyans, reds, greens, blues */
#define CR_NPAL 14
static const uint8_t CR_PAL[CR_NPAL][3] = {
    {255, 220, 0}, {240, 40, 140}, {40, 200, 240}, {230, 30, 40}, {60, 200, 70}, {40, 70, 230}, {255, 130, 0},
    {255, 150, 200}, {180, 235, 40}, {140, 70, 210}, {250, 250, 250}, {0, 165, 150}, {120, 180, 255}, {255, 205, 150}};

static void cr_colours(uint8_t (*rgb)[3], int first, int n)   /* n distinct colours into rgb[first..] */
{
    int used[CR_NPAL] = {0}, i, k;
    for (i = 0; i < n; i++) {
        int c = cr_n(CR_NPAL);
        for (k = 0; k < CR_NPAL && used[c]; k++)
            c = (c + 5) % CR_NPAL;
        used[c] = 1;
        rgb[first + i][0] = CR_PAL[c][0];
        rgb[first + i][1] = CR_PAL[c][1];
        rgb[first + i][2] = CR_PAL[c][2];
    }
}

static int cr_isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

/* ------------------------------------------------------------------ the creature --- */
static cr_img_t *cr_o;
static int cr_dy;                        /* the whole body's bob */

static void cr_set(int x, int y, int c)
{
    y += cr_dy;
    if (x >= 1 && x < CR_W - 1 && y >= 1 && y < CR_H - 1)
        cr_o->px[y][x] = (uint8_t)c;
}
static void cr_pair(int d, int y, int c)  /* two pixels, d from the middle line on each side */
{
    cr_set(9 - d, y, c);
    cr_set(10 + d, y, c);
}
static void cr_span(int y, int hw, int c)
{
    int i;
    for (i = 0; i < hw; i++)
        cr_pair(i, y, c);
}
static void cr_trap(int y0, int y1, int hw0, int hw1, int c)   /* a trapezoid down the middle (a rect, a triangle) */
{
    int y, d = y1 > y0 ? y1 - y0 : 1;
    for (y = y0; y <= y1; y++)
        cr_span(y, hw0 + (hw1 - hw0) * (y - y0) / d, c);
}
static void cr_oval(int cy, int ry, int hw, int c)
{
    int dy;
    for (dy = -ry; dy <= ry; dy++)
        cr_span(cy + dy, (hw * cr_isqrt((ry * ry - dy * dy) * 16 + 8) + 2 * ry) / (4 * ry), c);
}
static void cr_disc2(int d, int cy, int r, int c)   /* a pair of discs, their middles d from the line */
{
    int dx, dy;
    for (dy = -r; dy <= r; dy++)
        for (dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2)
                cr_pair(d + dx, cy + dy, c);
}

static void cr_eyes(int y, int d, int kind, int blink, int col)   /* a pair of eyes */
{
    if (blink) {
        cr_pair(d - 1, y, 1);
        cr_pair(d, y, 1);
        cr_pair(d + 1, y, 1);
        return;
    }
    switch (kind) {
    case 0:                              /* big round, a pupil looking in */
        cr_disc2(d, y, 2, 7);
        cr_pair(d - 1, y, 1);
        cr_pair(d - 1, y - 1, 1);
        break;
    case 1:                              /* rings: white, a colour, a dark middle */
        cr_disc2(d, y, 2, 7);
        cr_disc2(d, y, 1, col);
        cr_pair(d, y, 1);
        break;
    case 2:                              /* tall ovals with a shine */
        cr_pair(d, y - 2, 7), cr_pair(d + 1, y - 2, 7);
        cr_pair(d - 1, y - 1, 7), cr_pair(d, y - 1, 1), cr_pair(d + 1, y - 1, 1), cr_pair(d + 2, y - 1, 7);
        cr_pair(d - 1, y, 7), cr_pair(d, y, 1), cr_pair(d + 1, y, 7), cr_pair(d + 2, y, 7);
        cr_pair(d, y + 1, 7), cr_pair(d + 1, y + 1, 7);
        break;
    default:                             /* slits */
        cr_pair(d - 1, y, 7), cr_pair(d, y, 1), cr_pair(d + 1, y, 7);
        break;
    }
}

static void cr_mouth(int y, int hw, int open, int kind)
{
    int i;
    if (open > 0) {                      /* it sings: an open mouth, wider with the sound */
        cr_span(y, hw, 1);
        cr_span(y + 1, hw - 1, 1);
        if (open > 1)
            cr_span(y + 2, hw - 2 > 0 ? hw - 2 : 1, 1), cr_pair(0, y + 1, 4);
        return;
    }
    if (kind == 0) {                     /* a smile */
        cr_pair(hw, y - 1, 1);
        for (i = 0; i < hw; i++)
            cr_pair(i, y, 1);
    } else if (kind == 1) {              /* a small o */
        cr_pair(0, y, 1);
    } else {                             /* a straight line with teeth */
        cr_span(y, hw, 1);
        cr_pair(0, y + 1, 7);
        if (hw > 2)
            cr_pair(2, y + 1, 7);
    }
}

static void cr_outline(void)
{
    int x, y;
    for (y = 0; y < CR_H; y++)
        for (x = 0; x < CR_W; x++)
            if (!cr_o->px[y][x] && ((x > 0 && cr_o->px[y][x - 1] > 1) || (x < CR_W - 1 && cr_o->px[y][x + 1] > 1) ||
                                    (y > 0 && cr_o->px[y - 1][x] > 1) || (y < CR_H - 1 && cr_o->px[y + 1][x] > 1)))
                cr_o->px[y][x] = 1;
}

static void cr_make(cr_img_t *o, uint32_t seed, uint32_t ms, int level)
{
    int x, y, plan, period, ph, arm, blink, open, eye, mouth, i;
    for (y = 0; y < CR_H; y++)
        for (x = 0; x < CR_W; x++)
            o->px[y][x] = 0;
    cr_o = o;
    cr_start(seed, 0xC0FFEEu);
    o->rgb[0][0] = o->rgb[0][1] = o->rgb[0][2] = 0;
    o->rgb[1][0] = 22, o->rgb[1][1] = 16, o->rgb[1][2] = 44;
    o->rgb[7][0] = o->rgb[7][1] = o->rgb[7][2] = 255;
    cr_colours(o->rgb, 2, 5);
    plan = cr_n(3);
    period = 360 + cr_n(5) * 90;
    eye = cr_n(4);
    mouth = cr_n(3);
    ph = (int)((ms / (uint32_t)(period / 2)) & 3u);
    cr_dy = (ph == 1 || ph == 3) ? 1 : 0;
    arm = ph < 2 ? -1 : 1;
    blink = (ms + seed % 4000u) % 3400u < 130u;
    open = level > 450 ? 2 : level > 120 ? 1 : 0;
    if (plan == 0) {                     /* a totem: three or four blocks stacked, eyes on top, arms, feet */
        int nseg = 3 + cr_n(2), yy = 2, top = 0, mid = 0;
        int hs[4], hw0[4], hw1[4], cs[4], deco[4];
        int ant = cr_n(3), feet = cr_n(2), arms = cr_n(3);
        for (i = 0; i < nseg; i++) {
            hs[i] = nseg == 3 ? 4 + cr_n(2) : 3 + cr_n(2);
            hw0[i] = 3 + cr_n(5);
            hw1[i] = cr_n(3) ? hw0[i] : 2 + cr_n(6);
            cs[i] = 2 + cr_n(5);
            deco[i] = cr_n(5);
        }
        if (ant == 1) {                  /* a stalk and a ball */
            cr_pair(0, 2, 2 + cr_n(5));
            yy = 3;
        } else if (ant == 2) {           /* horns */
            cr_pair(4, 1, cs[0]), cr_pair(4, 2, cs[0]), cr_pair(3, 2, cs[0]);
        }
        for (i = 0; i < nseg && yy < 17; i++) {
            int y1 = yy + hs[i] - 1 < 16 ? yy + hs[i] - 1 : 16;
            int mhw = hw0[i] > hw1[i] ? hw0[i] : hw1[i];
            cr_trap(yy, y1, hw0[i], hw1[i], cs[i]);
            if (deco[i] == 1)            /* stripes */
                for (y = yy + 1; y <= y1; y += 2)
                    cr_span(y, (hw0[i] + hw1[i]) / 2 - 1, cs[(i + 1) % nseg]);
            else if (deco[i] == 2 && y1 - yy >= 2)   /* a pair of dots */
                cr_disc2(mhw / 2, (yy + y1) / 2, 0, cs[(i + 2) % nseg]);
            else if (deco[i] == 3)       /* a diamond down the middle */
                cr_pair(0, (yy + y1) / 2, cs[(i + 1) % nseg]), cr_pair(0, (yy + y1) / 2 - 1, 7);
            if (i == 0)
                top = yy + (y1 - yy) / 2;
            if (i == 1) {
                mid = yy + 1;
                if (arms) {              /* arms out, waving */
                    int d;
                    for (d = mhw; d < mhw + 3; d++)
                        cr_pair(d, mid + (d > mhw ? arm : 0), 1);
                    cr_pair(mhw + 3, mid + arm, arms == 1 ? cs[0] : 7);
                    cr_pair(mhw + 3, mid + arm - 1, arms == 1 ? cs[0] : 7);
                }
            }
            yy = y1 + 1;
        }
        if (yy < 18) {                   /* feet, stepping */
            int f = feet ? 3 : 2;
            cr_set(9 - f, yy, 1), cr_set(10 + f, yy, 1);
            cr_set(9 - f - (arm > 0), yy + (arm < 0 ? 0 : 0), 1);
            cr_pair(f, yy + 1 > 17 ? 17 : yy + 1, cs[0]);
            cr_pair(f + 1, yy + 1 > 17 ? 17 : yy + 1, cs[0]);
        }
        cr_eyes(top, 2 + (hw0[0] > 5), eye, blink, cs[1 % nseg]);
        if (hs[0] >= 4)
            cr_mouth(top + 2, 2, open, mouth);
        (void)mid;
    } else if (plan == 1) {              /* a mask: a big face, ears or horns, round eyes, cheeks */
        int shape = cr_n(4), ear = cr_n(4), c0 = 2, c1 = 3 + cr_n(4), cheek = cr_n(2), crown = cr_n(3);
        if (ear == 1)                    /* round ears (a bear, a mouse) */
            cr_disc2(6, 5, 2 + cr_n(2), c1);
        else if (ear == 2)               /* horns */
            cr_trap(2, 6, 0, 0, c1), cr_pair(6, 3, c1), cr_pair(7, 2, c1), cr_pair(6, 4, c1), cr_pair(5, 5, c1);
        else if (ear == 3)               /* goggles on top */
            cr_disc2(4, 4, 2, c1), cr_disc2(4, 4, 1, 7);
        switch (shape) {
        case 0: cr_trap(5, 17, 7, 7, c0); break;              /* square */
        case 1: cr_oval(11, 6, 8, c0); break;                 /* round */
        case 2: cr_trap(5, 17, 8, 1, c0); break;              /* a triangle, point down */
        default: cr_trap(5, 17, 5, 8, c0); break;             /* wide at the jaw */
        }
        if (crown == 1)                  /* a crown of dots */
            for (i = 0; i < 4; i++)
                cr_pair(i * 2, 5, i & 1 ? c1 : 7);
        else if (crown == 2)             /* a band */
            cr_span(6, shape == 2 ? 6 : 6, c1);
        cr_eyes(9, 3, eye, blink, c1);
        if (cheek)
            cr_disc2(5, 12, 0, 3 + (c1 - 2) % 4), cr_pair(6, 12, 3 + (c1 - 2) % 4);
        cr_pair(0, 11, c1);              /* the nose */
        cr_mouth(shape == 2 ? 13 : 14, shape == 2 ? 2 : 3, open, mouth);
    } else {                             /* a blob: a round body, an antenna, big eyes, small waving hands and feet */
        int c0 = 2, c1 = 3, hw = 6 + cr_n(3), ant = cr_n(3);
        if (ant == 0)
            cr_pair(0, 2, c1), cr_pair(0, 3, 1), cr_pair(0, 4, 1);
        else if (ant == 1)
            cr_pair(4, 2, c1), cr_pair(3, 3, 1), cr_pair(3, 4, 1);
        cr_oval(10, 6, hw, c0);
        cr_pair(hw, 11 + arm, c0), cr_pair(hw + 1, 11 + arm, c0), cr_pair(hw + 1, 10 + arm, c0);   /* hands */
        cr_pair(3, 16, c1), cr_pair(4, 16, c1), cr_pair(4, 17, c1), cr_pair(5, 17, c1);           /* feet */
        if (cr_n(2))                     /* a belly patch */
            cr_oval(13, 2, 3, 4);
        cr_eyes(8, 3, eye == 3 ? 0 : eye, blink, c1);
        if (eye == 3 && !blink)          /* goggles over them */
            cr_span(6, hw - 1, c1);
        cr_mouth(11, 2, open, mouth);
    }
    cr_dy = 0;
    cr_outline();
}

/* ------------------------------------------------------------------------- the tag --- */
static uint8_t tag_px[TAG_MAXH][TAG_MAXW] CR_POOL;   /* 0: clear, 1: outline, 2/3: the fill's two tones, 4: the 3D shadow, 5: a shine */
static uint8_t tag_rgb[6][3];
static int tag_w, tag_h;

static void tag_dot(int x, int y, int r)
{
    int dx, dy;
    for (dy = -r; dy <= r; dy++)
        for (dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r && x + dx >= 1 && x + dx < tag_w - 3 && y + dy >= 1 && y + dy < tag_h - 3)
                tag_px[y + dy][x + dx] = 2;
}
static void tag_line(int x0, int y0, int x1, int y1, int r)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1, n = dx > dy ? dx : dy, i;
    if (n == 0)
        n = 1;
    for (i = 0; i <= n; i++)
        tag_dot(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, r);
}

static void tag_make(uint32_t seed, int w, int h)
{
    int x, y, i, k, n, r, slant, lw, span, base, top;
    int hx[2] = {0, 0}, hy[2] = {0, 0};
    tag_w = w > TAG_MAXW ? TAG_MAXW : w;
    tag_h = h > TAG_MAXH ? TAG_MAXH : h;
    for (y = 0; y < TAG_MAXH; y++)
        for (x = 0; x < TAG_MAXW; x++)
            tag_px[y][x] = 0;
    cr_start(seed, 0x7A6u);
    cr_colours(tag_rgb, 2, 2);
    if (cr_n(2)) {                       /* outline: dark, or a colour of its own */
        tag_rgb[1][0] = 20, tag_rgb[1][1] = 14, tag_rgb[1][2] = 30;
        cr_colours(tag_rgb, 4, 1);
    } else {
        cr_colours(tag_rgb, 1, 1);
        tag_rgb[4][0] = 20, tag_rgb[4][1] = 14, tag_rgb[4][2] = 30;
    }
    tag_rgb[5][0] = tag_rgb[5][1] = tag_rgb[5][2] = 255;
    n = tag_w < 44 ? 3 : 3 + cr_n(3);
    r = tag_h >= 22 ? 2 : 1;
    slant = 30 + cr_n(70);               /* italic, /256 a row */
    top = 1 + r;
    base = tag_h - 4 - r;
    span = tag_w - 6 - 2 * r;
    lw = span * 5 / (4 * n);
    for (i = 0; i < n; i++) {            /* the letters: strokes between the corners and middles of a box, jittered */
        int x0 = 2 + r + (n > 1 ? (span - lw) * i / (n - 1) : 0);
        int bounce = cr_n(3) - 1, ns = 2 + cr_n(2), prev = -1;
        int y0 = top + (bounce > 0 ? bounce : 0), y1 = base + (bounce < 0 ? bounce : 0);
        for (k = 0; k < ns; k++) {
            int a = k == 0 && cr_n(5) < 3 ? 0 : cr_n(9), b = cr_n(9);
            int ax, ay, bx, by;
            if (k == 0 && a == 0)
                b = 6 + cr_n(2) * 0;     /* a stem down the left */
            if (b == a)
                b = (b + 4) % 9;
            if (prev >= 0 && cr_n(2))
                a = prev;
            ax = x0 + (a % 3) * lw / 2 + cr_n(3) - 1, ay = y0 + (a / 3) * (y1 - y0) / 2;
            bx = x0 + (b % 3) * lw / 2 + cr_n(3) - 1, by = y0 + (b / 3) * (y1 - y0) / 2;
            ax += (tag_h / 2 - ay) * slant / 256, bx += (tag_h / 2 - by) * slant / 256;
            tag_line(ax, ay, bx, by, r);
            prev = b;
            if (i == n - 1 && k == ns - 1)
                hx[0] = bx, hy[0] = by;
            if (i == 0 && k == 0)
                hx[1] = ax, hy[1] = ay;
        }
    }
    if (cr_n(3)) {                       /* an arrow out of the last letter, up and right */
        int ex = tag_w - 5 - r, ey = top + cr_n(3);
        tag_line(hx[0], hy[0], ex, ey, r > 1 ? 1 : r);
        tag_line(ex, ey, ex - 3 - r, ey, r > 1 ? 1 : 0);
        tag_line(ex, ey, ex - 1, ey + 3 + r, r > 1 ? 1 : 0);
    }
    if (cr_n(2))                         /* a spike off the first */
        tag_line(hx[1], hy[1], hx[1] - 2, 1, 0);
    if (cr_n(3) == 0)                    /* a swoosh under */
        tag_line(3 + r, base + 1, tag_w * 2 / 3, base + 1, 0);
    for (y = 0; y < tag_h; y++)          /* two tones: the top and the bottom */
        for (x = 0; x < tag_w; x++)
            if (tag_px[y][x] == 2 && y > tag_h * 9 / 20)
                tag_px[y][x] = 3;
    for (i = 0; i < 3; i++) {            /* a few shines */
        x = 2 + cr_n(tag_w - 4), y = 1 + cr_n(tag_h / 2);
        if (tag_px[y][x] >= 2)
            tag_px[y][x] = 5;
    }
    for (y = 0; y < tag_h; y++)          /* the outline */
        for (x = 0; x < tag_w; x++) {
            int dx, dy, hit = 0;
            if (tag_px[y][x])
                continue;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++)
                    if (y + dy >= 0 && y + dy < tag_h && x + dx >= 0 && x + dx < tag_w && (tag_px[y + dy][x + dx] == 2 ||
                        tag_px[y + dy][x + dx] == 3 || tag_px[y + dy][x + dx] == 5))
                        hit = 1;
            if (hit)
                tag_px[y][x] = 6;        /* (6 for now: made 1 below, so it does not grow itself) */
        }
    for (y = tag_h - 1; y >= 0; y--)     /* the shadow, down and right */
        for (x = tag_w - 1; x >= 0; x--) {
            if (tag_px[y][x] == 6)
                tag_px[y][x] = 1;
            if (!tag_px[y][x] && y >= 2 && x >= 2 && tag_px[y - 2][x - 2] && tag_px[y - 2][x - 2] != 4)
                tag_px[y][x] = 4;
        }
    for (y = 0; y < tag_h; y++)
        for (x = 0; x < tag_w; x++)
            if (tag_px[y][x] == 6)
                tag_px[y][x] = 1;
}
