/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the circuit drawn as Pure Data would show it: a light canvas, object boxes with their inlets on top and
 * outlet below, cables between them. The voice's signals come in as [r note], [r gate]... boxes; after the graph's
 * OUT, the hidden chain (filter, envelope, FX) leads to [dac~]. The machine places the boxes: rows by depth (top to
 * bottom, as Pd flows), each row ordered under what feeds it. Cables light up with the signal that runs in them.
 * App side (the unity build): gfx.c's cv_* draw it. */
#pragma once
#include "dsp/engine.h"
#include "gen/pdmono.h"

#define PD_Y0 24                         /* the canvas, inside the top strip */
#define PD_H 106
#define PD_BOX_H 13
#define PD_ROWS 6
#define PD_ITEMS (NNODE + 13 + 4)        /* nodes, the voice's signals, the chain */

/* Pd's colours: a paper canvas, black ink; the live cables take the track's colour, darkened to read on paper */
#define PD_PAPER RGB(232, 230, 224)
#define PD_INK RGB(20, 20, 24)
#define PD_GREY RGB(150, 148, 144)
#define PD_PORT RGB(70, 70, 74)

/* Pd names: vanilla's where there is one */
static const char *const PD_OBJ[NNT] = {"", "osc~", "saw~", "pulse~", "phasor~", "noise~", "dust~", "sah~",
    "logistic~", "lorenz~", "bytebeat~", "+~", "*~", "mix~", "tanh~", "fold~", "wrap~", "crush~", "abs~", "lop~",
    "hip~", "bp~", "vcf~", "delread~", "adsr~", "decay~", "slew~", "mtof~", "outlet~", "tabplay~", "slice~", "grain~", "modal~",
    "pluck~", "vowel~", "wtbl~", ">~", "count~", "super~", "organ~", "piano~", "vox~", "break~",
    "-~", "/~", "min~", "max~", "clip~", "pow~", "exp~", "log~", "sqrt~", "cos~", "sig~", "dbtorms~", "%~", "samphold~", "rpole~", "rzero~", "biquad~", "bob~", "slop~", "cpole~", "rzero_rev~", "vd~", "line~", "vline~", "threshold~", "env~", "bonk~", "metro", "random", "drunk", "delay", "spigot", "tabread4~", "tabosc4~", "lrshift~", "sigmund~", "fexpr~", "ftom~", "select", "moses",
    "paf~", "freqshift~", "blow~", "pitchshift~", "henon~", "reverse~", "shatter~", "glitch~", "melt~",
    "gendy~", "maps~", "ringz~", "blip~", "formant~", "lfnoise~"};
static const char *const PD_SRC[NSRC - SRC_NOTE] = {"r note", "r gate", "r vel", "r press", "r rand", "r k1", "r k2",
                                                     "r k3", "r k4", "r lfo1", "r lfo2", "r env1", "r env2", "inlet~"};

typedef struct {
    char txt[16];
    int16_t x, w;
    uint8_t row, kind;                   /* kind: 0 node, 1 signal in, 2 chain */
    int8_t node;                         /* its node, or -1 */
    uint8_t lit;                         /* 0..255, how loud it runs */
} pd_item_t;

static pd_item_t pd_it[PD_ITEMS];
static int pd_h = PD_H;                  /* the canvas's height (the PATCH page leaves room under it) */
static int8_t pd_sel = -1;               /* a box picked on the PATCH page: drawn inverted */
static int8_t pd_fx = -1;                /* an FX circuit drawn (its channel): no chain after it, its own signals */
static int pd_n;
static int8_t pd_of_node[NNODE], pd_of_src[NSRC - SRC_NOTE];

