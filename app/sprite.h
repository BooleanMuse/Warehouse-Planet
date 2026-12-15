/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: WSP sprites (format: app/tools/make_art.py) read in place and drawn onto fm1-base's canvas, and the RAVE
 * title font. Part of app.c's unity build: gfx.c (cv_*) is in scope. */
#pragma once
#include "gen/art_builtin.h"

typedef struct {
    const uint8_t *frames;               /* 0: not a sprite */
    const uint8_t *tags;
    uint8_t w, h, nframes, ntags;
    uint16_t pal[16];
} spr_t;

#define SPR_MAX_BYTES (8u * 1024u)       /* a slot in the data area (a mascot sent over USB) */

/* a sprite from its bytes, checked whole: 0 = ok */
static int spr_open(spr_t *s, const uint8_t *d, uint32_t max)
{
    uint32_t i, need;
    s->frames = 0;
    if (!d || max < 40u || d[0] != 'W' || d[1] != 'S' || d[2] != 'P' || d[3] != '1')
        return -1;
    s->w = d[4];
    s->h = d[5];
    s->nframes = d[6];
    s->ntags = d[7];
    if (!s->w || !s->h || s->w > 64u || s->h > 64u || (s->w & 1u) || !s->nframes || s->ntags > 16u)
        return -1;
    need = 40u + 12u * s->ntags + (uint32_t)s->nframes * s->w * s->h / 2u;
    if (need > max)
        return -1;
    for (i = 0; i < 16u; i++)
        s->pal[i] = (uint16_t)(d[8 + 2 * i] | d[9 + 2 * i] << 8);
    s->tags = d + 40;
    s->frames = d + 40 + 12u * s->ntags;
    for (i = 0; i < s->ntags; i++)       /* every tag within the frames */
        if (s->tags[12 * i + 8] >= s->nframes || s->tags[12 * i + 9] >= s->nframes)
            return s->frames = 0, -1;
    return 0;
}

/* a tag by name: its first and last frame and its time a frame; 0 = found */
static int spr_tag(const spr_t *s, const char *name, int *from, int *to, uint32_t *ms)
{
    uint32_t i, k;
    for (i = 0; i < s->ntags; i++) {
        const uint8_t *t = s->tags + 12 * i;
        for (k = 0; k < 8u && name[k] && t[k] == (uint8_t)name[k]; k++)
            ;
        if ((k == 8u || !name[k]) && (k == 8u || !t[k])) {
            *from = t[8];
            *to = t[9];
            *ms = t[10] ? t[10] * 10u : 100u;
            return 0;
        }
    }
    return -1;
}

enum { SPR_CRUSH = 1, SPR_FLASH = 2, SPR_FLIP = 4, SPR_DIM = 8, SPR_HALF = 16 };   /* HALF: every other pixel */
static int spr_tint_ix = -1;             /* a palette index drawn in another colour (the character's mood) */
static uint16_t spr_tint_c;

static inline uint16_t spr_crush(uint16_t c)   /* PAULA's look: 3 bits a channel */
{
    return (uint16_t)(c & 0xE71Cu);
}
static inline uint16_t spr_dim(uint16_t c)     /* half bright */
{
    return (uint16_t)((c >> 1) & 0x7BEFu);
}

/* frame f at (x, y), each pixel scale x scale; rows shifted by shift[row] (glitch), or 0 */
static void spr_draw(const spr_t *s, int f, int32_t x, int32_t y, int32_t scale, const int8_t *shift, int flags)
{
    uint32_t row, col, bpr = s->w / 2u;
    const uint8_t *fr;
    uint16_t pal[16];
    int i;
    if (!s->frames)
        return;
    f = f < 0 ? 0 : f >= s->nframes ? s->nframes - 1 : f;
    fr = s->frames + (uint32_t)f * bpr * s->h;
    for (i = 0; i < 16; i++) {
        uint16_t c = i == spr_tint_ix ? spr_tint_c : s->pal[i];
        if (flags & SPR_CRUSH)
            c = spr_crush(c);
        if (flags & SPR_DIM)
            c = spr_dim(c);
        pal[i] = (flags & SPR_FLASH) && i > 1 ? 0xFFFFu : c;
    }
    {
        uint32_t st = (flags & SPR_HALF) ? 2u : 1u;
        for (row = 0; row < s->h; row += st) {
        int32_t yy = y + (int32_t)(row / st) * scale, dx = shift ? shift[row] * scale / (int32_t)st : 0;
        for (col = 0; col < s->w; col += st) {
            uint32_t sc = (flags & SPR_FLIP) ? s->w - 1u - col : col;
            uint8_t b = fr[row * bpr + sc / 2u], ix = (uint8_t)((sc & 1u) ? b & 15u : b >> 4);
            if (!ix)
                continue;
            if (scale == 1)
                cv_pset(x + (int32_t)(col / st) + dx, yy, pal[ix]);
            else
                cv_rect(x + (int32_t)(col / st) * scale + dx, yy, scale, scale, pal[ix]);
        }
        }
    }
}

/* ------------------------------------------------------------------- RAVE --- */
/* the title font: 5 x 7 glyphs drawn at `sc`, slanted, black-outlined, with a shadow: a sticker's lettering */
static int32_t rave_w(const char *s, int32_t sc)
{
    int32_t n = 0;
    while (s[n])
        n++;
    return n ? n * 6 * sc - sc + 4 : 0;
}

static void rave_pass(int32_t x, int32_t y, const char *s, int32_t sc, int32_t grow, uint16_t c)
{
    int32_t gx = x;
    for (; *s; s++, gx += 6 * sc) {
        uint32_t ch = (uint8_t)*s, r, b;
        if (ch >= 'a' && ch <= 'z')
            ch -= 32u;
        if (ch < 32u || ch > 95u)
            ch = '?';
        for (r = 0; r < 7u; r++) {
            uint8_t bits = RAVE_FONT[ch - 32u][r];
            int32_t slant = (int32_t)(6u - r) * sc / 3;   /* italic: the top leans right */
            for (b = 0; b < 5u; b++)
                if (bits >> (4u - b) & 1u)
                    cv_rect(gx + (int32_t)b * sc + slant - grow, y + (int32_t)r * sc - grow, sc + 2 * grow + 1,
                            sc + 2 * grow, c);
        }
    }
}

/* returns the width drawn */
static int32_t rave_text(int32_t x, int32_t y, const char *s, int32_t sc, uint16_t fill, uint16_t shadow)
{
    rave_pass(x + 2, y + 2, s, sc, 1, shadow);   /* the shadow, then the outline, then the fill */
    rave_pass(x, y, s, sc, 1, 0x0000u);
    rave_pass(x, y, s, sc, 0, fill);
    return rave_w(s, sc);
}
