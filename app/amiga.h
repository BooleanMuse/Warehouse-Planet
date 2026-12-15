/* SPDX-License-Identifier: MPL-2.0 */
/* WORKBENCH + CRACKTRO: the screen dressed as a 1990s home-computer desktop (pages are windows: a striped title bar,
 * gadgets, bevels, the blue of that desktop) and the demo effects of that scene, done the way they were done then:
 * no trigonometry while drawing, only a sine table looked up and summed, colours cycled through a small palette, one
 * colour a raster line (the copper bar), every coordinate an integer.
 *   starfield + sine scroller: the title
 *   a page change: a copper bar wipes the new page in
 *   plasma with colour cycling: behind the big mascot, faster and brighter as the track plays
 *   starfield (still), dot tunnel (the sequencer runs), twister (DJ): behind the scope, moved by the mix
 * Part of app.c's build (after the palette, before header()). The letters are gen/wb_font.h (tools/make_wbfont.py). */
#pragma once
#include "gen/wb_font.h"

/* a quarter of a sine, 0..127 over 0..64 (a whole turn is 256) */
static const int8_t SINQ[65] = {0, 3, 6, 9, 12, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 51, 54, 57, 60, 63, 65, 68,
                                71, 73, 76, 78, 81, 83, 85, 88, 90, 92, 94, 96, 98, 100, 102, 104, 106, 107, 109, 111, 112,
                                113, 115, 116, 117, 118, 120, 121, 122, 122, 123, 124, 125, 125, 126, 126, 126, 127, 127,
                                127, 127};
static inline int32_t am_sin(uint32_t a)
{
    a &= 255u;
    return a < 64u ? SINQ[a] : a < 128u ? SINQ[128u - a] : a < 192u ? -SINQ[a - 128u] : -SINQ[256u - a];
}
#define am_cos(a) am_sin((uint32_t)(a) + 64u)

/* a and b mixed, t of 256 b */
static uint16_t am_mix(uint16_t a, uint16_t b, uint32_t t)
{
    uint32_t u = 256u - t;
    uint32_t r = ((a >> 11) * u + (b >> 11) * t) >> 8, g = (((a >> 5) & 63u) * u + ((b >> 5) & 63u) * t) >> 8,
             bl = ((a & 31u) * u + (b & 31u) * t) >> 8;
    return (uint16_t)(r << 11 | g << 5 | bl);
}

/* ------------------------------------------------------------ the desktop --- */
#define C_WBG RGB(170, 170, 178)         /* the bars' grey */
#define C_WSTRIPE RGB(124, 124, 140)
#define C_WHI RGB(255, 255, 255)
#define C_WBK RGB(0, 0, 0)
#define C_WLO RGB(0, 20, 52)             /* a window's shadow side on the blue */

static void am_bevel(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t hi, uint16_t lo)
{
    cv_rect(x, y, w, 1, hi);
    cv_rect(x, y, 1, h, hi);
    cv_rect(x, y + h - 1, w, 1, lo);
    cv_rect(x + w - 1, y, 1, h, lo);
}

/* a gadget: a raised grey box */
static void am_gadget(int32_t x, int32_t y, int32_t w, int32_t h)
{
    cv_rect(x, y, w, h, C_WBG);
    am_bevel(x, y, w, h, C_WHI, C_WBK);
}

/* a window's title bar, x .. x+w-1: grey, its drag stripes, raised */
static void am_titlebar(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t r;
    cv_rect(x, y, w, h, C_WBG);
    for (r = y + 3; r < y + h - 3; r += 2)
        cv_rect(x + 2, r, w - 4, 1, C_WSTRIPE);
    am_bevel(x, y, w, h, C_WHI, C_WBK);
}

/* the depth gadget: two boxes, one over the other */
static void am_depth(int32_t x, int32_t y)
{
    am_gadget(x, y, 18, 17);
    cv_rect(x + 3, y + 3, 8, 6, C_WBK);
    cv_rect(x + 4, y + 4, 6, 4, C_WBG);
    cv_rect(x + 7, y + 7, 8, 7, C_WBK);
    cv_rect(x + 8, y + 8, 6, 5, C_WHI);
}

/* text on the grey: a plate of grey under it, so the stripes stop where the words are */
static int32_t am_bar_text(int32_t x, int32_t y, const char *s, uint16_t c)
{
    int32_t w = text_w(&FONT_WB, s);
    cv_rect(x - 3, y + 2, w + 6, 15, C_WBG);
    return cv_text(x, y, &FONT_WB, s, c);
}

/* the window's sides under the title bar: lit left, dark right and foot */
static void am_frame(int32_t y, int32_t h)
{
    cv_rect(0, y, 1, h, RGB(96, 150, 230));
    cv_rect(239, y, 1, h, C_WBK);
}