static int pd_tw(const char *s)
{
    int n = 0;
    while (*s++)
        n++;
    return n * PDM_W;
}
static void pd_text(int32_t x, int32_t y, const char *s, uint16_t c)
{
    for (; *s; s++, x += PDM_W) {
        int ch = (unsigned char)*s, r;
        if (ch < 32 || ch > 126)
            ch = '?';
        for (r = 0; r < PDM_H; r++) {
            uint8_t bits = PDMONO[ch - 32][r];
            int b = 0;
            while (bits && b < PDM_W) {      /* row runs */
                if (bits & (0x20u >> b)) {
                    int e = b;
                    while (e < PDM_W && (bits & (0x20u >> e)))
                        e++;
                    cv_rect(x + b, y + r, e - b, 1, c);
                    bits &= (uint8_t)~(((1u << (e - b)) - 1u) << (PDM_W - e));
                    b = e;
                } else {
                    b++;
                }
            }
        }
    }
}

/* places the boxes for the sound p (as heard: bent) */
static void pd_layout(const patch_t *p)
{
    int j, k, row[NNODE], nrow = 1, r;
    int8_t used_src[NSRC - SRC_NOTE];
    pd_n = 0;
    for (j = 0; j < NNODE; j++)
        pd_of_node[j] = -1;
    for (k = 0; k < NSRC - SRC_NOTE; k++)
        used_src[k] = 0, pd_of_src[k] = -1;
    /* depth: one below the deepest node that feeds it (cables back up are feedback and do not count) */
    for (j = 0; j < NNODE; j++) {
        uint8_t ty = p->node[j].type;
        row[j] = -1;
        if (!ty || ty >= NNT)
            continue;
        row[j] = 1;
        for (k = 0; k < 3; k++) {
            uint8_t s = p->node[j].src[k];
            if (!NODE_KIND[ty][k] || !s)
                continue;
            if (s < SRC_NODE0 + NNODE) {
                int f = s - SRC_NODE0;
                if (f < j && row[f] >= 0 && row[f] + 1 > row[j])
                    row[j] = row[f] + 1;
            } else if (s < NSRC) {
                used_src[s - SRC_NOTE] = 1;
            }
        }
        if (row[j] + 1 > nrow)
            nrow = row[j] + 1;
    }
    for (j = 0; j < NNODE; j++)          /* the outlets, last */
        if (row[j] >= 0 && p->node[j].type == NT_OUT)
            row[j] = nrow - 1 > 1 ? nrow - 1 : 1;
    if (nrow < 2)
        nrow = 2;
    /* the signals in, on top */
    for (k = 0; k < NSRC - SRC_NOTE; k++)
        if (used_src[k] && pd_n < PD_ITEMS) {
            pd_item_t *it = &pd_it[pd_n];
            __builtin_memset(it, 0, sizeof *it);
            text_cat(it->txt, PD_SRC[k]);
            it->kind = 1;
            it->node = -1;
            it->row = 0;
            pd_of_src[k] = (int8_t)pd_n++;
        }
    for (j = 0; j < NNODE; j++)
        if (row[j] >= 0 && pd_n < PD_ITEMS) {
            pd_item_t *it = &pd_it[pd_n];
            __builtin_memset(it, 0, sizeof *it);
            text_cat(it->txt, PD_OBJ[p->node[j].type]);
            if (node_smp(p->node[j].type)) {   /* a sample's name, as Pd's table name */
                const smp_t *sm = smp_get(p->node[j].rsv);
                char a[12];
                int q;
                for (q = 0; sm && sm->name[q] && q < 7; q++)
                    a[q] = sm->name[q] >= 'A' && sm->name[q] <= 'Z' ? (char)(sm->name[q] + 32)
                         : sm->name[q] == ' ' ? '-' : sm->name[q];
                a[q] = 0;
                text_cat(it->txt, " ");
                text_cat(it->txt, sm ? a : "?");
            } else {
                char a[12];
                int32_t v = -1;
                uint8_t ty = p->node[j].type;
                for (k = 0; k < 3 && v < 0; k++) {
                    uint8_t kind = NODE_KIND[ty][k];
                    float f = (float)p->node[j].val[k];
                    if (!kind || p->node[j].src[k] || ty == NT_OUT)
                        continue;
                    if (kind == IK_HZ)
                        v = (int32_t)(0.5f * fm_exp2f(f * (15.29f / 127.0f)) + 0.5f);
                    else if (kind == IK_MS || kind == IK_PER)
                        v = (int32_t)(0.5f * fm_exp2f(f * (13.0f / 127.0f)) + 0.5f);
                }
                if (v >= 0) {
                    text_cat(it->txt, " ");
                    int_text(v, a);
                    text_cat(it->txt, a);
                }
            }
            it->node = (int8_t)j;
            it->row = (uint8_t)row[j];
            pd_of_node[j] = (int8_t)pd_n++;
        }
    /* the hidden chain beside the outlet: filter, envelope, the DAC (an FX circuit: none, its outlet goes on) */
    if (pd_fx < 0) {
        static const char *const FI[NFI] = {"", "lop~", "bp~", "hip~", "notch~", "vowel~", "comb~", "ladder~"};
        static const char *const FXN[NFX] = {"", "echo~", "comb~", "decimate~", "stutter~", "ring~", "codec~", "chorus~",
                                             "phaser~"};
        const char *ch[4];
        int nc = 0, c;
        if (p->slot[SL_FILT].type && p->slot[SL_FILT].type < NFI)
            ch[nc++] = FI[p->slot[SL_FILT].type];
        ch[nc++] = p->slot[SL_AMP].type == AM_PERC ? "perc~" : "adsr~";
        (void)FXN;                       /* (the FX are the channel's circuits now: the FX button) */
        ch[nc++] = "dac~";
        for (c = 0; c < nc && pd_n < PD_ITEMS; c++) {
            pd_item_t *it = &pd_it[pd_n++];
            __builtin_memset(it, 0, sizeof *it);
            text_cat(it->txt, ch[c]);
            it->kind = 2;
            it->node = -1;
            it->row = (uint8_t)(nrow - 1);
        }
    }
    /* too deep for the canvas: rows squeezed together */
    if (nrow > PD_ROWS)
        for (j = 0; j < pd_n; j++)
            pd_it[j].row = (uint8_t)((pd_it[j].row * (PD_ROWS - 1) + (nrow - 2) / 2) / (nrow - 1));
    /* each row: ordered under what feeds it, then spread across */
    for (r = 0; r < PD_ROWS && r < nrow; r++) {
        int idx[PD_ITEMS], n = 0, a, b, tot = 0, gap, x;
        int32_t key[PD_ITEMS];
        for (j = 0; j < pd_n; j++)
            if (pd_it[j].row == r)
                idx[n++] = j;
        if (!n)
            continue;
        for (a = 0; a < n; a++) {
            pd_item_t *it = &pd_it[idx[a]];
            int32_t sum = 0, cnt = 0;
            if (it->node >= 0) {
                const node_t *nd = &p->node[it->node];
                for (k = 0; k < 3; k++) {
                    uint8_t s = nd->src[k];
                    int from = -1;
                    if (!NODE_KIND[nd->type][k] || !s)
                        continue;
                    if (s < SRC_NODE0 + NNODE)
                        from = pd_of_node[s - SRC_NODE0];
                    else if (s < NSRC)
                        from = pd_of_src[s - SRC_NOTE];
                    if (from >= 0 && pd_it[from].row < r) {
                        sum += pd_it[from].x + pd_it[from].w / 2;
                        cnt++;
                    }
                }
            }
            key[a] = cnt ? sum / cnt : (it->kind == 2 ? 10000 + a : a * 40);
            if (it->kind == 2 || (it->node >= 0 && p->node[it->node].type == NT_OUT))
                key[a] = 5000 + idx[a];  /* the outlet and the chain: in order, at the right */
        }
        for (a = 1; a < n; a++)          /* insertion sort by key */
            for (b = a; b > 0 && key[b] < key[b - 1]; b--) {
                int32_t tk = key[b];
                int ti = idx[b];
                key[b] = key[b - 1];
                key[b - 1] = tk;
                idx[b] = idx[b - 1];
                idx[b - 1] = ti;
            }
        for (a = 0; a < n; a++) {
            pd_item_t *it = &pd_it[idx[a]];
            it->w = (int16_t)(pd_tw(it->txt) + 5);
            tot += it->w;
        }
        if (tot + (n - 1) * 4 > 236) {   /* too wide: the arguments go */
            tot = 0;
            for (a = 0; a < n; a++) {
                pd_item_t *it = &pd_it[idx[a]];
                char *sp = it->txt;
                while (*sp && *sp != ' ')
                    sp++;
                if (it->kind == 0)
                    *sp = 0;
                it->w = (int16_t)(pd_tw(it->txt) + 5);
                tot += it->w;
            }
        }
        gap = n > 1 ? (236 - tot) / (n - 1) : 0;
        if (gap > 14)
            gap = 14;
        x = n > 1 && gap >= 0 ? (240 - tot - gap * (n - 1)) / 2 : (240 - tot) / 2;
        if (gap < 0) {                   /* still too wide: they overlap a little */
            gap = (236 - tot) / (n - 1);
            x = 2;
        }
        if (x < 2)
            x = 2;
        for (a = 0; a < n; a++) {
            pd_item_t *it = &pd_it[idx[a]];
            it->x = (int16_t)x;
            x += it->w + gap;
        }
    }
}

static int32_t pd_row_y(int r, int nrows)
{
    int32_t pitch = nrows > 1 ? (pd_h - PD_BOX_H - 4) / (nrows - 1) : 0;
    if (pitch > 26)
        pitch = 26;
    return PD_Y0 + 3 + r * pitch;
}

/* mixes the ink toward the track's colour (darkened for paper) by a 0..255 */
static uint16_t pd_glow(uint16_t col, uint8_t a)
{
    uint32_t r = (col >> 11) & 31u, g = (col >> 5) & 63u, b = col & 31u;
    uint32_t ir = 3u, ig = 5u, ib = 3u;  /* PD_INK in 565 */
    r = r * 5u / 8u;
    g = g * 5u / 8u;
    b = b * 5u / 8u;
    r = ir + (r - ir) * a / 255u;
    g = ig + (g - ig) * a / 255u;
    b = ib + (b - ib) * a / 255u;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* the canvas: the boxes of p, their cables lit by the signal (the track's last voice) */
static void pd_draw(int track, const patch_t *p, uint16_t col)
{
    int j, k, nrows = 0;
    pd_layout(p);
    for (j = 0; j < pd_n; j++)
        if (pd_it[j].row + 1 > nrows)
            nrows = pd_it[j].row + 1;
    for (j = 0; j < pd_n; j++) {         /* how loud each node runs */
        pd_item_t *it = &pd_it[j];
        if (it->node >= 0 && p->node[it->node].type != NT_PITCH) {
            float b[32], s = 0.0f;
            int i;
            if (pd_fx >= 0)
                eng_fx_probe(pd_fx, it->node, b, 32);
            else
                eng_node_probe(track, it->node, b, 32);
            for (i = 0; i < 32; i++)
                s += fm_fabsf(b[i]);
            s *= 1.0f / 32.0f;
            it->lit = (uint8_t)(s > 1.0f ? 255 : (int)(s * 255.0f));
        } else if (it->node >= 0) {
            it->lit = (uint8_t)(eng_active() ? 160 : 0);
        } else {
            it->lit = (uint8_t)(eng_meter(track) > 30u ? 200 : 0);
        }
    }
    cv_rect(0, PD_Y0, 240, pd_h, PD_PAPER);
    /* cables first, boxes over them (as Pd draws) */
    for (j = 0; j < pd_n; j++) {
        pd_item_t *to = &pd_it[j];
        int32_t ty = pd_row_y(to->row, nrows);
        if (to->node >= 0) {
            const node_t *nd = &p->node[to->node];
            for (k = 0; k < 3; k++) {
                uint8_t s = nd->src[k];
                int from = -1;
                int32_t x0, y0, x1;
                pd_item_t *fr;
                uint16_t c;
                if (!NODE_KIND[nd->type][k] || !s)
                    continue;
                if (s < SRC_NODE0 + NNODE)
                    from = pd_of_node[s - SRC_NODE0];
                else if (s < NSRC)
                    from = pd_of_src[s - SRC_NOTE];
                if (from < 0)
                    continue;
                fr = &pd_it[from];
                x0 = fr->x + 2;
                y0 = pd_row_y(fr->row, nrows) + PD_BOX_H;
                x1 = to->x + 2 + k * (to->w - 7) / 2;
                c = fr->lit ? pd_glow(col, fr->lit) : PD_INK;
                if (from == j) {         /* into itself: a little loop at the side */
                    cv_line(to->x + to->w, ty + PD_BOX_H - 2, to->x + to->w + 3, ty + 6, c);
                    cv_line(to->x + to->w + 3, ty + 6, to->x + to->w, ty + 2, c);
                    continue;
                }
                cv_line(x0, y0, x1, ty, c);   /* a signal cable: two pixels thick */
                cv_line(x0 + 1, y0, x1 + 1, ty, c);
            }
        } else if (to->kind == 2 && j > 0) {   /* the chain, left to right */
            pd_item_t *fr = &pd_it[j - 1];
            uint16_t c = to->lit ? pd_glow(col, to->lit) : PD_INK;
            cv_rect(fr->x + fr->w, ty + 6, to->x - fr->x - fr->w, 2, c);
        }
    }
    for (j = 0; j < pd_n; j++) {
        pd_item_t *it = &pd_it[j];
        int32_t y = pd_row_y(it->row, nrows);
        uint16_t edge = it->kind == 1 ? PD_GREY : PD_INK;
        cv_rect(it->x, y, it->w, PD_BOX_H, PD_PAPER);
        cv_rect(it->x, y, it->w, 1, edge);
        cv_rect(it->x, y + PD_BOX_H - 1, it->w, 1, edge);
        cv_rect(it->x, y, 1, PD_BOX_H, edge);
        cv_rect(it->x + it->w - 1, y, 1, PD_BOX_H, edge);
        if (it->node >= 0) {             /* inlets on top, the outlet below */
            uint8_t ty2 = p->node[it->node].type;
            for (k = 0; k < 3; k++)
                if (NODE_KIND[ty2][k])
                    cv_rect(it->x + k * (it->w - 7) / 2, y, 7, 2, PD_PORT);
            if (ty2 != NT_OUT)
                cv_rect(it->x, y + PD_BOX_H - 2, 7, 2, it->lit ? pd_glow(col, it->lit) : PD_PORT);
        } else if (it->kind == 1) {
            cv_rect(it->x, y + PD_BOX_H - 2, 7, 2, PD_PORT);
        }
        if (it->node >= 0 && it->node == pd_sel) {   /* picked: inverted, as Pd shows a selection (blue) */
            cv_rect(it->x, y, it->w, PD_BOX_H, RGB(0, 0, 200));
            pd_text(it->x + 3, y, it->txt, PD_PAPER);
        } else
            pd_text(it->x + 3, y, it->txt, it->kind == 1 ? RGB(90, 88, 84) : PD_INK);
        if (it->node >= 0 && node_locked(p, it->node)) {   /* held by hand: a little padlock on its corner */
            cv_rect(it->x + it->w - 6, y - 3, 5, 4, RGB(200, 120, 0));
            cv_rect(it->x + it->w - 5, y - 5, 3, 2, RGB(200, 120, 0));
        }
    }
}