/* --------------------------------------------------------- the copper bar --- */
/* one bar, rows y .. y+h-1 across w: the colour rising to white in the middle and back (one colour a line) */
static void am_copper(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t bg, uint16_t c)
{
    int32_t r, m = h / 2;
    for (r = 0; r < h; r++) {
        int32_t d = r < m ? r : h - 1 - r;           /* 0 at the edge, m at the middle */
        uint32_t t = (uint32_t)(d * 256 / (m ? m : 1));
        cv_rect(x, y + r, w, 1, t > 200u ? am_mix(c, C_WHI, (t - 200u) * 3u) : am_mix(bg, c, t * 5u / 4u > 256u ? 256u : t * 5u / 4u));
    }
}

/* the page change: a bar falls down the new page, what is under it not there yet */
static uint8_t am_wipe;
#define AM_WIPE 9
static void am_wipe_draw(uint16_t c)
{
    int32_t y;
    if (!am_wipe)
        return;
    y = 23 + (AM_WIPE - am_wipe) * 14;
    cv_rect(0, y + 10, 240, 144 - y - 10, C_BG);
    am_copper(0, y, 240, 11, C_BG, c);
    am_wipe--;
    ui.redraw = 1;
}

/* ----------------------------------------------------------------- plasma --- */
/* in 2x2 cells: three sine waves summed (by column, by row, by the diagonal), each moving at its own speed; the sum
 * picks one of 64 colours and the colours cycle. lvl 0..1000: the track's level, faster and brighter */
static void am_plasma(int32_t x0, int32_t y0, int32_t w, int32_t h, uint16_t c, uint32_t now, uint32_t lvl)
{
    static uint32_t ph, last;
    int8_t a[40], b[40], d[80];
    uint16_t pal[32];
    int32_t cw = w / 2, ch = h / 2, i, j;
    uint32_t t, top = 70u + lvl * 110u / 1000u;
    ph += (now - last) * (2u + lvl / 120u);
    last = now;
    t = ph >> 5;
    cw = cw > 40 ? 40 : cw;
    ch = ch > 40 ? 40 : ch;
    for (i = 0; i < cw; i++)
        a[i] = (int8_t)(am_sin((uint32_t)i * 9u + t) >> 1);
    for (j = 0; j < ch; j++)
        b[j] = (int8_t)(am_sin((uint32_t)j * 11u - t * 2u) >> 1);
    for (i = 0; i < cw + ch; i++)
        d[i] = (int8_t)(am_sin((uint32_t)i * 6u + t * 3u) >> 1);
    for (i = 0; i < 32; i++) {           /* a triangle of the colour over the ground: it cycles as t moves */
        uint32_t k = ((uint32_t)i * 8u + t * 2u) & 255u;
        k = k < 128u ? k * 2u : (255u - k) * 2u;
        pal[i] = am_mix(C_BG, c, k * top >> 8);
    }
    for (j = 0; j < ch; j++)
        for (i = 0; i < cw; i++)
            cv_rect(x0 + i * 2, y0 + j * 2, 2, 2, pal[((a[i] + b[j] + d[i + j] + 192) >> 3) & 31]);
}

/* -------------------------------------------- the scope's ground: 3D stars --- */
#define AM_STARS 64
static int16_t st_x[AM_STARS], st_y[AM_STARS], st_z[AM_STARS];
static uint32_t am_rnd = 0x2545F491u;
static int32_t am_rand(int32_t n)
{
    am_rnd = am_rnd * 1664525u + 1013904223u;
    return (int32_t)((am_rnd >> 8) % (uint32_t)n);
}

/* one star seen from (cx, cy) in the box, moved dy rows (a field drawn over two canvases) */
static int32_t st_box[4];
static uint16_t st_c;
static void am_star_draw(int i, int32_t dy)
{
    int32_t x0 = st_box[0], y0 = st_box[1], w = st_box[2], h = st_box[3];
    int32_t sx = x0 + w / 2 + st_x[i] * 12 / st_z[i], sy = y0 + h / 2 + st_y[i] * 12 * h / (48 * st_z[i]);
    if (sx >= x0 && sx < x0 + w && sy >= y0 && sy < y0 + h) {
        uint16_t k = am_mix(C_BG, st_z[i] < 90 ? C_WHI : st_c, 110u + (uint32_t)(256 - st_z[i]) * 146u / 256u);
        cv_pset(sx, sy + dy, k);
        if (st_z[i] < 70)
            cv_pset(sx + 1, sy + dy, k);
    }
}
/* the same field again, nothing moved, dy rows off (its lower part on the next canvas) */
static void am_stars_again(int32_t dy)
{
    int i;
    for (i = 0; i < AM_STARS; i++)
        if (st_x[i])
            am_star_draw(i, dy);
}
/* stars flying out of (cx, cy) inside the box, speed by lvl */
static void am_stars(int32_t x0, int32_t y0, int32_t w, int32_t h, uint32_t lvl, uint16_t c)
{
    int32_t i, sp = 2 + (int32_t)(lvl / 90u);
    st_box[0] = x0, st_box[1] = y0, st_box[2] = w, st_box[3] = h;
    st_c = c;
    for (i = 0; i < AM_STARS; i++) {
        st_z[i] = (int16_t)(st_z[i] - sp);
        if (st_z[i] < 8 || !st_x[i]) {
            st_x[i] = (int16_t)(am_rand(2000) - 1000);
            st_y[i] = (int16_t)(am_rand(1000) - 500);
            st_x[i] = st_x[i] ? st_x[i] : 1;
            st_z[i] = (int16_t)(40 + am_rand(216));
        }
        am_star_draw(i, 0);
    }
}

/* the dot tunnel: rings of dots coming at you, the centre swinging on two sines; a ring a beat lit */
static void am_tunnel(int32_t x0, int32_t y0, int32_t w, int32_t h, uint32_t now, uint32_t lvl, uint32_t beat,
                      uint16_t c)
{
    int32_t r, i;
    uint32_t t = now / 12u, z0 = (now / 6u) % 32u;
    for (r = 7; r >= 0; r--) {
        int32_t z = r * 32 + 32 - (int32_t)z0, rad = 1100 / z, cx, cy;
        uint32_t ring = (uint32_t)r + now / 192u;
        uint16_t k = am_mix(C_BG, (ring & 3u) == (beat & 3u) ? C_WHI : c, (uint32_t)(260 - z) > 256u ? 256u : (uint32_t)(260 - z));
        cx = x0 + w / 2 + am_sin(t + (uint32_t)z) * (w / 5) / 127;
        cy = y0 + h / 2 + am_sin(t * 2u + (uint32_t)z * 2u) * (h / 5) / 127;
        for (i = 0; i < 16; i++) {
            uint32_t an = (uint32_t)i * 16u + (uint32_t)z + t;
            int32_t px = cx + am_cos(an) * rad * (int32_t)(100u + lvl / 20u) / 12700,
                    py = cy + am_sin(an) * rad * 45 / 12700;
            if (px >= x0 && px < x0 + w - 1 && py >= y0 && py < y0 + h) {
                cv_pset(px, py, k);
                if (z < 120)                 /* the near rings in bigger dots */
                    cv_pset(px + 1, py, k);
            }
        }
    }
}

/* the twister: a square bar along x turning, its turn bent by a sine along its length; of its four faces the ones
 * facing you are drawn, shaded by how square-on they are. ca/cb the two decks' colours, xf 0..127 which is lit */
static void am_twister(int32_t x0, int32_t y0, int32_t w, int32_t h, uint32_t now, uint32_t lvl, uint16_t ca,
                       uint16_t cb, uint32_t xf)
{
    int32_t x, k, cy = y0 + h / 2, rad = h / 2 - 1;
    uint32_t t = now / 10u;
    for (x = 0; x < w; x++) {
        uint32_t an = t + (uint32_t)(am_sin((uint32_t)x * 2u + t) * (int32_t)(40u + lvl / 25u) / 127);
        int32_t e[5];
        for (k = 0; k < 4; k++)
            e[k] = cy + am_sin(an + (uint32_t)k * 64u) * rad / 127;
        e[4] = e[0];
        for (k = 0; k < 4; k++)
            if (e[k + 1] > e[k]) {           /* this face turned to you */
                int32_t len = e[k + 1] - e[k];
                uint16_t fc = (k & 1) ? am_mix(cb, C_BG, xf * 2u > 256u ? 0u : 256u - xf * 2u)
                                      : am_mix(ca, C_BG, xf * 2u > 256u ? (xf * 2u - 256u) : 0u);
                cv_rect(x0 + x, e[k], 1, len, am_mix(C_BG, fc, (uint32_t)(len * 256 / (rad * 3 / 2 + 1)) > 256u ? 256u : (uint32_t)(len * 256 / (rad * 3 / 2 + 1))));
            }
    }
}

/* ------------------------------------------------------------- the title --- */
/* the scroller: the words moving left, each letter riding a sine */
static void am_scroller(int32_t y, const char *s, uint32_t now, uint16_t c)
{
    int32_t n = 0, i, off;
    char one[2] = {0, 0};
    while (s[n])
        n++;
    off = (int32_t)((now / 16u) % (uint32_t)(n * 7 + 240));
    for (i = 0; i < n; i++) {
        int32_t x = 240 - off + i * 7;
        if (x < -7 || x >= 240)
            continue;
        one[0] = s[i];
        cv_text(x, y + am_sin((uint32_t)x * 3u + now / 8u) * 7 / 127, &FONT_WB, one,
                am_mix(c, C_WHI, (uint32_t)(am_sin((uint32_t)x * 2u + now / 5u) + 127)));
    }
}
