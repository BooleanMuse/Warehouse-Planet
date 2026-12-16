/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the circuit generator. No presets: every sound is invented here, a node graph (dsp/nodes.c) for OSC A's
 * PATCH plus the hidden chain after it (shape, filter, envelope, FX), guided by the track's ROLE. Then four knobs are
 * wired to hidden "bend points" of the circuit (two or three each, each with its own depth and curve), so a knob
 * changes many things at once. ALGO mutates a sound: a value nudged, a cable moved, a part swapped. Every sound is
 * first played here, unheard, to set its level and to throw away the silent or exploding ones.
 * App side (the unity build), main loop only. */
#pragma once
#include "dsp/engine.h"
#include "dsp/nodes.h"

#include "sound.h"

/* ------------------------------------------------------------------ chance --- */
static uint32_t g_rng = 0x9E3779B9u;
static uint32_t g_u(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}
static int g_r(int n) { return n > 0 ? (int)(g_u() % (uint32_t)n) : 0; }
/* a chance looked at without drawing it (0..n-1): the choices added later (phase 11) peek, so a sound rolled before
 * them, from the same seed, comes out the same when they say no (the boot's, the songs' re-rolled from their seeds) */
static uint8_t g_scok;                  /* this roll may use SC's boxes (role_sc_own, or scon): gen_sound */
static uint8_t g_scown;                 /* (one of SC's own groups) */
static int g_peek(int n) { return n > 0 ? (int)(((g_rng * 2654435761u) >> 8) % (uint32_t)n) : 0; }
static int g_in(int a, int b) { return a + g_r(b - a + 1); }   /* a..b */
static float g_f(void) { return (float)(g_u() >> 8) * (1.0f / 16777216.0f); }
static int g_p(float p) { return g_f() < p; }
static int g_clamp(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

static recipes_t g_rcps;                 /* (all off until loaded) */
static const recipe_t *g_rc;             /* the role's recipe while a sound is made, 0: as built */

/* a chance, scaled by the recipe's say (64 = as built) */
static int g_pr(float p, int say)
{
    if (g_rc)
        p *= (float)say * (1.0f / 64.0f);
    return g_p(p);
}
#define RC_DIRT (g_rc ? g_rc->dirt : 64)
#define RC_FILT (g_rc ? g_rc->filt : 64)
#define RC_FB (g_rc ? g_rc->fb : 64)
#define RC_CHOP (g_rc ? g_rc->chop : 64)
#define RC_LAYER (g_rc ? g_rc->layer : 64)
/* one of n by weights (0..15); -1 when they are all 0 */
static int g_weigh(const uint8_t *w, int n)
{
    int i, sum = 0, r;
    for (i = 0; i < n; i++)
        sum += w[i] & 15;
    if (!sum)
        return -1;
    r = g_r(sum);
    for (i = 0; i < n; i++)
        if ((r -= w[i] & 15) < 0)
            return i;
    return n - 1;
}

/* knob bytes for what we mean (patch.h NODE_KIND: 0.5 Hz..20 kHz, ratio x1/16..x16, 0.5 ms..4 s) */
static int hzv(float hz) { return g_clamp((int)(fm_log2f(hz * 2.0f) * (127.0f / 15.29f) + 0.5f), 0, 127); }
static int rv(float r) { return g_clamp((int)(64.0f + fm_log2f(r) * (127.0f / 8.0f) + 0.5f), 0, 127); }
static int msv(float s) { return g_clamp((int)(fm_log2f(s * 2000.0f) * (127.0f / 13.0f) + 0.5f), 0, 127); }
static int octv(float oct) { return g_clamp((int)(oct * (127.0f / 8.0f) + 0.5f), 0, 127); }
#define NS(k) (SRC_NODE0 + (k))           /* node k's output (0-based) as a source */

/* ----------------------------------------------------------------- builder --- */
typedef struct { patch_t *p; int n, role; } gb_t;
static gb_t *g_cur;                      /* the graph being built (for g_kind) */

/* a node at the end; its output as a source, or 0 when the graph is full (then the cable is simply not there) */
static int g_add(gb_t *b, int type, int s0, int v0, int s1, int v1, int s2, int v2)
{
    node_t *n;
    if (b->n >= NNODE - 1)               /* the last one is kept for OUT */
        return 0;
    n = &b->p->node[b->n];
    n->type = (uint8_t)type;
    n->src[0] = (uint8_t)s0;
    n->val[0] = (uint8_t)g_clamp(v0, 0, 127);
    n->src[1] = (uint8_t)s1;
    n->val[1] = (uint8_t)g_clamp(v1, 0, 127);
    n->src[2] = (uint8_t)s2;
    n->val[2] = (uint8_t)g_clamp(v2, 0, 127);
    return NS(b->n++);
}
static int g_or(int a, int b) { return a ? a : b; }
/* a node of a kind (biquad~'s filter, fexpr~'s formula) */
static int g_kind(int src, int kind)
{
    if (src >= SRC_NODE0 && src < SRC_NODE0 + NNODE && g_cur)
        g_cur->p->node[src - SRC_NODE0].rsv = (uint8_t)kind;
    return src;
}
static int room(const gb_t *b, int k) { return b->n + k <= NNODE - 1; }
/* the delay lines the graph holds (a voice has two: a third such node stays silent) */
static int g_delays(const gb_t *b)
{
    int j, d = 0;
    for (j = 0; j < b->n; j++) {
        int t = b->p->node[j].type;
        d += t == NT_DELAY || t == NT_PLUCK || t == NT_VD || t == NT_BLOW || t == NT_PSHIFT;
    }
    return d;
}

/* a ratio that sounds: in tune, an octave, a fifth, or (sometimes) somewhere strange */
static float g_ratio(int strange)
{
    static const float NICE[] = {0.5f, 1.0f, 1.0f, 2.0f, 1.5f, 3.0f, 4.0f, 0.25f};
    static const float ODD[] = {1.414f, 2.718f, 3.1416f, 1.17f, 5.43f, 7.1f, 0.71f, 11.3f};
    return strange ? ODD[g_r(8)] : NICE[g_r(8)];
}

/* something that moves: speed 0 slow (breath), 1 rhythmic (steps, ratchets), 2 audio (growl) */
static int g_mod(gb_t *b, int speed)
{
    int r = g_r(6);
    g_cur = b;
    if (speed < 2 && g_p(0.22f) && room(b, 3)) {   /* Pd's way: a metro driving a random, a drunk, a vline~ */
        float hz = speed == 0 ? 0.25f + g_f() * 2.0f : (float)(1 << g_r(4)) * (2.0f + g_f() * 2.0f);
        int clk = g_add(b, NT_METRO, 0, hzv(hz), 0, g_in(10, 60), 0, 0), q = g_r(4), m;
        if (q == 0)
            m = g_add(b, NT_DRUNK, clk, 64, 0, g_in(10, 90), 0, 0);
        else if (q == 1)
            m = g_add(b, NT_RANDOM, clk, 64, 0, g_in(0, 127), 0, 0);
        else if (q == 2)
            m = g_add(b, NT_VLINE, clk, 64, 0, msv(speed == 0 ? 0.2f + g_f() : 0.003f + g_f() * 0.05f), 0, g_in(20, 127));
        else
            m = g_add(b, NT_VLINE, g_add(b, NT_TDEL, clk, 64, 0, msv(0.01f + g_f() * 0.2f), 0, 0), 64, 0,
                      msv(0.002f + g_f() * 0.04f), 0, g_in(40, 127));
        if (m && speed == 0 && q < 2)    /* the steps eased */
            m = g_or(g_add(b, NT_LINE, m, 64, 0, msv(0.1f + g_f()), 0, 0), m);
        if (m)
            return m;
    }
    if (speed == 2 && g_p(0.2f) && room(b, 2)) {   /* audio from a recursion, a ringing pole, a chaos */
        if (g_p(0.25f))
            return g_add(b, NT_HENON, SRC_NOTE, rv(g_ratio(0) * 2.0f), 0, g_in(60, 127), 0, g_in(0, 127));
        if (g_p(0.5f))
            return g_kind(g_add(b, NT_FEXPR, g_add(b, NT_PHASOR, SRC_NOTE, rv(g_ratio(g_p(0.4f))), 0, 0, 0, 0), 64, 0,
                                g_in(30, 100), 0, g_in(30, 100)), 1 + g_r(2));
        return g_add(b, NT_CPOLE, g_add(b, NT_DUST, 0, hzv(50.0f + g_f() * 800.0f), 0, 0, 0, 0), 127, SRC_NOTE,
                     rv(g_ratio(1)), 0, g_in(90, 127));
    }
    if (speed == 0) {
        if (r == 0)
            return g_p(0.5f) ? SRC_LFO1 : SRC_LFO2;
        if (r == 1 && room(b, 1))
            return g_add(b, NT_LORENZ, 0, g_in(2, 22), 0, g_in(40, 127), 0, g_in(0, 127));
        if (r == 2)
            return SRC_ENV2;
        if (r == 3 && room(b, 2)) {
            int nz = g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0);
            int sh = g_add(b, NT_SH, nz, 64, 0, hzv(0.5f + g_f() * 3.0f), 0, 0);
            return g_or(g_add(b, NT_SLEW, sh, 64, 0, msv(0.1f + g_f()), 0, msv(0.1f + g_f())), sh);
        }
        return g_add(b, NT_SINE, 0, hzv(0.5f + g_f() * 2.5f), 0, 0, 0, g_in(0, 60));
    }
    if (speed == 1) {
        float hz = (float)(1 << g_r(4)) * (2.0f + g_f() * 2.0f);   /* 2 .. 32 Hz, near binary steps */
        if (g_p(0.18f) && room(b, 3)) {  /* Pd's control objects: select on a count, moses on a random, samphold~ */
            int clk = g_add(b, NT_PULSE, 0, hzv(hz), 0, 40, 0, 0), q = g_r(4), m;
            if (q == 0)                  /* a beat in a count: 1 on the steps near a value */
                m = g_add(b, NT_SEL, g_add(b, NT_COUNT, clk, 64, 0, g_in(10, 70), 0, 0), 64, 0, g_in(64, 127), 0,
                          g_in(20, 50));
            else if (q == 1)             /* random steps, the high ones let fall to nothing */
                m = g_add(b, NT_MOSES, g_add(b, NT_RANDOM, clk, 64, 0, g_in(0, 90), 0, 0), 64, 0, g_in(70, 115), 0, 0);
            else if (q == 3)             /* henon~: chaos, a step at each tick */
                m = g_add(b, NT_HENON, 0, hzv(hz), 0, g_in(60, 127), 0, g_in(0, 127));
            else                         /* noise held each time a phasor wraps */
                m = g_add(b, NT_SAMPH, g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0), 64,
                          g_add(b, NT_PHASOR, 0, hzv(hz), 0, 0, 0, 0), 64, 0, 0);
            if (m)
                return m;
        }
        if (r <= 1 && room(b, 2)) {      /* random steps */
            int nz = g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0);
            return g_add(b, NT_SH, nz, 64, 0, hzv(hz), 0, 0);
        }
        if (r == 2)
            return g_add(b, NT_LOGIS, 0, hzv(hz), 0, g_in(80, 127), 0, 0);
        if (r == 3)
            return g_add(b, NT_PULSE, 0, hzv(hz), 0, g_in(10, 110), 0, 0);
        if (r == 4)
            return g_add(b, NT_BYTE, 0, hzv(hz * 4.0f), 0, g_in(0, 127), 0, g_in(0, 127));
        if (g_p(0.5f) && room(b, 2)) {   /* a counter: a staircase round a few steps */
            int clk = g_add(b, NT_PULSE, 0, hzv(hz), 0, 40, 0, 0);
            return g_add(b, NT_COUNT, clk, 64, 0, g_in(0, 60), 0, 0);
        }
        if (g_p(0.4f) && room(b, 2)) {   /* random gates: noise over a threshold */
            int nz = g_add(b, NT_SH, g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0), 64, 0, hzv(hz), 0, 0);
            return g_add(b, NT_COMP, nz, 64, 0, g_in(54, 84), 0, 0);
        }
        return g_add(b, NT_SAW, 0, hzv(hz * 0.5f), 0, g_in(0, 127), 0, 0);
    }
    if (r <= 1)
        return g_add(b, NT_SINE, SRC_NOTE, rv(g_ratio(g_p(0.5f))), 0, 0, 0, g_in(0, 90));
    if (r == 2)
        return g_add(b, NT_LOGIS, SRC_NOTE, rv(g_ratio(0)), 0, g_in(90, 127), 0, 0);
    if (r == 3)
        return g_add(b, NT_NOISE, 0, g_in(20, 127), 0, 0, 0, 0);
    if (r == 4)
        return g_add(b, NT_LORENZ, 0, g_in(80, 127), 0, g_in(40, 127), 0, g_in(0, 127));
    return g_add(b, NT_BYTE, SRC_NOTE, rv(g_ratio(0) * 4.0f), 0, g_in(0, 127), 0, g_in(0, 127));
}

/* a frequency from the note: plain, or bent by a PITCH node (jumps, wobble, a sweep) */
static void g_freq(gb_t *b, float ratio, int bend, int *src, int *val)
{
    *src = SRC_NOTE;
    *val = rv(ratio);
    if (bend >= 0 && room(b, 2)) {
        int m = g_mod(b, bend);
        int pit = m ? g_add(b, NT_PITCH, m, 64, SRC_NOTE, rv(ratio), 0,
                            octv(bend == 0 ? 0.05f + g_f() * 0.4f : 0.5f + g_f() * 3.0f))
                    : 0;
        if (pit) {
            *src = pit;
            *val = 64;
        }
    }
}

/* ------------------------------------------------------------ sound blocks --- */
static int b_fm(gb_t *b, int bend, int strange)
{
    int fs, fv, m, c;
    g_freq(b, g_ratio(0), bend, &fs, &fv);
    m = g_add(b, NT_SINE, fs, rv(g_ratio(strange)), 0, 0, 0, g_in(0, 100));   /* follows the bent pitch too */
    c = g_add(b, NT_SINE, fs, fv, m, g_in(10, 90), 0, g_in(0, 50));
    return c ? c : m;
}
static int b_saw(gb_t *b, int bend)
{
    int fs, fv;
    g_freq(b, g_ratio(0), bend, &fs, &fv);
    if (g_p(0.5f))
        return g_add(b, NT_SAW, fs, fv, g_p(0.4f) ? g_mod(b, 0) : 0, g_in(0, 127), 0, 0);
    return g_add(b, NT_PULSE, fs, fv, g_p(0.5f) ? g_mod(b, g_r(2)) : 0, g_in(10, 110), 0, 0);
}
static int b_chaos(gb_t *b)
{
    g_cur = b;                           /* (maps~ is a kind: g_kind writes through it) */
    switch (g_scok && g_peek(6) == 0 ? 5 + (int)(g_rng >> 31) : g_r(5)) {   /* (the SC two, one in six) */
    case 5:                              /* maps~: one of five maps, clocked at the note (a tone) or slower (a texture) */
        return g_kind(g_add(b, NT_MAPS, g_p(0.6f) ? SRC_NOTE : 0, g_p(0.6f) ? rv(g_ratio(0) * 2.0f)
                                                                          : hzv(200.0f + g_f() * 5000.0f),
                            0, g_in(0, 127), 0, g_in(0, 127)), g_r(NMAPS));
    case 6: return g_add(b, NT_GENDY, SRC_NOTE, rv(g_ratio(0)), 0, g_in(20, 110), 0, g_in(10, 100));
    case 4: return g_add(b, NT_HENON, SRC_NOTE, rv(g_ratio(0) * 2.0f), 0, g_in(40, 127), 0, g_in(0, 127));
    case 0: return g_add(b, NT_BYTE, SRC_NOTE, rv((float)(2 << g_r(3))), 0, g_in(0, 127), 0, g_in(0, 127));
    case 1: return g_add(b, NT_LOGIS, SRC_NOTE, rv(g_ratio(0) * 2.0f), 0, g_in(85, 127), 0, 0);
    case 2: return g_add(b, NT_LORENZ, 0, g_in(70, 127), 0, g_in(30, 127), 0, g_in(0, 127));
    default: return g_add(b, NT_DUST, 0, hzv(100.0f + g_f() * 3000.0f), 0, 0, 0, 0);
    }
}
/* a string or a tube: an exciter into a delay tuned to the note, fed back */
static int b_string(gb_t *b, int bend)
{
    int ex, d, fs, fv;
    if (g_p(0.5f))
        ex = g_add(b, NT_DUST, 0, hzv(5.0f + g_f() * 200.0f), 0, 0, 0, 0);
    else {
        int nz = g_add(b, NT_NOISE, 0, g_in(30, 127), 0, 0, 0, 0);
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.005f + g_f() * 0.05f), 0, 0);
        ex = g_add(b, NT_MUL, nz, 64, dc, 127, 0, 0);
    }
    g_freq(b, g_ratio(0), g_p(0.3f) ? g_r(2) : -1, &fs, &fv);
    d = g_add(b, NT_DELAY, ex, 64, fs, fv, 0, g_in(96, 124));
    if (!d)
        return ex;
    if (g_p(0.5f) && room(b, 2)) {       /* something bent inside the loop: the line hears the exciter and its echo */
        int sh = g_add(b, g_p(0.5f) ? NT_FOLD : NT_TANH, d, 64, 0, g_in(0, 60), 0, g_in(54, 74));
        int ad = g_add(b, NT_ADD, ex, 64, sh, g_in(70, 100), 0, 0);
        b->p->node[d - SRC_NODE0].src[0] = (uint8_t)ad;
        return sh;
    }
    return d;
}
static int b_noise(gb_t *b)
{
    int nz = g_add(b, NT_NOISE, 0, g_in(40, 127), 0, 0, 0, 0);
    return g_or(g_add(b, g_p(0.5f) ? NT_BP : NT_HIP, nz, 64, 0, hzv(600.0f + g_f() * 9000.0f), 0, g_in(20, 115)), nz);
}

/* -------------------------------------------------------------- processors --- */
/* ---------------------------------------------------------------- physical --- */
/* struck: a short burst (a click, a noise, a sample's hit) rings four modes of a material */
static int b_modal(gb_t *b, int rubbed)
{
    int ex, x, fs, fv;
    if (rubbed) {                        /* bowed: a quiet noise all along, the modes sing */
        int nz = g_add(b, NT_NOISE, 0, g_in(20, 90), 0, 0, 0, 0);
        ex = g_add(b, NT_MUL, nz, 64, SRC_ENV1, g_in(10, 40), 0, 0);
    } else if (g_p(0.5f)) {
        int nz = g_add(b, g_p(0.5f) ? NT_NOISE : NT_DUST, 0, g_in(60, 127), 0, 0, 0, 0);
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.002f + g_f() * 0.01f), 0, 0);
        ex = g_add(b, NT_MUL, nz, 64, dc, 127, 0, 0);
    } else
        ex = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.001f + g_f() * 0.004f), 0, 0);
    g_freq(b, g_ratio(g_p(0.2f)), g_p(0.25f) ? 0 : -1, &fs, &fv);
    x = g_add(b, NT_MODAL, g_or(ex, SRC_GATE), 64, fs, fv, 0, g_in(0, 127));
    return g_or(x, ex);
}
static int b_pluck(gb_t *b, int busy)
{
    int fs, fv, trig = SRC_GATE;
    g_freq(b, g_ratio(0), g_p(0.2f) ? 0 : -1, &fs, &fv);
    if (busy && room(b, 2))              /* plucked again and again */
        trig = g_add(b, NT_PULSE, 0, hzv((float)(2 << g_r(3)) * (1.0f + g_f())), 0, 30, 0, 0);
    return g_add(b, NT_PLUCK, fs, fv, g_or(trig, SRC_GATE), 64, 0, g_in(30, 127));
}
/* a buzz through three formants: a choir when the vowel drifts, a robot when it jumps */
static int b_voice(gb_t *b, int talk)
{
    int fs, fv, src, vw = 0;
    g_freq(b, g_p(0.7f) ? 1.0f : 0.5f, g_p(0.3f) ? 0 : -1, &fs, &fv);
    if (g_p(0.35f) && room(b, 4)) {      /* paf~: the formants themselves, two peaks, the vowel moving */
        int m = talk ? g_add(b, NT_SH, g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0), 64, 0, hzv(3.0f + g_f() * 9.0f), 0, 0)
                     : g_mod(b, 0);
        int c1 = m ? g_add(b, NT_PITCH, m, 64, SRC_NOTE, rv(2.0f + g_f() * 3.0f), 0, octv(0.3f + g_f() * 0.9f)) : 0;
        int p1 = g_add(b, NT_PAF, fs, fv, g_or(c1, SRC_NOTE), c1 ? 64 : rv(2.0f + g_f() * 3.0f), 0, g_in(10, 70));
        int p2 = g_add(b, NT_PAF, fs, fv, SRC_NOTE, rv(6.0f + g_f() * 8.0f), 0, g_in(30, 100));
        return g_or(g_add(b, NT_MIX, p1, 64, p2, 64, 0, g_in(15, 45)), p1);
    }
    src = g_p(0.5f) ? g_add(b, NT_SAW, fs, fv, 0, g_in(0, 30), 0, 0)
                    : g_add(b, NT_WTBL, fs, fv, 0, g_in(60, 127), 0, g_in(0, 80));
    if (talk && room(b, 3)) {            /* syllables: a new vowel at each step */
        int nz = g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0);
        int sh = g_add(b, NT_SH, nz, 64, 0, hzv(3.0f + g_f() * 9.0f), 0, 0);
        vw = g_or(g_add(b, NT_SLEW, sh, 64, 0, msv(0.01f + g_f() * 0.04f), 0, msv(0.02f)), sh);
    } else if (g_p(0.6f))
        vw = g_mod(b, 0);
    return g_or(g_add(b, NT_VOWEL, src, 64, vw, vw ? g_in(50, 90) : g_in(0, 127), 0, g_in(44, 84)), src);
}
static int b_wtbl(gb_t *b, int bend)
{
    int fs, fv;
    g_freq(b, g_ratio(0), bend, &fs, &fv);
    return g_add(b, NT_WTBL, fs, fv, g_p(0.5f) ? g_mod(b, 0) : 0, g_in(0, 127), g_p(0.3f) ? g_mod(b, 1) : 0,
                 g_in(0, 100));
}

/* ----------------------------------------------------------------- samples --- */
/* a sample of these kinds (a bit each, SK_*): the kit's or one of the user's */
static int g_force_smp = -1;             /* the LFO page's GRANULAR: every sample of the sound is this one */
static int g_sample(uint32_t kinds)
{
    uint8_t pick[SMP_MAX];
    int i, n = 0;
    if (g_force_smp >= 0 && g_force_smp < SMP_MAX && smp_tab[g_force_smp].len)
        return g_force_smp;
    for (i = 0; i < SMP_MAX; i++)
        if (smp_tab[i].len && (kinds >> smp_tab[i].kind & 1u))
            pick[n++] = (uint8_t)i;
    if (!n)
        return 0;
    for (i = 0; i < n; i++)              /* a user's sample (RESAMPLE) is three times as likely */
        if (pick[i] >= SMP_USER0 && g_p(0.5f))
            return pick[i];
    return pick[g_r(n)];
}
static void g_smp(gb_t *b, int src, int which)
{
    if (src >= SRC_NODE0 && src < SRC_NODE0 + NNODE)
        b->p->node[src - SRC_NODE0].rsv = (uint8_t)which;
}
/* a sample played by the note: a hit, a tone, a texture */
static int b_samp(gb_t *b, uint32_t kinds)
{
    int which = g_sample(kinds), x;
    static const float R[6] = {1.0f, 1.0f, 1.0f, 0.5f, 2.0f, 0.75f};
    float r = smp_tab[which].kind == SK_HIT && g_p(0.3f) ? g_ratio(1) * 0.5f : R[g_r(6)];
    x = g_add(b, NT_SAMP, SRC_NOTE, rv(r), g_p(0.2f) ? g_mod(b, 1) : 0, 64, 0, g_p(0.7f) ? 0 : g_in(0, 90));
    g_smp(b, x, which);
    return x;
}
/* a loop or a texture cut up, a slice at each pulse */
static int b_slice(gb_t *b)
{
    int which = g_sample(1u << SK_LOOP | (g_p(0.4f) ? 1u << SK_TEXTURE | 1u << SK_TONE : 0u)), clk, x;
    if (g_p(0.6f)) {                     /* a pulse near a binary step: 4 .. 32 slices a second */
        float hz = (float)(1 << g_r(4)) * (4.0f + g_f() * 1.0f);
        clk = g_add(b, NT_PULSE, 0, hzv(hz), 0, g_in(20, 60), 0, 0);
    } else
        clk = SRC_GATE;                  /* a slice a note */
    x = g_add(b, NT_SLICE, SRC_NOTE, rv(g_p(0.7f) ? 1.0f : g_ratio(0)), g_or(clk, SRC_GATE), 64, 0, g_in(0, 127));
    g_smp(b, x, which);
    return x;
}
/* a cloud of grains from a tone or a texture, drifting through it */
static int b_grain(gb_t *b)
{
    int which = g_sample(1u << SK_TONE | 1u << SK_TEXTURE | (g_p(0.2f) ? 1u << SK_LOOP : 0u)), pos = 0, x;
    if (g_p(0.6f) && room(b, 2))         /* a slow scan through it */
        pos = g_add(b, NT_PHASOR, 0, hzv(0.03f + g_f() * 0.4f), 0, 0, 0, 0);
    x = g_add(b, NT_GRAIN, SRC_NOTE, rv(g_p(0.7f) ? 1.0f : g_ratio(0)), pos, pos ? 63 : g_in(0, 127), 0, g_in(40, 127));
    g_smp(b, x, which);
    return x;
}

/* ------------------------------------------------------------- the rave's --- */
static void amp(patch_t *p, int type, int a, int d, int s, int r);
static void fx(patch_t *p, int type);
static uint8_t g_made = NRS;             /* the source a recipe chose (RS_*), its life follows it; NRS: none */
static uint8_t g_style;                  /* ST_*: the dice leaning (style_recipe) */

/* the hoover: pulse-saws whose width wobbles, an octave under them, mono, gliding, swooping up into each note */
static int b_hoover(gb_t *b)
{
    return g_add(b, NT_SUPER, SRC_NOTE, 64, 0, g_in(45, 110), 0, g_in(88, 127));
}
/* a reese: saws a hair apart, beating; or a supersaw (wider, brighter) */
static int b_reese(gb_t *b)
{
    int wide = g_p(0.35f);
    return g_add(b, NT_SUPER, SRC_NOTE, 64, 0, wide ? g_in(60, 127) : g_in(12, 45), 0, g_in(0, 30));
}
/* a stab: an organ chord; minor ones mostly (the rave's), fifths and octaves for the techno */
static int b_stab(gb_t *b)
{
    static const uint8_t CHD[8] = {3, 3, 5, 5, 2, 1, 4, 7};   /* (ORGAN's chords) */
    int c = CHD[g_r(8)];
    return g_add(b, NT_ORGAN, SRC_NOTE, 64, 0, c * 16 + 8, 0, g_in(0, 127));
}
/* a piano: chords struck, major ones mostly (the happy's) */
static int b_piano(gb_t *b)
{
    static const uint8_t CHD[8] = {4, 4, 6, 6, 7, 3, 5, 2};   /* (PIANO's chords) */
    int c = g_style == ST_HAPPY || g_p(0.6f) ? CHD[g_r(5)] : CHD[g_r(8)];
    if (g_style == ST_AMBIENT || g_style == ST_ORGANIC)
        c = g_p(0.5f) ? 0 : CHD[g_r(8)];
    return g_add(b, NT_PIANO, SRC_NOTE, g_p(0.8f) ? 64 : rv(2.0f), SRC_GATE, 64, 0, c * 16 + 8);
}
/* a voice saying a word on each note */
static int b_vox(gb_t *b)
{
    return g_add(b, NT_VOX, SRC_NOTE, g_p(0.7f) ? 64 : rv(g_p(0.5f) ? 2.0f : 0.5f), SRC_GATE, 64, 0, g_in(0, 127));
}
/* a break: a slice a note */
static int b_break(gb_t *b)
{
    int which = g_sample(1u << SK_BREAK), x;
    if (!which)
        which = g_sample(1u << SK_LOOP);
    x = g_add(b, NT_BREAK, 0, g_p(0.75f) ? 64 : g_in(66, 84), SRC_GATE, 64, 0, g_p(0.5f) ? g_in(0, 40) : 0);
    g_smp(b, x, which);
    return x;
}
/* ------------------------------------------------------------- Pd's own --- */
/* TABLE: a piece of a sample played round as one wave (tabosc4~), the piece moving (samphold~ jumps it along); or a
 * sine read through the sample as a curve (tabread4~ waveshaping: the louder, the brighter) */
static int b_table(gb_t *b, int bend)
{
    int which = g_sample(1u << SK_TONE | 1u << SK_TEXTURE | (g_p(0.3f) ? 1u << SK_LOOP : 0u));   /* (a hit: mostly silence) */
    int fs, fv, x, w = 0;
    g_cur = b;
    g_freq(b, g_ratio(0), bend, &fs, &fv);
    if (g_p(0.35f) && room(b, 3)) {
        int s = g_add(b, NT_SINE, fs, fv, 0, 0, 0, g_in(0, 30));
        int e = g_p(0.6f) ? SRC_ENV1 : g_mod(b, 0);
        int idx = g_add(b, NT_MUL, s, g_in(24, 64), e, g_in(90, 127), 0, 0);
        x = g_add(b, NT_TABREAD, g_or(idx, s), 64, 0, g_in(0, 12), 0, 0);
        g_smp(b, x, which);
        return g_or(g_add(b, NT_HIP, x, 64, 0, hzv(25.0f), 0, 0), x);
    }
    if (g_p(0.45f) && room(b, 3)) {      /* a new piece each time a phasor wraps, from a slower scan */
        int scan = g_add(b, NT_PHASOR, 0, hzv(0.05f + g_f() * 0.5f), 0, 0, 0, 0);
        int clk = g_add(b, NT_PHASOR, 0, hzv(0.5f + g_f() * 8.0f), 0, 0, 0, 0);
        w = g_add(b, NT_SAMPH, scan, 64, clk, 64, 0, 0);
    } else if (g_p(0.5f) && room(b, 2))
        w = g_add(b, NT_PHASOR, 0, hzv(0.02f + g_f() * 0.3f), 0, 0, 0, 0);
    x = g_add(b, NT_TABOSC, fs, fv, w, w ? 63 : g_in(0, 127), 0, 0);
    g_smp(b, x, which);
    return x;
}
/* MATH: Pd's maths making the wave. Phase distortion (a phasor bent by pow~, read by cos~), a hard sync from wrap~
 * swept on a curve of dbtorms~, a wave divided by another, a sine through exp~ (pulses), log~ or sqrt~ */
static int b_math(gb_t *b, int bend)
{
    int fs, fv, x;
    g_cur = b;
    g_freq(b, g_ratio(0), bend, &fs, &fv);
    switch (g_r(4)) {
    case 0: {                            /* phase distortion: round at 1, brighter as the power grows */
        int ph = g_add(b, NT_PHASOR, fs, fv, 0, 0, 0, 0);
        int sw = g_p(0.55f) ? SRC_ENV2 : g_mod(b, 0);
        int pc = g_add(b, NT_ADD, sw, g_in(20, 64), 0, 96, 0, 0);
        int pw = g_add(b, NT_POW, ph, 64, g_or(pc, 0), pc ? 64 : g_in(70, 120), 0, 0);
        return g_or(g_add(b, NT_COS, g_or(pw, ph), 64, 0, g_p(0.25f) ? g_in(10, 30) : 0, 0, 0), ph);
    }
    case 1: {                            /* a sync sweep: a saw wrapped round a modulus that opens on each note */
        int saw = g_add(b, NT_SAW, fs, fv, 0, 0, 0, 0);
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.08f + g_f() * 0.6f), 0, 0);
        int one = g_add(b, NT_SIG, 0, 127, 0, 0, 0, 0);
        int inv = g_add(b, NT_SUB, one, 64, dc, 96, 0, 0);
        int db = g_add(b, NT_DBTORMS, inv, 64, 0, g_in(10, 50), 0, 0);
        return g_or(g_add(b, NT_MODW, saw, 64, db, g_in(40, 70), 0, 0), saw);
    }
    case 2: {                            /* one wave over another (/~), kept by a tanh */
        int a = g_add(b, NT_SINE, fs, fv, 0, 0, 0, g_in(0, 40));
        int c = g_add(b, NT_SINE, SRC_NOTE, rv(g_ratio(g_p(0.5f))), 0, 0, 0, 0);
        int den = g_add(b, NT_ADD, c, g_in(16, 44), 0, g_in(84, 110), 0, 0);
        int d = g_add(b, NT_DIV, a, 64, den, 96, 0, 0);
        return g_or(g_add(b, NT_TANH, d, 40, 0, g_in(0, 40), 0, 0), a);
    }
    default: {                           /* a sine through a curve */
        int s = g_add(b, NT_SINE, fs, fv, g_p(0.4f) ? g_mod(b, 2) : 0, g_in(0, 50), 0, g_in(0, 40)), y;
        switch (g_r(3)) {
        case 0: y = g_add(b, NT_EXP, s, 64, g_p(0.4f) ? SRC_ENV2 : 0, g_in(40, 127), 0, 0); break;   /* pulses */
        case 1: y = g_add(b, NT_LOG, s, 64, 0, g_in(40, 127), 0, 0); break;                           /* a buzz */
        default: y = g_add(b, NT_SQRT, s, 64, 0, 0, 0, 0); break;                                      /* rounder */
        }
        x = g_add(b, NT_HIP, g_or(y, s), 24, 0, hzv(30.0f), 0, 0);
        return g_or(g_add(b, NT_TANH, x, 64, 0, g_in(0, 30), 0, 0), g_or(x, s));
    }
    }
}
/* EARS: a circuit that listens to another of its own and answers: bonk~ hears its hits (each plucks or strikes),
 * sigmund~ its pitch (a voice sings along, apart), env~ its loudness (threshold~ and spigot let a tone through, or
 * it opens a filter) */
static int b_ears(gb_t *b)
{
    int h, x, fs, fv;
    g_cur = b;
    switch (g_r(4)) {
    case 0: {                            /* bonk~ */
        int t, pit = 0;
        h = g_p(0.55f) ? g_add(b, NT_DUST, 0, hzv(1.5f + g_f() * 10.0f), 0, 0, 0, 0)
                       : g_add(b, NT_LOGIS, 0, hzv(2.0f + g_f() * 12.0f), 0, g_in(100, 127), 0, 0);
        t = g_add(b, NT_BONK, h, 64, 0, g_in(40, 110), 0, msv(0.04f + g_f() * 0.15f));
        if (!t)
            return h;
        if (g_p(0.35f) && room(b, 3)) {  /* and a new pitch at each, a few steps of an octave */
            int r = g_add(b, NT_RANDOM, t, 64, 0, g_in(10, 50), 0, 0);
            pit = g_add(b, NT_PITCH, r, 64, SRC_NOTE, rv(g_ratio(0)), 0, octv(1.0f));
        }
        if (pit) {
            fs = pit;
            fv = 64;
        } else
            g_freq(b, g_ratio(0), -1, &fs, &fv);
        if (g_p(0.5f))
            return g_or(g_add(b, NT_PLUCK, fs, fv, t, 64, 0, g_in(30, 127)), h);
        x = g_add(b, NT_DECAY, t, 64, 0, msv(0.002f), 0, 0);
        return g_or(g_add(b, NT_MODAL, g_or(x, t), 64, fs, fv, 0, g_in(0, 127)), h);
    }
    case 1: {                            /* sigmund~: a wandering voice, and one that follows it */
        int f, y;
        g_freq(b, 1.0f, g_r(2), &fs, &fv);
        h = g_add(b, NT_SAW, fs, fv, 0, g_in(0, 60), 0, 0);
        f = g_add(b, NT_SIGMUND, h, 64, 0, g_in(40, 120), 0, 0);
        if (!f)
            return h;
        if (g_p(0.4f) && room(b, 3)) {   /* ftom~: its pitch in octaves, the leaps stretched */
            int m = g_add(b, NT_FTOM, f, 64, 0, 0, 0, 0);
            int p2 = g_add(b, NT_PITCH, m, 64, SRC_NOTE, 64, 0, octv(0.5f + g_f() * 1.5f));
            y = g_add(b, NT_SINE, g_or(p2, f), 64, 0, 0, 0, g_in(0, 50));
        } else {
            static const float R[6] = {1.5f, 2.0f, 0.5f, 1.25f, 0.75f, 1.0f};
            y = g_add(b, NT_SINE, f, rv(R[g_r(6)]), 0, 0, 0, g_in(0, 60));
        }
        h = g_or(g_add(b, NT_LOP, h, 64, 0, hzv(600.0f + g_f() * 2500.0f), 0, 0), h);
        return g_or(g_add(b, NT_MIX, h, 64, y, 64, 0, g_in(50, 100)), h);
    }
    case 2: {                            /* env~ > threshold~ > spigot: a tone let through while the noise is loud */
        int e, gt, tone = g_p(0.5f) ? b_fm(b, -1, 0) : g_p(0.5f) ? b_saw(b, -1) : b_wtbl(b, -1);
        if (g_p(0.5f) && room(b, 3)) {
            int m = g_mod(b, 1);
            h = g_add(b, NT_MUL, g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0), 64, g_or(m, SRC_LFO2), 127, 0, 0);
        } else
            h = g_add(b, NT_LORENZ, 0, g_in(30, 100), 0, g_in(40, 127), 0, g_in(0, 127));
        e = g_add(b, NT_ENVF, h, 64, 0, msv(0.01f + g_f() * 0.06f), 0, 0);
        gt = g_add(b, NT_THRESH, e, 64, 0, g_in(74, 94), 0, g_in(10, 60));
        return g_or(g_add(b, NT_SPIGOT, tone, 64, gt, 64, 0, 0), tone);
    }
    default: {                           /* env~ on a filter: an auto-wah played by another circuit */
        int e, pit, tone;
        g_freq(b, g_ratio(0), -1, &fs, &fv);
        tone = g_add(b, g_p(0.5f) ? NT_SAW : NT_PULSE, fs, fv, 0, g_in(20, 100), 0, 0);
        h = g_p(0.5f) ? g_mod(b, 1) : g_add(b, NT_LORENZ, 0, g_in(40, 110), 0, g_in(40, 127), 0, g_in(0, 127));
        e = g_add(b, NT_ENVF, g_or(h, SRC_LFO1), 64, 0, msv(0.01f + g_f() * 0.08f), 0, 0);
        pit = g_add(b, NT_PITCH, e, 64, 0, hzv(150.0f + g_f() * 500.0f), 0, octv(2.0f + g_f() * 3.0f));
        return g_or(g_add(b, NT_VCF, tone, 64, g_or(pit, 0), pit ? 64 : hzv(1200.0f), 0, g_in(50, 115)), tone);
    }
    }
}

/* BLOW: a reed on a bore, the breath from the envelope (a vibrato in it, sometimes): a clarinet's hollow, a flute's
 * air, as TONE goes */
static int b_blow(gb_t *b, int bend)
{
    int fs, fv, br = SRC_ENV1;
    g_cur = b;
    if (g_delays(b) >= 2)
        return b_wtbl(b, bend);
    g_freq(b, g_p(0.85f) ? 1.0f : g_ratio(0), bend, &fs, &fv);
    if (g_p(0.5f) && room(b, 3)) {
        int v = g_add(b, NT_SINE, 0, hzv(4.0f + g_f() * 2.5f), 0, 0, 0, 0);
        br = g_or(g_add(b, NT_ADD, SRC_ENV1, g_in(56, 72), v, g_in(66, 70), 0, 0), SRC_ENV1);
    }
    return g_add(b, NT_BLOW, fs, fv, br, br == SRC_ENV1 ? g_in(56, 72) : 64, 0, g_in(0, 127));
}
/* SC: SuperCollider's manner (our own boxes from its ideas): dynamic stochastic synthesis, chaos struck or ringing,
 * band-limited pulses and formant grains moved by smooth random, the role leaning the pick (a hit for BEAT) */
static int b_sc(gb_t *b, int bend)
{
    int fs, fv, x, m, r = b->role, k;
    g_cur = b;
    k = r == R_BEAT ? (g_p(0.6f) ? 3 : 2) : r == R_GLITCH ? 2 + g_r(2) * 4 : g_r(8);
    switch (k) {
    case 0:                              /* gendy~ at the note: a living, wandering tone */
        g_freq(b, g_ratio(0), bend, &fs, &fv);
        x = g_add(b, NT_GENDY, fs, fv, 0, g_in(15, 90), 0, g_in(5, 70));
        return g_or(g_add(b, NT_LOP, x, 64, 0, hzv(1500.0f + g_f() * 6000.0f), 0, 0), x);
    case 1:                              /* a slow gendy~ as a cloud, rung at the note by ringz~ */
        x = g_add(b, NT_GENDY, 0, hzv(20.0f + g_f() * 300.0f), 0, g_in(60, 127), 0, g_in(60, 127));
        return g_or(g_add(b, NT_RINGZ, x, g_in(20, 50), SRC_NOTE, rv(g_ratio(0)), 0, msv(0.05f + g_f() * 0.5f)), x);
    case 2: {                            /* a map's ticks struck into a ringing resonance */
        int ck = g_p(0.5f) ? g_add(b, NT_DUST, 0, hzv(2.0f + g_f() * 30.0f), 0, 0, 0, 0)
                           : g_kind(g_add(b, NT_MAPS, 0, hzv(4.0f + g_f() * 40.0f), 0, g_in(0, 127), 0, g_in(0, 127)),
                                    g_r(NMAPS));
        g_freq(b, g_ratio(g_p(0.3f)), -1, &fs, &fv);
        return g_or(g_add(b, NT_RINGZ, ck, 64, fs, fv, 0, msv(0.04f + g_f() * 0.8f)), ck);
    }
    case 3: {                            /* a hit: the gate's click rung, its pitch falling a little */
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.002f + g_f() * 0.01f), 0, 0);
        m = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.03f + g_f() * 0.2f), 0, 0);
        fs = g_add(b, NT_PITCH, m, 64, SRC_NOTE, rv(g_ratio(0)), 0, octv(0.3f + g_f() * 1.5f));
        return g_or(g_add(b, NT_RINGZ, dc, 127, g_or(fs, SRC_NOTE), fs ? 64 : rv(1.0f), 0, msv(0.05f + g_f() * 0.4f)), dc);
    }
    case 4:                              /* blip~: its harmonics opened and closed by lfnoise~ */
        g_freq(b, g_ratio(0), bend, &fs, &fv);
        m = g_kind(g_add(b, NT_LFNOISE, 0, hzv(0.3f + g_f() * 6.0f), 0, g_in(40, 127), 0, 0), 1 + g_r(2));
        x = g_add(b, NT_ADD, g_or(m, SRC_LFO1), g_in(30, 64), 0, g_in(50, 100), 0, 0);
        return g_add(b, NT_BLIP, fs, fv, g_or(x, 0), x ? 64 : g_in(20, 110), 0, 0);
    case 5:                              /* formant~: a voice whose vowel wanders (lfnoise~ curves on the formant) */
        g_freq(b, g_ratio(0), bend, &fs, &fv);
        m = g_kind(g_add(b, NT_LFNOISE, 0, hzv(0.2f + g_f() * 3.0f), 0, g_in(60, 127), 0, 0), 2);
        x = g_add(b, NT_PITCH, g_or(m, SRC_LFO2), 64, 0, hzv(500.0f + g_f() * 900.0f), 0, octv(1.0f + g_f() * 1.5f));
        return g_add(b, NT_FORMANT, fs, fv, g_or(x, 0), x ? 64 : hzv(900.0f), 0, hzv(300.0f + g_f() * 1500.0f));
    case 6:                              /* a map at audio rate, the note its clock: a chaotic tone, darkened */
        x = g_kind(g_add(b, NT_MAPS, SRC_NOTE, rv(g_ratio(0) * (g_p(0.5f) ? 1.0f : 2.0f)), 0, g_in(0, 127), 0,
                         g_in(0, 127)), g_r(NMAPS));
        return g_or(g_add(b, NT_LOP, x, 64, 0, hzv(800.0f + g_f() * 5000.0f), 0, 0), x);
    default:                             /* a sine that drifts like an old oscillator (lfnoise~ lines on its pitch) */
        m = g_kind(g_add(b, NT_LFNOISE, 0, hzv(0.5f + g_f() * 8.0f), 0, g_in(5, 40), 0, 0), 1);
        x = g_add(b, NT_PITCH, g_or(m, 0), 64, SRC_NOTE, rv(g_ratio(0)), 0, octv(0.1f + g_f() * 0.4f));
        x = g_add(b, NT_SINE, g_or(x, SRC_NOTE), x ? 64 : rv(1.0f), 0, 0, 0, g_in(0, 60));
        return g_or(g_add(b, NT_FOLD, x, 64, 0, g_in(0, 50), 0, g_in(54, 74)), x);
    }
}
/* Pd's movers after a sound: freqshift~ (slow: a barber pole; fast: metal, a ring) or pitchshift~ (an octave or a
 * fifth over or under, or a hair: a shimmer, a detune), mixed in */
static int p_pd(gb_t *b, int x, int slow)
{
    if (!x || !room(b, 2))
        return x;
    g_cur = b;
    if (g_p(0.5f) || g_delays(b) >= 2) {
        float hz = slow ? 0.2f + g_f() * 3.0f : g_p(0.5f) ? 20.0f + g_f() * 200.0f : 200.0f + g_f() * 1500.0f;
        int sh = g_add(b, NT_FSHIFT, x, 64, 0, hzv(hz), 0, g_p(0.6f) ? (g_p(0.5f) ? 127 : 0) : g_in(0, 127));
        return g_or(g_add(b, NT_MIX, x, 64, sh, 64, 0, g_in(50, 127)), x);
    } else {
        static const float SEMI[6] = {12.0f, -12.0f, 7.0f, -5.0f, 0.2f, -0.2f};
        float st = SEMI[g_r(6)];
        int ps = g_add(b, NT_PSHIFT, x, 64, 0, g_clamp((int)(64.0f + st * (64.0f / 12.0f) + (st > 0 ? 0.5f : -0.5f)), 0, 127),
                       0, msv(0.02f + g_f() * 0.02f));
        return g_or(g_add(b, NT_MIX, x, 64, ps, 64, 0, g_in(30, 80)), x);
    }
}
static mod_t *g_free_mod(patch_t *p)
{
    int i;
    for (i = 0; i < NMOD; i++)
        if (!p->mod[i].src)
            return &p->mod[i];
    return 0;
}
/* after the role: what the source needs to sound as it should (its envelope, its voices, its FX) */
static void made_finish(patch_t *p, int made)
{
    mod_t *m;
    switch (made) {
    case RS_HOOVER:
        amp(p, AM_ADSR, g_in(0, 10), g_in(60, 90), g_in(100, 124), g_in(40, 75));
        p->mono = 127;
        p->glide = (uint8_t)g_in(25, 60);
        p->env2.a = 0;
        p->env2.d = (uint8_t)g_in(35, 62);
        p->env2.s = 0;
        if ((m = g_free_mod(p)) != 0) {  /* the swoop: from below up into the note */
            m->src = MS_ENV2;
            m->dest = MD_PITCH;
            m->amt = (int8_t)-g_in(6, 18);
        }
        if (g_p(0.8f))
            fx(p, FX_CHORUS);
        break;
    case RS_REESE:
        amp(p, AM_ADSR, g_in(0, 12), g_in(60, 90), g_in(110, 127), g_in(20, 50));
        p->mono = 127;
        p->glide = (uint8_t)g_in(8, 30);
        break;
    case RS_STAB:
        amp(p, AM_PERC, 0, g_in(52, 80), 0, g_in(10, 40));
        p->mono = 0;
        if (g_p(0.6f))
            fx(p, g_p(0.7f) ? FX_ECHO : FX_CHORUS);
        break;
    case RS_PIANO:
        amp(p, AM_ADSR, 0, 100, 110, g_in(40, 70));
        p->mono = 0;
        break;
    case RS_VOX:
        amp(p, AM_ADSR, 0, 90, 120, g_in(25, 50));
        p->mono = 0;
        if (g_p(0.5f))
            fx(p, FX_ECHO);
        break;
    case RS_BREAK:
        amp(p, AM_ADSR, 0, 127, 127, 8);
        p->mono = 127;
        p->glide = 0;
        break;
    default: break;
    }
}

/* the newer groups: the older role whose manner each is built in */
static int role_base(int role)
{
    static const uint8_t B[NROLE] = {R_BEAT, R_GLITCH, R_LEAD, R_DRONE, R_ACID, R_LEAD, R_LEAD, R_GLITCH, R_BEAT, R_LEAD, R_LEAD,
                                         R_DRONE, R_DRONE, R_LEAD, R_DRONE, R_LEAD, R_LEAD, R_LEAD, R_LEAD};
    return B[(unsigned)role % NROLE];
}
/* a newer group's own sources and FX (weights, so every roll still picks among several), changed a little by the
 * STYLE; 0 for the older roles */
static recipe_t g_role_rc;
static const recipe_t *role_recipe(int role)
{
    recipe_t *r = &g_role_rc;
    if (role < R_RAVE || role >= NROLE)
        return 0;
    __builtin_memset(r, 0, sizeof *r);
    r->on = 1;
    r->dirt = r->filt = r->fb = r->chop = r->layer = r->busy = r->wander = 64;
#define S_(k, v) r->src[RS_##k] = (uint8_t)(v)
#define F_(k, v) r->fx[FX_##k] = (uint8_t)(v)
    switch (role) {
    case R_RAVE:                         /* hoovers, reeses, stabs: the 90s rave synth */
        S_(HOOVER, 10); S_(REESE, 6); S_(STAB, 8); S_(SAW, 2); S_(FM, 1); S_(SQUARE, 1);
        F_(CHORUS, 7); F_(ECHO, 5); F_(PHASER, 3); F_(OFF, 3); F_(DECIM, 1); F_(STUTTER, 1);
        r->dirt = 50; r->filt = 55;
        if (g_style == ST_JUNGLE) S_(REESE, 12);
        if (g_style == ST_HAPPY || g_style == ST_TECHNO) S_(STAB, 12);
        break;
    case R_KEYS:                         /* pianos and organs: happy chords, riffs */
        S_(PIANO, 12); S_(STAB, 3); S_(PLUCK, 3); S_(MODAL, 2); S_(WTBL, 2); S_(FM, 2); S_(STRING, 1);
        F_(ECHO, 7); F_(CHORUS, 6); F_(OFF, 4); F_(PHASER, 2); F_(COMB, 1);
        r->dirt = 15; r->filt = 30; r->fb = 25;
        if (g_style == ST_AMBIENT || g_style == ST_ORGANIC) S_(MODAL, 6);
        break;
    case R_VOX:                          /* 90s voices: shouted words, formants, chopped */
        S_(VOX, 12); S_(VOICE, 6); S_(SLICE, 2); S_(GRAIN, 2); S_(SAMPLE, 1);
        F_(ECHO, 7); F_(STUTTER, 3); F_(CHORUS, 3); F_(OFF, 3); F_(CODEC, 2); F_(DECIM, 1); F_(RING, 1);
        r->dirt = 35; r->chop = 70;
        break;
    case R_EXPER:                        /* EXPERIMENTAL: the circuits, strange and Pd-made (each key its own variant) */
        S_(FM, 8); S_(CHAOS, 7); S_(NOISE, 5); S_(WTBL, 5); S_(STRING, 4); S_(MODAL, 4); S_(SAW, 3); S_(GRAIN, 3);
        S_(PLUCK, 2); S_(VOICE, 2); S_(SAMPLE, 1);
        S_(TABLE, 5); S_(EARS, 6); S_(MATH, 6); S_(BLOW, 3);
        r->sc = 5;
        F_(ECHO, 6); F_(CODEC, 4); F_(RING, 4); F_(COMB, 3); F_(STUTTER, 3); F_(PHASER, 2); F_(OFF, 3); F_(DECIM, 2);
        r->dirt = 75; r->filt = 75; r->fb = 70; r->chop = 55; r->wander = 100;
        break;
    case R_MELODY:                       /* singable: plucks, bells, keys, soft leads; little dirt, an echo to sing in */
        S_(PLUCK, 8); S_(MODAL, 6); S_(PIANO, 4); S_(WTBL, 4); S_(FM, 4); S_(SAW, 3); S_(SQUARE, 3); S_(STRING, 3);
        S_(STAB, 2); S_(MATH, 2); S_(TABLE, 2); S_(BLOW, 4);
        F_(ECHO, 8); F_(CHORUS, 5); F_(OFF, 3); F_(PHASER, 2);
        r->dirt = 12; r->filt = 40; r->fb = 15; r->chop = 0; r->layer = 30;
        if (g_style == ST_AMBIENT || g_style == ST_ORGANIC) S_(MODAL, 10), S_(PLUCK, 10);
        if (g_style == ST_RAVE || g_style == ST_HAPPY) S_(STAB, 8), S_(SAW, 6);
        if (g_style == ST_TECHNO) S_(SQUARE, 7), S_(FM, 7);
        break;
    case R_NATURE:                       /* (its circuits are its own, role_nature: these for its FX) */
        S_(NOISE, 8); S_(MODAL, 4); S_(VOICE, 3); S_(GRAIN, 2);
        F_(ECHO, 7); F_(OFF, 5); F_(CHORUS, 3); F_(PHASER, 2); F_(COMB, 1);
        r->dirt = 5; r->filt = 30; r->fb = 10; r->chop = 0; r->layer = 10;
        break;
    case R_GRANULAR:                     /* a cloud of grains (a neighbour's sound, rendered: app.c gran_roll) */
        S_(GRAIN, 15);
        F_(ECHO, 6); F_(CHORUS, 5); F_(PHASER, 3); F_(OFF, 3); F_(COMB, 2);
        r->dirt = 25; r->filt = 60; r->fb = 40; r->chop = 15; r->layer = 30;
        break;
    case R_MUTABLE:                      /* anything at all: it becomes what it hears */
        S_(FM, 5); S_(WTBL, 5); S_(SAW, 4); S_(VOICE, 4); S_(MODAL, 3); S_(STRING, 3); S_(CHAOS, 3); S_(GRAIN, 3);
        S_(PLUCK, 3); S_(SAMPLE, 2);
        S_(TABLE, 3); S_(EARS, 4); S_(MATH, 3); S_(BLOW, 2);
        r->sc = 4;
        F_(ECHO, 5); F_(PHASER, 4); F_(COMB, 3); F_(CHORUS, 3); F_(DECIM, 2); F_(RING, 2); F_(OFF, 3);
        r->dirt = 50; r->filt = 90; r->fb = 50; r->chop = 25; r->layer = 40;
        break;
    case R_DUNGEON:                      /* dungeon synth: dark choirs, strings, harps, 8-bit flutes, bells, open fifths */
        S_(STRING, 7); S_(VOICE, 7); S_(PLUCK, 5); S_(WTBL, 4); S_(SQUARE, 4); S_(MODAL, 3); S_(SAW, 2); S_(TABLE, 2); S_(BLOW, 6);   /* flutes */
        F_(ECHO, 6); F_(CHORUS, 6); F_(PHASER, 2); F_(OFF, 1);
        r->dirt = 8; r->filt = 70; r->fb = 15; r->chop = 0; r->layer = 70; r->busy = 40; r->wander = 40;
        break;
    case R_80S:                          /* synthpop and italo (FM bells, polysynths, octave bass), electro (booms, robots) */
        S_(FM, 8); S_(SAW, 6); S_(SQUARE, 5); S_(STAB, 4); S_(PIANO, 3); S_(WTBL, 3); S_(VOICE, 3); S_(DROP, 2);
        S_(MATH, 4);                     /* phase distortion: the CZ's trick */
        F_(CHORUS, 9); F_(ECHO, 6); F_(PHASER, 2); F_(OFF, 2);
        r->dirt = 20; r->filt = 70; r->fb = 10; r->chop = 5; r->layer = 35;
        break;
    case R_90S:                          /* eurodance and trance (saws, piano stabs, offbeat bass), jungle and trip-hop */
        S_(SAW, 6); S_(PIANO, 6); S_(STAB, 6); S_(REESE, 4); S_(BREAK, 4); S_(HOOVER, 2); S_(VOX, 3); S_(SAMPLE, 2);
        F_(ECHO, 6); F_(CHORUS, 5); F_(PHASER, 2); F_(OFF, 4); F_(CODEC, 1);
        r->dirt = 30; r->filt = 60; r->fb = 15; r->chop = 15; r->layer = 40;
        if (g_style == ST_JUNGLE) S_(BREAK, 10), S_(REESE, 8);
        break;
    case R_STOCH:                        /* STOCHASTIC: SuperCollider's manner first, chaos and rung things after */
        r->sc = 15;
        S_(CHAOS, 2); S_(MODAL, 1);
        F_(ECHO, 6); F_(COMB, 3); F_(RING, 3); F_(OFF, 3); F_(PHASER, 2); F_(DECIM, 2);
        r->dirt = 40; r->filt = 60; r->fb = 55; r->chop = 10; r->layer = 45; r->wander = 90;
        if (g_style == ST_AMBIENT || g_style == ST_ORGANIC) S_(MODAL, 3);
        break;
    case R_INSTR:                        /* (its circuits are its own, role_instr: these for its FX) */
        S_(PLUCK, 6); S_(BLOW, 6); S_(PIANO, 4); S_(MODAL, 3); S_(STRING, 3);
        F_(ECHO, 6); F_(OFF, 6); F_(CHORUS, 4); F_(PHASER, 1);
        r->dirt = 5; r->filt = 40; r->fb = 10; r->chop = 0; r->layer = 10;
        break;
    default:                             /* BREAKS: drum breaks cut in sixteen, chopped and rearranged */
        S_(BREAK, 14); S_(SLICE, 4); S_(DROP, 2); S_(SAMPLE, 2);
        F_(OFF, 8); F_(DECIM, 3); F_(ECHO, 2); F_(STUTTER, 2); F_(CODEC, 1); F_(COMB, 1);
        r->dirt = 45; r->layer = 20;
        break;
    }
#undef S_
#undef F_
    return r;
}

/* a style's say in the dice, as a recipe: its sources, its FX, its chances, how busy */
static recipe_t g_style_rc;
static const recipe_t *style_recipe(int style, int role)
{
    recipe_t *r = &g_style_rc;
    if (style <= ST_EXPERIMENTAL || style >= NSTYLE || role >= NROLE)
        return 0;
    __builtin_memset(r, 0, sizeof *r);
    r->on = 1;
    r->dirt = r->filt = r->fb = r->chop = r->layer = r->busy = r->wander = 64;
#define S_(k, v) r->src[RS_##k] = (uint8_t)(v)
#define F_(k, v) r->fx[FX_##k] = (uint8_t)(v)
    switch (style * NROLE + role) {
    /* TECHNO: a kick on every beat, hats between, minor stabs into an echo, a dark bed */
    case ST_TECHNO * NROLE + R_BEAT: S_(DROP, 12); S_(SAMPLE, 5); S_(FM, 2); F_(OFF, 10); F_(DECIM, 2); r->layer = 50; r->dirt = 70; break;
    case ST_TECHNO * NROLE + R_GLITCH: S_(NOISE, 8); S_(SAMPLE, 4); S_(FM, 3); S_(CHAOS, 2); S_(VOX, 1); F_(OFF, 6); F_(ECHO, 3); F_(DECIM, 2); r->dirt = 40; break;
    case ST_TECHNO * NROLE + R_LEAD: S_(STAB, 12); S_(FM, 3); S_(SQUARE, 2); S_(WTBL, 2); F_(ECHO, 10); F_(CHORUS, 3); F_(OFF, 2); r->filt = 80; r->dirt = 30; break;
    case ST_TECHNO * NROLE + R_DRONE: S_(SAW, 5); S_(WTBL, 4); S_(GRAIN, 4); S_(STRING, 2); S_(REESE, 2); F_(ECHO, 6); F_(CHORUS, 4); F_(PHASER, 3); break;
    case ST_TECHNO * NROLE + R_ACID: S_(SAW, 10); S_(SQUARE, 6); S_(REESE, 2); F_(ECHO, 6); F_(DECIM, 2); F_(OFF, 4); break;
    /* RAVE: breaks and kicks, hoovers, voices shouting, organ stabs */
    case ST_RAVE * NROLE + R_BEAT: S_(BREAK, 8); S_(DROP, 6); S_(SAMPLE, 3); F_(OFF, 10); r->layer = 40; r->dirt = 80; break;
    case ST_RAVE * NROLE + R_GLITCH: S_(VOX, 12); S_(SLICE, 3); S_(STAB, 3); F_(ECHO, 8); F_(OFF, 3); F_(STUTTER, 3); r->dirt = 30; break;
    case ST_RAVE * NROLE + R_LEAD: S_(HOOVER, 14); S_(STAB, 6); S_(PIANO, 2); F_(CHORUS, 10); F_(ECHO, 4); F_(PHASER, 2); r->dirt = 35; r->filt = 40; break;
    case ST_RAVE * NROLE + R_DRONE: S_(STAB, 6); S_(SAW, 4); S_(HOOVER, 3); S_(VOICE, 3); F_(CHORUS, 6); F_(ECHO, 5); break;
    case ST_RAVE * NROLE + R_ACID: S_(HOOVER, 6); S_(REESE, 5); S_(SAW, 4); F_(OFF, 4); F_(ECHO, 3); break;
    /* HAPPY: a hard kick, the piano, voices, supersaw pads */
    case ST_HAPPY * NROLE + R_BEAT: S_(DROP, 12); S_(SAMPLE, 4); F_(OFF, 10); r->dirt = 90; r->layer = 50; break;
    case ST_HAPPY * NROLE + R_GLITCH: S_(VOX, 10); S_(PIANO, 2); S_(SAMPLE, 2); F_(ECHO, 8); F_(OFF, 2); r->dirt = 15; break;
    case ST_HAPPY * NROLE + R_LEAD: S_(PIANO, 14); S_(STAB, 3); S_(HOOVER, 2); F_(ECHO, 6); F_(CHORUS, 6); F_(OFF, 2); r->dirt = 10; r->filt = 15; r->fb = 10; r->chop = 10; break;
    case ST_HAPPY * NROLE + R_DRONE: S_(REESE, 4); S_(SAW, 4); S_(STAB, 4); S_(VOICE, 2); F_(CHORUS, 8); F_(ECHO, 3); r->dirt = 15; break;
    case ST_HAPPY * NROLE + R_ACID: S_(REESE, 4); S_(SAW, 6); S_(SQUARE, 4); F_(OFF, 6); break;
    /* JUNGLE: breaks cut up, a reese under them, voices, stabs and pads */
    case ST_JUNGLE * NROLE + R_BEAT: S_(BREAK, 15); F_(OFF, 10); F_(DECIM, 2); F_(ECHO, 1); r->layer = 8; r->dirt = 40; r->filt = 10; break;
    case ST_JUNGLE * NROLE + R_GLITCH: S_(VOX, 8); S_(SLICE, 4); S_(BREAK, 4); S_(STAB, 2); F_(ECHO, 8); F_(STUTTER, 3); F_(OFF, 2); break;
    case ST_JUNGLE * NROLE + R_LEAD: S_(STAB, 6); S_(PIANO, 3); S_(VOICE, 3); S_(WTBL, 3); S_(HOOVER, 3); F_(ECHO, 8); F_(CHORUS, 4); break;
    case ST_JUNGLE * NROLE + R_DRONE: S_(REESE, 10); S_(GRAIN, 3); S_(STRING, 2); F_(PHASER, 4); F_(CHORUS, 4); F_(ECHO, 3); r->dirt = 60; break;
    case ST_JUNGLE * NROLE + R_ACID: S_(REESE, 12); S_(SAW, 3); F_(OFF, 6); F_(PHASER, 2); break;
    /* ORGANIC: struck, plucked, bowed, breathed; little dirt */
    case ST_ORGANIC * NROLE + R_BEAT: S_(MODAL, 8); S_(SAMPLE, 6); S_(PLUCK, 3); S_(DROP, 3); F_(OFF, 6); F_(COMB, 3); F_(ECHO, 2); r->dirt = 20; break;
    case ST_ORGANIC * NROLE + R_GLITCH: S_(GRAIN, 6); S_(PLUCK, 6); S_(MODAL, 4); S_(SLICE, 3); S_(VOICE, 3); F_(ECHO, 5); F_(COMB, 4); r->dirt = 20; break;
    case ST_ORGANIC * NROLE + R_LEAD: S_(PLUCK, 8); S_(MODAL, 6); S_(STRING, 5); S_(VOICE, 4); S_(PIANO, 3); S_(BLOW, 5); F_(ECHO, 6); F_(CHORUS, 3); r->dirt = 15; break;
    case ST_ORGANIC * NROLE + R_DRONE: S_(GRAIN, 8); S_(MODAL, 6); S_(STRING, 5); S_(VOICE, 4); F_(ECHO, 6); F_(CHORUS, 3); r->dirt = 15; break;
    case ST_ORGANIC * NROLE + R_ACID: S_(PLUCK, 6); S_(STRING, 5); S_(SAW, 2); F_(ECHO, 4); F_(OFF, 3); r->dirt = 20; break;
    /* AMBIENT: slow, struck softly, clouds, long echoes */
    case ST_AMBIENT * NROLE + R_BEAT: S_(MODAL, 6); S_(SAMPLE, 4); S_(DROP, 3); F_(ECHO, 8); F_(OFF, 2); r->busy = 30; r->dirt = 20; break;
    case ST_AMBIENT * NROLE + R_GLITCH: S_(GRAIN, 6); S_(SLICE, 3); S_(MODAL, 3); S_(VOX, 2); F_(ECHO, 8); F_(COMB, 3); r->busy = 35; break;
    case ST_AMBIENT * NROLE + R_LEAD: S_(PIANO, 6); S_(PLUCK, 4); S_(MODAL, 4); S_(WTBL, 4); S_(STAB, 2); F_(ECHO, 10); r->busy = 40; r->dirt = 15; break;
    case ST_AMBIENT * NROLE + R_DRONE: S_(GRAIN, 8); S_(REESE, 2); S_(STRING, 4); S_(WTBL, 4); S_(VOICE, 4); S_(BLOW, 3); F_(CHORUS, 5); F_(ECHO, 6); F_(PHASER, 3); break;
    default: S_(WTBL, 4); S_(SAW, 4); S_(PLUCK, 3); F_(ECHO, 4); F_(OFF, 2); r->busy = 40; break;   /* AMBIENT's ACID */
    }
#undef S_
#undef F_
    return r;
}

/* SC mixed into a finished circuit (NATURE, GRANULAR): what reaches the OUT goes through one more thing of SC's: a
 * ringz~ it strikes, a filter wandering on lfnoise~, a chaotic tremolo from maps~, a gendy~ roughness, or a whole
 * b_sc voice beside it. Built after the OUT (read a block late: nothing heard) */
static void sc_color(gb_t *b)
{
    int j, o = -1, x, y, m, k;
    for (j = 0; j < b->n; j++)
        if (b->p->node[j].type == NT_OUT)
            o = j;
    if (o < 0 || !room(b, 4))
        return;
    g_cur = b;
    x = b->p->node[o].src[0];
    if (!x)
        return;
    k = g_r(5);
    switch (k) {
    case 0:                              /* struck: the sound rings a resonator at the note, half and half */
        y = g_add(b, NT_RINGZ, x, g_in(10, 40), SRC_NOTE, rv(g_ratio(0)), 0, msv(0.05f + g_f() * 0.6f));
        y = g_or(g_add(b, NT_MIX, x, 64, y, 64, 0, g_in(40, 90)), x);
        break;
    case 1:                              /* a band pass wandering on lfnoise~ curves */
        m = g_kind(g_add(b, NT_LFNOISE, 0, hzv(0.2f + g_f() * 3.0f), 0, g_in(60, 127), 0, 0), 2);
        y = g_add(b, NT_PITCH, g_or(m, SRC_LFO1), 64, 0, hzv(400.0f + g_f() * 1500.0f), 0, octv(1.0f + g_f() * 2.0f));
        y = g_or(g_add(b, NT_VCF, x, 64, g_or(y, 0), y ? 64 : hzv(1200.0f), 0, g_in(40, 100)), x);
        break;
    case 2:                              /* a chaotic tremolo: a map, slow, smoothed, on the level */
        m = g_kind(g_add(b, NT_MAPS, 0, hzv(3.0f + g_f() * 25.0f), 0, g_in(0, 127), 0, g_in(0, 127)), g_r(NMAPS));
        m = g_or(g_add(b, NT_SLEW, m, 64, 0, msv(0.01f), 0, msv(0.03f)), m);
        y = g_add(b, NT_ADD, m, g_in(20, 50), 0, 100, 0, 0);
        y = g_or(g_add(b, NT_MUL, x, 64, g_or(y, 0), 96, 0, 0), x);
        break;
    case 3:                              /* roughness: a low gendy~ on the level */
        m = g_add(b, NT_GENDY, 0, hzv(30.0f + g_f() * 200.0f), 0, g_in(30, 90), 0, g_in(30, 90));
        y = g_add(b, NT_ADD, m, g_in(15, 40), 0, 100, 0, 0);
        y = g_or(g_add(b, NT_MUL, x, 64, g_or(y, 0), 96, 0, 0), x);
        break;
    default:                             /* a voice of SC's beside it */
        y = b_sc(b, -1);
        y = y ? g_or(g_add(b, NT_MIX, x, 64, y, 64, 0, g_in(20, 60)), x) : x;
        break;
    }
    b->p->node[o].src[0] = (uint8_t)y;
}

/* a recipe's source, in the role's manner; -1: no recipe (the role picks) */
static int rcp_source(gb_t *b)
{
    int rs, r = b->role, fs, fv;
    /* SuperCollider's manner, in its own groups and where it was let in (a Pd group's scon: weight 5 if its recipe
     * says none), weighed with the sources; with no recipe, one roll in three (SC's own: one in twenty) */
    int scw = !g_scok ? 0 : g_rc ? ((g_rc->sc & 15u) ? (int)(g_rc->sc & 15u) : g_scown ? 0 : 5) : -1;
    if (scw > 0) {
        int i, sum = 0;
        for (i = 0; i < NRS; i++)
            sum += g_rc->src[i] & 15;
        if (g_peek(sum + scw) < scw)
            return b_sc(b, r == R_GLITCH ? 1 : r == R_DRONE ? 0 : -1);
    } else if (scw < 0 && g_peek(g_scown ? 20 : 3) == 0 && (r != R_BEAT || !g_scown))
        return b_sc(b, r == R_GLITCH ? 1 : r == R_DRONE ? 0 : -1);
    rs = g_rc ? g_weigh(g_rc->src, NRS) : -1;
    if (rs >= 0)
        g_made = (uint8_t)rs;
    static const uint32_t SK[NROLE] = {1u << SK_HIT, 1u << SK_HIT | 1u << SK_TEXTURE, 1u << SK_TONE,
                                       1u << SK_TONE | 1u << SK_TEXTURE, 1u << SK_TONE, 1u << SK_TONE, 1u << SK_TONE,
                                       1u << SK_TONE | 1u << SK_TEXTURE, 1u << SK_HIT | 1u << SK_LOOP,
                                       1u << SK_TONE | 1u << SK_TEXTURE | 1u << SK_HIT, 1u << SK_TONE,
                                       1u << SK_TEXTURE | 1u << SK_TONE, 1u << SK_TEXTURE | 1u << SK_TONE,
                                       1u << SK_TONE | 1u << SK_TEXTURE | 1u << SK_HIT, 1u << SK_TONE | 1u << SK_TEXTURE,
                                       1u << SK_TONE | 1u << SK_HIT, 1u << SK_TONE | 1u << SK_HIT | 1u << SK_LOOP,
                                       1u << SK_TONE, 1u << SK_TONE | 1u << SK_TEXTURE};
    int bend = r == R_GLITCH ? 1 : r == R_DRONE ? 0 : -1;
    switch (rs) {
    case RS_SAMPLE: return b_samp(b, SK[r]);
    case RS_SLICE: return b_slice(b);
    case RS_GRAIN: return b_grain(b);
    case RS_DROP: {                      /* a body that falls in pitch */
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.015f + g_f() * 0.12f), 0, 0);
        int pit = g_add(b, NT_PITCH, dc, 64, SRC_NOTE, rv(0.12f + g_f() * 0.4f), 0, octv(1.5f + g_f() * 3.5f));
        return g_add(b, g_p(0.75f) ? NT_SINE : NT_SAW, g_or(pit, SRC_NOTE), 64, 0, 0, 0, g_in(0, 50));
    }
    case RS_MODAL: return b_modal(b, r == R_DRONE);
    case RS_PLUCK: return b_pluck(b, r == R_GLITCH);
    case RS_VOICE: return b_voice(b, r == R_GLITCH);
    case RS_WTBL: return b_wtbl(b, bend);
    case RS_FM: return b_fm(b, bend, r == R_BEAT || r == R_GLITCH);
    case RS_SAW: return b_saw(b, bend);
    case RS_SQUARE:
        g_freq(b, r == R_ACID ? 1.0f : g_ratio(0), bend, &fs, &fv);
        return g_add(b, NT_PULSE, fs, fv, 0, g_in(40, 88), 0, 0);
    case RS_STRING: return b_string(b, bend);
    case RS_CHAOS: return b_chaos(b);
    case RS_NOISE: return b_noise(b);
    case RS_HOOVER: return b_hoover(b);
    case RS_REESE: return b_reese(b);
    case RS_STAB: return b_stab(b);
    case RS_PIANO: return b_piano(b);
    case RS_VOX: return b_vox(b);
    case RS_BREAK: return b_break(b);
    case RS_TABLE: return b_table(b, bend);
    case RS_EARS: return b_ears(b);
    case RS_MATH: return b_math(b, bend);
    case RS_BLOW: return b_blow(b, bend);
    default: return -1;
    }
}
/* a recipe's FX: 1 when it chose (dry, or one) */
static int rcp_fx(patch_t *p)
{
    int f = g_rc ? g_weigh(g_rc->fx, NFX) : -1;
    if (f < 0)
        return 0;
    if (f != FX_OFF)
        fx(p, f);
    else
        p->slot[SL_FX].type = FX_OFF;
    return 1;
}

static int p_shape(gb_t *b, int x, int harsh)
{
    static const uint8_t T[5] = {NT_TANH, NT_FOLD, NT_WRAP, NT_CRUSH, NT_RECT};
    int t = T[harsh ? g_r(5) : g_r(2)], g = 0;
    if (!x)
        return x;
    if (g_p(0.35f))
        g = SRC_PRESS;                   /* the finger presses the circuit */
    else if (g_p(0.4f))
        g = g_mod(b, g_r(2));
    if (g_p(0.3f)) {                     /* Pd's maths bending the wave */
        g_cur = b;
        switch (g_r(7)) {
        case 5: return g_or(g_add(b, NT_SQRT, x, 64, 0, 0, 0, 0), x);
        case 6: return g_or(g_add(b, NT_MODW, x, 64, g, g_in(30, 110), 0, 0), x);
        case 0: return g_or(g_add(b, NT_POW, x, 64, g, g_in(0, 127), 0, 0), x);
        case 1: return g_or(g_add(b, NT_COS, x, 64, g, g_in(0, harsh ? 90 : 30), 0, 0), x);
        case 2: return g_or(g_add(b, NT_CLIP, x, g_in(64, 120), 0, g_in(16, 54), 0, g_in(74, 112)), x);
        case 3: return g_or(g_add(b, NT_LRSHIFT, x, 64, g, g_in(0, 127), 0, g_in(20, 108)), x);
        default: return g_or(g_kind(g_add(b, NT_FEXPR, x, 64, g, g_in(40, 90), 0, g_in(40, 90)), 1 + g_r(7)), x);
        }
    }
    if (t == NT_CRUSH)
        return g_or(g_add(b, NT_CRUSH, x, 64, g, g_in(30, 105), 0, hzv(800.0f + g_f() * 14000.0f)), x);
    if (t == NT_RECT)
        return g_or(g_add(b, NT_RECT, x, 64, 0, 0, 0, 0), x);
    return g_or(g_add(b, t, x, 64, g, g_in(harsh ? 20 : 0, harsh ? 110 : 50), 0, g_in(50, 78)), x);
}
static int p_filter(gb_t *b, int x, int speed)
{
    int t = g_p(0.6f) ? NT_VCF : g_p(0.5f) ? NT_BP : NT_LOP, cs, cv, m;
    if (!x)
        return x;
    m = speed >= 0 ? (g_p(0.3f) ? SRC_PRESS : g_mod(b, speed)) : 0;
    if (m) {
        int c = g_p(0.5f) ? SRC_NOTE : 0;
        int pit = g_add(b, NT_PITCH, m, 64, c, c ? rv(2.0f + g_f() * 4.0f) : hzv(300.0f + g_f() * 3000.0f), 0,
                        octv(0.5f + g_f() * 3.0f));
        cs = pit;
        cv = 64;
        if (!pit) {
            cs = 0;
            cv = hzv(500.0f + g_f() * 4000.0f);
        }
    } else {
        cs = SRC_NOTE;
        cv = rv(1.0f + g_f() * 6.0f);
    }
    if (g_p(0.3f)) {                     /* one of Pd's: bob~, biquad~, slop~, cpole~, an allpass phaser */
        static const uint8_t PF[5] = {NT_BOB, NT_BIQUAD, NT_SLOP, NT_CPOLE, NT_ALLPASS};
        static const uint8_t BQ[5] = {0, 2, 2, 4, 3};   /* biquad~: LP, BP, BP, PEAK, NOTCH */
        t = PF[g_r(5)];
        g_cur = b;
        if (t == NT_BIQUAD)
            return g_or(g_kind(g_add(b, t, x, 64, cs, cv, 0, g_in(20, 100)), BQ[g_r(5)]), x);
        if (t == NT_CPOLE)               /* a resonator: the sound rings through it, mixed back */
            return g_or(g_add(b, NT_ADD, x, 40, g_add(b, t, x, 64, cs, cv, 0, g_in(80, 124)), 100, 0, 0), x);
        return g_or(g_add(b, t, x, 64, cs, cv, 0, g_in(30, 112)), x);
    }
    return g_or(g_add(b, t, x, 64, cs, cv, 0, g_in(30, 118)), x);
}
/* ratchets: the sound chopped by decays retriggered at a rhythm */
static int p_ratchet(gb_t *b, int x)
{
    int clk, dc;
    if (!x || !room(b, 3))
        return x;
    clk = g_add(b, NT_PULSE, 0, hzv((float)(2 << g_r(4)) * (1.0f + g_f())), 0, g_in(20, 64), 0, 0);
    dc = g_add(b, NT_DECAY, clk, 64, 0, msv(0.01f + g_f() * 0.12f), 0, 0);
    return g_or(g_add(b, NT_MUL, x, 64, dc, 127, 0, 0), x);
}
/* a cable back: a later node into an earlier inlet (a feedback loop, a block late) */
static void p_feedback(gb_t *b, int from)
{
    int j, k, tries;
    if (!from)
        return;
    for (tries = 0; tries < 8; tries++) {
        node_t *n;
        j = g_r(b->n);
        n = &b->p->node[j];
        if (NS(j) == from || n->type == NT_OFF || n->type >= NNT)
            continue;
        k = g_r(3);
        if ((NODE_KIND[n->type][k] == IK_IN || NODE_KIND[n->type][k] == IK_UNI) && n->src[k] == 0 &&
            n->type != NT_ENV && n->type != NT_DECAY) {
            n->src[k] = (uint8_t)from;
            n->val[k] = (uint8_t)g_in(8, 40);
            return;
        }
    }
}

/* ------------------------------------------------------------------- roles --- */
static void chain_default(patch_t *p)
{
    int s;
    for (s = 0; s < NSLOT; s++) {
        p->slot[s].type = 0;
        p->slot[s].k[0] = p->slot[s].k[1] = p->slot[s].k[2] = p->slot[s].k[3] = 64;
    }
    p->slot[SL_OSCA].type = OA_PATCH;
    p->slot[SL_OSCB].type = OB_OFF;
    p->slot[SL_SHAPE].type = SH_OFF;
    p->slot[SL_FILT].type = FI_OFF;
    p->env2.a = 0;
    p->env2.d = (uint8_t)g_in(40, 90);
    p->env2.s = 0;
    p->env2.r = 60;
    p->lfo[0].shape = (uint8_t)g_r(NLS);
    p->lfo[0].rate = (uint8_t)g_in(10, 80);
    p->lfo[1].shape = (uint8_t)g_r(NLS);
    p->lfo[1].rate = (uint8_t)g_in(30, 110);
    p->level = 100;
    p->pan = (uint8_t)g_in(44, 84);
}
static void amp(patch_t *p, int type, int a, int d, int s, int r)
{
    p->slot[SL_AMP].type = (uint8_t)type;
    p->slot[SL_AMP].k[0] = (uint8_t)g_clamp(a, 0, 127);
    p->slot[SL_AMP].k[1] = (uint8_t)g_clamp(d, 0, 127);
    p->slot[SL_AMP].k[2] = (uint8_t)g_clamp(s, 0, 127);
    p->slot[SL_AMP].k[3] = (uint8_t)g_clamp(r, 0, 127);
}
static void fx(patch_t *p, int type)
{
    p->slot[SL_FX].type = (uint8_t)type;
    p->slot[SL_FX].k[0] = (uint8_t)g_in(20, 110);
    p->slot[SL_FX].k[1] = (uint8_t)g_in(20, 100);
    p->slot[SL_FX].k[2] = (uint8_t)g_in(10, 80);
    p->slot[SL_FX].k[3] = (uint8_t)g_in(15, 60);
}

static int role_beat(gb_t *b)
{
    int body = 0, top = 0;
    patch_t *p = b->p;
    switch ((body = rcp_source(b)) >= 0 ? -1 : g_p(0.25f) ? 9 : g_p(0.2f) ? 8 : g_r(4)) {
    case -1: break;
    case 9: body = b_samp(b, 1u << SK_HIT); break;   /* a hit from the samples */
    case 8: body = b_modal(b, 0); break;  /* a struck thing */
    case 0:
    case 1: {                            /* a body that falls in pitch */
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.015f + g_f() * 0.12f), 0, 0);
        int pit = g_add(b, NT_PITCH, dc, 64, SRC_NOTE, rv(0.12f + g_f() * 0.4f), 0, octv(1.5f + g_f() * 3.5f));
        body = g_add(b, g_p(0.75f) ? NT_SINE : NT_SAW, pit, 64, g_p(0.3f) ? g_mod(b, 2) : 0, g_in(0, 40), 0,
                     g_in(0, 50));
        break;
    }
    case 2: body = b_fm(b, -1, 1); break;   /* metal */
    default: body = b_chaos(b); break;      /* a zap of numbers */
    }
    if (g_pr(0.6f, RC_LAYER)) {          /* a noise or click layer, shorter */
        int src = g_p(0.3f) ? b_samp(b, 1u << SK_HIT) : g_p(0.6f) ? b_noise(b) : b_chaos(b);
        int dc = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.004f + g_f() * 0.06f), 0, 0);
        top = g_add(b, NT_MUL, src, 64, dc, 127, 0, 0);
    }
    if (g_pr(0.5f, RC_DIRT))
        body = p_shape(b, body, g_p(0.4f));
    if (g_rc && g_rc->filt > 64 && g_p((float)(g_rc->filt - 64) / 64.0f))
        body = p_filter(b, body, -1);    /* (a recipe's: BEAT has none as built) */
    if (g_rc && g_pr(0.15f, RC_CHOP))
        body = p_ratchet(b, body);
    amp(p, AM_PERC, 0, g_in(60, 98), g_in(20, 90), g_in(0, 110));
    if (!rcp_fx(p) && g_p(0.25f))
        fx(p, g_p(0.5f) ? FX_DECIM : FX_COMB);
    if (g_p(0.3f)) {
        p->slot[SL_SHAPE].type = SH_DRIVE;
        p->slot[SL_SHAPE].k[0] = (uint8_t)g_in(10, 60);
        p->slot[SL_SHAPE].k[3] = 127;
    }
    p->level = 115;
    g_add(b, NT_OUT, body, 64, top, g_in(30, 70), 0, 90);
    return 0;
}

static int role_glitch(gb_t *b)
{
    int x, y = 0;
    patch_t *p = b->p;
    switch ((x = rcp_source(b)) >= 0 ? -1 : g_p(0.16f) ? 20 + g_r(2) : g_p(0.5f) ? 9 + g_r(4) : g_r(5)) {
    case -1: break;
    case 20: x = b_ears(b); break;       /* a circuit that listens to itself */
    case 21: x = b_math(b, 1); break;
    case 11: x = b_voice(b, 1); break;   /* a robot talking */
    case 12: x = g_p(0.5f) ? b_pluck(b, 1) : b_modal(b, 0); break;
    case 9: x = b_slice(b); break;       /* a loop cut up */
    case 10: x = b_samp(b, 1u << SK_HIT | 1u << SK_TEXTURE); break;
    case 0: x = b_chaos(b); break;
    case 1: x = b_fm(b, 1, g_p(0.6f)); break;
    case 2: x = b_saw(b, 1); break;
    case 3: x = b_string(b, 1); break;
    default: x = b_chaos(b); y = b_chaos(b); x = g_or(g_add(b, NT_MUL, x, 64, y, 127, 0, 0), x); break;
    }
    if (g_pr(0.7f, RC_DIRT))
        x = p_shape(b, x, 1);
    if (g_pr(0.5f, RC_CHOP))
        x = p_ratchet(b, x);
    if (g_pr(0.5f, RC_FILT))
        x = p_filter(b, x, g_r(3));
    if (g_pr(0.5f, RC_FB))
        p_feedback(b, x);
    if (g_p(0.2f))
        x = p_pd(b, x, 0);
    if (g_pr(0.4f, RC_LAYER)) {          /* a second, rougher voice of itself */
        int c = g_add(b, NT_CRUSH, x, 64, 0, g_in(20, 90), 0, hzv(400.0f + g_f() * 6000.0f));
        y = c;
    }
    if (g_p(0.5f))
        amp(p, AM_PERC, 0, g_in(50, 100), g_in(10, 100), g_in(0, 127));
    else
        amp(p, AM_ADSR, g_in(0, 20), g_in(30, 90), g_in(30, 120), g_in(20, 70));
    if (!rcp_fx(p) && g_p(0.6f)) {
        static const uint8_t F[8] = {FX_STUTTER, FX_DECIM, FX_RING, FX_ECHO, FX_COMB, FX_CODEC, FX_CODEC, FX_PHASER};
        fx(p, F[g_r(8)]);
    }
    p->level = 100;
    g_add(b, NT_OUT, x, 64, y, g_in(20, 60), 0, 90);
    return 0;
}

static int role_lead(gb_t *b)
{
    int x;
    patch_t *p = b->p;
    switch ((x = rcp_source(b)) >= 0 ? -1 : g_p(0.18f) ? 20 + g_r(3) : g_p(0.55f) ? 9 + g_r(5) : g_r(4)) {
    case -1: break;
    case 20: x = b_table(b, g_p(0.4f) ? 0 : -1); break;   /* a sample as a wave */
    case 21: x = b_math(b, g_p(0.4f) ? 0 : -1); break;    /* phase distortion, sync, curves */
    case 22: x = b_blow(b, g_p(0.3f) ? 0 : -1); break;    /* a clarinet, a flute */
    case 9: x = b_samp(b, 1u << SK_TONE); break;   /* a voice, a bell, a pluck from the samples */
    case 10: x = b_pluck(b, 0); break;
    case 11: x = b_modal(b, 0); break;   /* a bell, a bar */
    case 12: x = b_voice(b, 0); break;
    case 13: x = b_wtbl(b, g_p(0.4f) ? 0 : -1); break;
    case 0: x = b_fm(b, g_p(0.4f) ? 0 : -1, g_p(0.25f)); break;
    case 1:
    case 2: x = b_saw(b, g_p(0.4f) ? 0 : -1); break;
    default: x = b_string(b, -1); break;
    }
    if (g_pr(0.6f, RC_DIRT))
        x = p_shape(b, x, g_p(0.3f));
    if (!g_rc || g_pr(1.0f, RC_FILT))
        x = p_filter(b, x, g_p(0.5f) ? 0 : -1);
    if (g_pr(0.3f, RC_FB))
        p_feedback(b, x);
    if (g_p(0.12f))
        x = p_pd(b, x, g_p(0.5f));
    if (g_pr(0.25f, RC_CHOP))
        x = p_ratchet(b, x);
    if (g_rc && g_pr(0.1f, RC_LAYER) && room(b, 2)) {   /* (a recipe's) a fifth above, under it */
        int y = g_add(b, NT_SAW, SRC_NOTE, rv(1.5f), 0, g_in(0, 60), 0, 0);
        x = g_or(g_add(b, NT_MIX, x, 64, y, 64, 0, g_in(20, 50)), x);
    }
    amp(p, AM_ADSR, g_in(0, 40), g_in(50, 95), g_in(50, 120), g_in(40, 85));
    p->env2.d = (uint8_t)g_in(40, 85);
    if (g_p(0.45f)) {
        p->mono = 127;
        p->glide = (uint8_t)g_in(10, 70);
    }
    if (!rcp_fx(p) && g_p(0.5f)) {
        static const uint8_t F[5] = {FX_ECHO, FX_ECHO, FX_COMB, FX_CHORUS, FX_PHASER};
        fx(p, F[g_r(5)]);
    }
    g_add(b, NT_OUT, x, 64, 0, 64, 0, 90);
    return 0;
}

/* ACID: one saw or square, mono, into a resonant ladder its envelope snaps open; the accents open it further and
 * the slides glide (the life's slide steps, PLAY). The knobs are a 303's: CUTOFF, RESO, ENV MOD, DECAY.
 * Original recipes on a classic idea: a sub, a wavetable or the samples' PLUCK sometimes stand in for the oscillator. */
static int role_acid(gb_t *b)
{
    patch_t *p = b->p;
    int fs, fv, x;
    mod_t *m = p->mod;
    g_freq(b, 1.0f, -1, &fs, &fv);
    switch ((x = rcp_source(b)) >= 0 ? -1 : g_r(8)) {
    case -1: break;
    case 0:
    case 1:
    case 2: x = g_add(b, NT_SAW, fs, fv, 0, g_in(0, 12), 0, 0); break;
    case 3:
    case 4: x = g_add(b, NT_PULSE, fs, fv, 0, g_in(54, 74), 0, 0); break;   /* square */
    case 5: {                            /* a saw over a square an octave down */
        int a = g_add(b, NT_SAW, fs, fv, 0, 0, 0, 0), sub = g_add(b, NT_PULSE, SRC_NOTE, rv(0.5f), 0, 64, 0, 0);
        x = g_or(g_add(b, NT_MIX, a, 64, sub, 64, 0, g_in(30, 70)), a);
        break;
    }
    case 6: x = g_add(b, NT_WTBL, fs, fv, 0, g_in(20, 60), 0, g_in(0, 70)); break;   /* saw..square, bent */
    default: {                           /* two saws a hair apart */
        int a = g_add(b, NT_SAW, fs, fv, 0, 0, 0, 0), c = g_add(b, NT_SAW, SRC_NOTE, rv(1.006f), 0, 0, 0, 0);
        x = g_or(g_add(b, NT_ADD, a, 64, c, 64, 0, 0), a);
        break;
    }
    }
    p->slot[SL_SHAPE].type = SH_DRIVE;   /* the grit, mostly off: K4 brings it in */
    p->slot[SL_SHAPE].k[0] = (uint8_t)g_in(50, 110);
    p->slot[SL_SHAPE].k[1] = 64;
    p->slot[SL_SHAPE].k[2] = (uint8_t)g_in(70, 110);
    p->slot[SL_SHAPE].k[3] = (uint8_t)((g_rc ? !g_pr(0.4f, RC_DIRT) : g_p(0.6f)) ? g_in(0, 30) : g_in(40, 90));
    p->slot[SL_FILT].type = FI_ACID;
    p->slot[SL_FILT].k[0] = (uint8_t)g_in(22, 48);    /* cutoff: low, the envelope opens it */
    p->slot[SL_FILT].k[1] = (uint8_t)g_in(80, 118);   /* reso */
    p->slot[SL_FILT].k[2] = (uint8_t)g_in(96, 124);   /* env mod: up */
    p->slot[SL_FILT].k[3] = (uint8_t)g_in(20, 60);    /* key */
    p->env2.a = 0;
    p->env2.d = (uint8_t)g_in(28, 72);
    p->env2.s = 0;
    p->env2.r = (uint8_t)g_in(10, 30);
    amp(p, AM_ADSR, 0, g_in(50, 85), g_in(80, 115), g_in(6, 20));
    m[0].src = MS_VEL;                   /* the accent: the envelope wider, the cutoff higher */
    m[0].dest = (uint8_t)(MD_SLOT0 + SL_FILT * NKNOB + 2);
    m[0].amt = (int8_t)g_in(18, 40);
    m[1].src = MS_VEL;
    m[1].dest = (uint8_t)(MD_SLOT0 + SL_FILT * NKNOB);
    m[1].amt = (int8_t)g_in(6, 16);
    if (g_rc && g_pr(0.3f, RC_FB))
        p_feedback(b, x);
    if (g_rc && g_pr(0.2f, RC_CHOP))
        x = p_ratchet(b, x);
    if (g_pr(0.35f, RC_FILT)) {          /* a slow hand on the cutoff */
        p->lfo[0].rate = (uint8_t)g_in(3, 20);
        m[2].src = MS_LFO1;
        m[2].dest = (uint8_t)(MD_SLOT0 + SL_FILT * NKNOB);
        m[2].amt = (int8_t)g_in(5, 14);
    }
    p->mono = 127;
    p->glide = (uint8_t)g_in(14, 34);
    switch (rcp_fx(p) ? -1 : g_r(6)) {   /* after it: a dub echo, bits, the codec, a phaser, or dry */
    case 0:
    case 1: fx(p, FX_ECHO); break;
    case 2: fx(p, FX_DECIM); p->slot[SL_FX].k[3] = (uint8_t)g_in(15, 45); break;
    case 3: fx(p, FX_CODEC); p->slot[SL_FX].k[3] = (uint8_t)g_in(20, 50); break;
    case 4: fx(p, FX_PHASER); break;
    default: break;
    }
    g_add(b, NT_OUT, x, 64, 0, 64, 0, 90);
    return 0;
}
/* its knobs: CUTOFF, RESO, ENV MOD (and DECAY with it), DRIVE */
static void acid_bends(sound_t *s)
{
    static const uint8_t T[NKNOB][2] = {{BT_SLOT0 + SL_FILT * 4, 0xFF},
                                        {BT_SLOT0 + SL_FILT * 4 + 1, 0xFF},
                                        {BT_SLOT0 + SL_FILT * 4 + 2, BT_ENV2D},
                                        {BT_SLOT0 + SL_SHAPE * 4 + 3, BT_SLOT0 + SL_SHAPE * 4}};
    static const int8_t D[NKNOB][2] = {{100, 0}, {60, 0}, {70, 60}, {110, 40}};
    int k, i;
    for (k = 0; k < NKNOB; k++) {
        for (i = 0; i < NBEND; i++) {
            bend_t *bd = &s->bend[k][i];
            bd->tgt = i < 2 ? T[k][i] : 0xFF;
            bd->depth = i < 2 ? D[k][i] : 0;
            bd->curve = BC_LIN;
        }
        s->knob[k] = 64;
    }
}

static int role_drone(gb_t *b)
{
    int x, y, m;
    patch_t *p = b->p;
    switch ((x = rcp_source(b)) >= 0 ? -1 : g_p(0.18f) ? 20 + g_r(3) : g_r(10)) {
    case -1: break;
    case 20: x = b_table(b, 0); break;
    case 21: x = b_ears(b); break;
    case 22: x = b_blow(b, 0); break;
    case 0:
    case 1:
    case 2: x = b_grain(b); break;
    case 3: x = b_voice(b, 0); break;    /* a choir of one */
    case 4: x = b_modal(b, 1); break;    /* a bowed metal */
    case 5: x = b_wtbl(b, 0); break;
    case 6: x = b_fm(b, 0, g_p(0.3f)); break;
    case 7: x = b_saw(b, 0); break;
    default: x = b_string(b, 0); break;
    }
    y = g_pr(0.6f, RC_LAYER) ? g_add(b, g_p(0.5f) ? NT_SAW : NT_SINE, SRC_NOTE, rv(g_p(0.5f) ? 2.0f : 1.5f), 0, g_in(40, 127), 0,
                          g_in(0, 40))
                  : 0;
    if (y && room(b, 2)) {               /* the two breathe into each other */
        m = g_mod(b, 0);
        x = g_or(g_add(b, NT_MIX, x, 64, y, 64, m, 64), x);
    }
    if (g_pr(0.6f, RC_DIRT))
        x = p_shape(b, x, 0);
    if (!g_rc || g_pr(1.0f, RC_FILT))
        x = p_filter(b, x, 0);
    if (g_rc && g_pr(0.1f, RC_CHOP))
        x = p_ratchet(b, x);
    if (g_pr(0.6f, RC_FB) && room(b, 1)) {   /* a resonant smear */
        int d = g_add(b, NT_DELAY, x, 64, 0, msv(0.01f + g_f() * 0.035f), 0, g_in(85, 120));
        if (d)
            x = g_or(g_add(b, NT_ADD, x, 64, d, g_in(70, 100), 0, 0), x);
    }
    if (g_pr(0.3f, RC_FB))
        p_feedback(b, x);
    if (g_p(0.2f))
        x = p_pd(b, x, 1);
    amp(p, AM_ADSR, g_in(60, 105), g_in(70, 110), g_in(90, 127), g_in(85, 115));
    if (!rcp_fx(p)) {
        static const uint8_t F[5] = {FX_ECHO, FX_ECHO, FX_COMB, FX_CHORUS, FX_PHASER};
        fx(p, F[g_r(5)]);
    }
    p->slot[SL_FX].k[3] = (uint8_t)g_in(35, 75);
    p->lfo[0].rate = (uint8_t)g_in(5, 40);
    p->level = 96;
    g_add(b, NT_OUT, x, 64, 0, 64, 0, 90);
    return 0;
}

/* a name: two or three syllables of nonsense */
static void g_name(char *d, int role)
{
    static const char C[] = "BDGKLMNPRSTVZXJ";
    static const char V[] = "AEIOUY";
    static const char *const END[NROLE] = {"K", "X", "N", "M", "Z", "V", "P", "Y", "B", "Q", "L", "W", "G", "U", "D", "O", "J", "R",
                                           "S"};
    int i = 0, s, ns = g_in(2, 3);
    for (s = 0; s < ns && i < 5; s++) {
        d[i++] = C[g_r(15)];
        d[i++] = V[g_r(6)];
        if (g_p(0.25f))
            d[i++] = C[g_r(15)];
    }
    if (g_p(0.4f))
        d[i++] = END[role][0];
    d[i] = 0;
}

/* ------------------------------------------------------------------- bends --- */
/* the bytes worth bending: every inlet of a live node, and the knobs of the live slots after it */
static int bend_points(const patch_t *p, uint8_t *list)
{
    int j, k, n = 0;
    for (j = 0; j < NNODE; j++) {
        uint8_t t = p->node[j].type;
        if (!t || t >= NNT)
            continue;
        for (k = 0; k < 3; k++)
            if (NODE_KIND[t][k] && t != NT_OUT)
                list[n++] = (uint8_t)(j * 3 + k);
    }
    if (p->slot[SL_FILT].type)
        list[n++] = (uint8_t)(BT_SLOT0 + SL_FILT * 4), list[n++] = (uint8_t)(BT_SLOT0 + SL_FILT * 4 + 1);
    list[n++] = (uint8_t)(BT_SLOT0 + SL_AMP * 4 + 1);
    if (p->slot[SL_FX].type) {
        list[n++] = (uint8_t)(BT_SLOT0 + SL_FX * 4);
        list[n++] = (uint8_t)(BT_SLOT0 + SL_FX * 4 + 1);
    }
    if (p->slot[SL_SHAPE].type)
        list[n++] = (uint8_t)(BT_SLOT0 + SL_SHAPE * 4);
    return n;
}
static void bend_roll(sound_t *s, int knob)
{
    uint8_t list[BT_N];
    int n = bend_points(&s->p, list), i, k0 = knob < 0 ? 0 : knob, k1 = knob < 0 ? NKNOB - 1 : knob, k;
    for (k = k0; k <= k1; k++) {
        int nb = g_in(2, NBEND);
        for (i = 0; i < NBEND; i++) {
            bend_t *bd = &s->bend[k][i];
            if (i >= nb || !n) {
                bd->tgt = 0xFF;
                continue;
            }
            bd->tgt = list[g_r(n)];
            bd->depth = (int8_t)(g_in(30, 110) * (g_p(0.5f) ? 1 : -1));
            bd->curve = (uint8_t)(g_p(0.5f) ? BC_LIN : g_in(1, NBC - 1));
        }
        s->knob[k] = 64;
    }
}
static uint8_t *bend_byte(patch_t *p, uint8_t tgt)
{
    if (tgt == BT_ENV2D)
        return &p->env2.d;
    if (tgt < BT_SLOT0)
        return &p->node[tgt / 3].val[tgt % 3];
    if (tgt < BT_N)
        return &p->slot[(tgt - BT_SLOT0) / 4].k[(tgt - BT_SLOT0) % 4];
    return 0;
}
/* the sound as heard: the circuit, each bend point moved by its knob */
static void bend_apply(const sound_t *s, patch_t *dst)
{
    int k, i;
    *dst = s->p;
    for (k = 0; k < NKNOB; k++) {
        float u = ((float)s->knob[k] - 64.0f) * (1.0f / 64.0f), c;
        for (i = 0; i < NBEND; i++) {
            const bend_t *bd = &s->bend[k][i];
            uint8_t *v = bend_byte(dst, bd->tgt);
            if (!v)
                continue;
            switch (bd->curve) {
            case BC_FOLD: c = fm_sin_turns(u * 0.75f); break;           /* there and back again */
            case BC_STEP: c = fm_floorf(u * 3.0f + 0.5f) * (1.0f / 3.0f); break;
            case BC_SQ: c = u * fm_fabsf(u); break;
            default: c = u; break;
            }
            *v = (uint8_t)g_clamp((int)*v + (int)((float)bd->depth * c), 0, 127);
        }
    }
}
/* what a knob mostly moves: the node (or slot) of its first bend point */
static const char *bend_label(const sound_t *s, int k, const char *const *node_names, const char *const *slot_names)
{
    uint8_t t = s->bend[k][0].tgt;
    if (t < BT_SLOT0) {
        uint8_t ty = s->p.node[t / 3].type;
        return node_names[ty < NNT ? ty : 0];
    }
    if (t < BT_N)
        return slot_names[(t - BT_SLOT0) / 4];
    return "-";
}

/* ---------------------------------------------------------------- the test --- */
/* the graph played here, unheard: its peak, or -1 when it explodes; the level is set so the peak lands near 1 */
static nstate_t g_st;
static int16_t g_dl[2][NODE_DELAY] PLAT_POOL;
static float g_probe(const patch_t *p, int role, float *rms_out)
{
    nctl_t c;
    float buf[NODE_BLOCK], peak = 0.0f, sum = 0.0f, dc = 0.0f;
    int blk, i, nblk = role == R_DRONE ? 400 : 260, cnt = 0;
    __builtin_memset(&c, 0, sizeof c);
    c.note_hz = 261.6f;
    c.vel = 0.8f;
    c.rnd = 0.3f;
    c.m[0] = c.m[1] = c.m[2] = c.m[3] = 0.5f;
    nodes_reset(&g_st, g_u());
    __builtin_memset(g_dl, 0, sizeof g_dl);
    for (blk = 0; blk < nblk; blk++) {
        c.gate = blk < 120 ? 1.0f : 0.0f;
        c.env1 = c.gate;
        c.env2 = blk < 60 ? 1.0f - (float)blk / 60.0f : 0.0f;
        c.lfo1 = fm_sin_turns((float)blk * 0.003f);
        c.lfo2 = fm_sin_turns((float)blk * 0.011f);
        nodes_run(p->node, &c, &g_st, g_dl[0], g_dl[1], buf, NODE_BLOCK);
        for (i = 0; i < (int)NODE_BLOCK; i++) {
            float x = buf[i];
            if (!(x == x))
                return -1.0f;
            dc += (x - dc) * 0.002f;
            x -= dc;
            if (fm_fabsf(x) > peak)
                peak = fm_fabsf(x);
            if (blk < 140) {
                sum += x * x;
                cnt++;
            }
        }
    }
    *rms_out = fm_sqrtf(sum / (float)(cnt ? cnt : 1));
    return peak;
}
/* set OUT's level from the test; 0 = keep it, -1 = throw it away */
static int g_level(patch_t *p, int role)
{
    float rms, pk = g_probe(p, role, &rms);
    int j;
    if (pk < 0.0f || pk > 3.85f || pk < 0.02f || rms < 0.004f)
        return -1;
    for (j = NNODE - 1; j >= 0; j--)
        if (p->node[j].type == NT_OUT) {
            float lv = (float)p->node[j].val[2] * (1.0f / pk) * (role == R_BEAT ? 1.0f : 0.8f);
            p->node[j].val[2] = (uint8_t)g_clamp((int)(lv + 0.5f), 6, 127);
            return 0;
        }
    return 0;
}

/* ----------------------------------------------------------------- the dice --- */
/* ------------------------------------------------------------------- life --- */
/* k hits spread over n steps, turned by r */
static uint16_t euclid(int k, int n, int r)
{
    uint16_t m = 0;
    int i;
    for (i = 0; i < n; i++)
        if (((i + r) * k) % n < k)
            m |= (uint16_t)(1u << i);
    return m;
}
static void gen_life(life_t *l, int role)
{
    int i;
    __builtin_memset(l, 0, sizeof *l);
    l->prob = 127;
    l->root = 60;
    switch (role) {
    case R_BEAT: {                      /* a rhythm, hits spread evenly, sometimes an octave up */
        static const uint8_t N[4] = {16, 16, 12, 8};
        l->steps = N[g_r(4)];
        l->div = 1;
        l->trig = euclid(g_in(2, l->steps / 2 + 1), l->steps, g_r(l->steps));
        l->trig |= 1u;
        l->acc = euclid(g_in(1, 3), l->steps, 0) & l->trig;
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = (int8_t)(g_p(0.15f) ? (g_p(0.5f) ? 12 : -12) : 0);
        l->len = (uint8_t)g_in(4, 12);
        l->ratchet = (uint8_t)(g_p(0.4f) ? g_in(5, 30) : 0);
        l->prob = (uint8_t)g_in(100, 127);
        break;
    }
    case R_GLITCH: {                     /* scattered, odd lengths, stutters, jumps */
        static const uint8_t N[6] = {16, 5, 7, 11, 13, 9};
        static const int8_t JUMP[8] = {0, 0, 12, -12, 7, 19, 1, 6};
        l->steps = N[g_r(6)];
        l->div = (uint8_t)(g_p(0.7f) ? 1 : 2);
        for (i = 0; i < l->steps; i++)
            if (g_p(0.3f + g_f() * 0.3f))
                l->trig |= (uint16_t)(1u << i);
        l->trig |= 1u;
        l->acc = (uint16_t)(g_u() & l->trig);
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = JUMP[g_r(8)];
        l->len = (uint8_t)g_in(2, 10);
        l->ratchet = (uint8_t)g_in(20, 90);
        l->prob = (uint8_t)g_in(70, 120);
        break;
    }
    case R_LEAD: {                       /* a phrase walking a scale */
        static const uint8_t N[3] = {16, 8, 12};
        int at = g_r(4);
        l->steps = N[g_r(3)];
        l->div = (uint8_t)(g_p(0.6f) ? 2 : 1);
        for (i = 0; i < l->steps; i++) {
            if (g_p(0.45f))
                l->trig |= (uint16_t)(1u << i);
            at = g_clamp(at + g_in(-2, 2), 0, 9);
            l->note[i] = (int8_t)at;     /* a degree of the song's mode */
        }
        l->flags = LF_TONAL;
        l->trig |= 1u;
        l->acc = euclid(g_in(1, 4), l->steps, 0) & l->trig;
        l->len = (uint8_t)g_in(8, 40);
        l->ratchet = (uint8_t)(g_p(0.25f) ? g_in(5, 25) : 0);
        l->prob = (uint8_t)g_in(90, 127);
        l->root = 60;
        break;
    }
    case R_ACID: {                       /* a 303's line: sixteen 16ths, accents, slides, octave jumps */
        static const int8_t DEG[10] = {0, 0, 0, 0, 1, 2, 3, 4, -1, -2};
        int run_len = 0;
        l->steps = (uint8_t)(g_p(0.8f) ? 16 : g_p(0.5f) ? 12 : 8);
        l->div = 1;
        for (i = 0; i < l->steps; i++) {
            if (g_p(0.62f))
                l->trig |= (uint16_t)(1u << i);
            l->note[i] = g_p(0.3f) && i ? l->note[i - 1] : DEG[g_r(10)];
            if (g_p(0.18f))
                l->up |= (uint16_t)(1u << i);
            if (g_p(0.22f))
                l->acc |= (uint16_t)(1u << i);
        }
        l->trig |= 1u;
        for (i = 0; i < l->steps; i++)   /* slides: between two notes, never too many in a row */
            if ((l->trig >> i & 1u) && (l->trig >> ((i + 1) % l->steps) & 1u) && run_len < 2 && g_p(0.25f)) {
                l->slide |= (uint16_t)(1u << i);
                run_len++;
            } else
                run_len = 0;
        l->acc &= l->trig;
        l->flags = LF_TONAL;
        l->len = (uint8_t)g_in(8, 13);
        l->prob = (uint8_t)g_in(118, 127);
        l->root = (uint8_t)(g_p(0.7f) ? 36 : 48);
        break;
    }
    default: {                           /* a long breath: a bar or more each, a chord drifting */
        l->steps = (uint8_t)(g_p(0.5f) ? 4 : 2);
        l->div = 16;
        l->trig = (uint16_t)(g_p(0.5f) ? 0x5 : 0x1);
        if (l->steps == 4 && g_p(0.4f))
            l->trig = 0xF;
        for (i = 0; i < LIFE_MAX; i++) {     /* chord tones: the root, the third, the fifth, below */
            static const int8_t CT[6] = {0, 2, 4, -3, 7, -1};
            l->note[i] = CT[g_r(6)];
        }
        l->note[0] = 0;
        l->flags = LF_TONAL;
        l->len = (uint8_t)(l->trig == 0x1 ? 60 : 30);
        l->prob = 127;
        l->root = 48;
        break;
    }
    }
}

/* MELODY's life: a melody that sounds right, as degrees of the song's mode (LF_TONAL: HARMONY's key and mode, moved
 * by the chord of the moment). One of three kinds:
 *   HOOK     a motif of 2..4 notes in a short rhythm, said again and again, the last time a little changed
 *   PHRASE   two bars that ask and answer: the answer starts as the question did and comes home to the root
 *   ARPEGGIO the chord's own notes up, down or broken, an octave on top; it follows the chords as they change
 * Small steps mostly, the root on the first step, no leading note (the 7th degree) held at an end */
enum { MK_HOOK, MK_PHRASE, MK_ARP, MK_MARKOV, NMK };
static void melody_life(life_t *l)
{
    static const int8_t STEP[8] = {-2, -1, -1, 1, 1, 2, 0, 3};      /* how a melody moves: mostly by a step */
    int i, kind = g_r(NMK);
    __builtin_memset(l, 0, sizeof *l);
    l->flags = LF_TONAL;
    l->prob = 127;
    l->root = 60;
    switch (kind) {
    case MK_HOOK: {
        static const uint8_t CELL[6] = {0x0Bu, 0x0Du, 0x09u, 0x07u, 0x05u, 0x0Fu};   /* rhythms of 4 steps */
        int m = g_p(0.25f) ? 3 : 4, cell = CELL[g_r(6)], at = g_p(0.5f) ? 0 : g_p(0.5f) ? 2 : 4;
        int8_t motif[4];
        for (i = 0; i < m; i++) {        /* the motif: its notes, near each other */
            motif[i] = (int8_t)at;
            at = g_clamp(at + STEP[g_r(8)], -3, 7);
        }
        l->steps = 16;
        l->div = 1;
        for (i = 0; i < 16; i++) {
            int k = i % m, last = i >= 16 - m;
            if (cell >> (k % 4) & 1u)
                l->trig |= (uint16_t)(1u << i);
            l->note[i] = motif[k];
            if (last && g_p(0.6f))       /* the last time round: up a step, or home */
                l->note[i] = (int8_t)(k == m - 1 ? 0 : motif[k] + 1);
        }
        l->acc = (uint16_t)(l->trig & (m == 4 ? 0x1111u : 0x9249u));
        l->len = (uint8_t)g_in(6, 11);
        l->root = (uint8_t)(g_p(0.5f) ? 72 : 60);
        break;
    }
    case MK_PHRASE: {
        int at = g_p(0.5f) ? 0 : 2;
        l->steps = 16;
        l->div = 2;                      /* two bars of 8ths */
        for (i = 0; i < 8; i++) {        /* the question */
            if (i == 0 || g_p(0.6f))
                l->trig |= (uint16_t)(1u << i);
            l->note[i] = (int8_t)at;
            at = g_clamp(at + STEP[g_r(8)], -2, 7);
        }
        if (l->note[7] == 0 || l->note[7] == 6)
            l->note[7] = (int8_t)(g_p(0.5f) ? 4 : 1);   /* it asks: it ends away from home */
        l->trig |= 1u << 6;
        for (i = 8; i < 16; i++) {       /* the answer: the question's start, then home */
            l->note[i] = i < 12 ? l->note[i - 8] : l->note[i - 1];
            if (l->trig >> (i - 8) & 1u)
                l->trig |= (uint16_t)(1u << i);
            if (i >= 12)
                l->note[i] = (int8_t)g_clamp(l->note[i] + (l->note[i] > 0 ? -1 : 1), -2, 7);
        }
        l->note[15] = l->note[14] = 0;
        l->trig |= 1u << 14;
        l->trig &= (uint16_t)~(1u << 15);    /* the root held to the end */
        l->acc = (uint16_t)(l->trig & 0x0101u);
        l->len = (uint8_t)g_in(10, 18);
        l->slide = (uint16_t)(g_p(0.3f) ? 1u << g_r(14) : 0u) & l->trig;
        break;
    }
    case MK_MARKOV: {                    /* a Markov chain: it hears a little phrase (which degree follows which, counted),
                                          * then improvises by walking those counts */
        uint8_t cnt[10][10];
        int8_t heard[12];
        int at = g_p(0.5f) ? 0 : 2, cur, k;
        __builtin_memset(cnt, 0, sizeof cnt);
        for (i = 0; i < 12; i++) {
            heard[i] = (int8_t)at;
            at = g_clamp(at + STEP[g_r(8)], -2, 7);
        }
        heard[11] = 0;
        for (i = 0; i < 12; i++)         /* (round: the last leads back to the first) */
            cnt[heard[i] + 2][heard[(i + 1) % 12] + 2]++;
        l->steps = 16;
        l->div = (uint8_t)(g_p(0.6f) ? 2 : 1);
        l->trig = (uint16_t)(euclid(g_in(5, 10), 16, 0) | 1u);
        cur = 2;                         /* home */
        for (i = 0; i < 16; i++) {
            int tot = 0, r;
            l->note[i] = (int8_t)(cur - 2);
            for (k = 0; k < 10; k++)
                tot += cnt[cur][k];
            if (!tot) {
                cur = 2;
                continue;
            }
            r = g_r(tot);
            for (k = 0; k < 10 && r >= cnt[cur][k]; k++)
                r -= cnt[cur][k];
            cur = k < 10 ? k : 2;
        }
        if (g_p(0.6f))                   /* it ends at home */
            for (i = 15; i > 0; i--)
                if (l->trig >> i & 1u) {
                    l->note[i] = 0;
                    break;
                }
        l->acc = (uint16_t)(l->trig & 0x1111u);
        l->len = (uint8_t)g_in(6, 14);
        l->root = (uint8_t)(g_p(0.5f) ? 72 : 60);
        break;
    }
    default: {
        static const int8_t ARP[5][6] = {{0, 2, 4, 7, 4, 2}, {7, 4, 2, 0, 2, 4}, {0, 4, 2, 7, 2, 4},
                                         {0, 2, 4, 2, 7, 4}, {0, 4, 7, 9, 7, 4}};
        const int8_t *a = ARP[g_r(5)];
        int n = g_p(0.5f) ? 4 : 6;
        l->steps = (uint8_t)(n == 4 ? 16 : 12);
        l->div = (uint8_t)(g_p(0.7f) ? 1 : 2);
        for (i = 0; i < l->steps; i++) {
            l->note[i] = a[i % n];
            if (i == 0 || g_p(0.9f))
                l->trig |= (uint16_t)(1u << i);
        }
        if (g_p(0.4f))                   /* the second time round an octave up */
            for (i = l->steps / 2; i < l->steps; i++)
                l->up |= (uint16_t)(1u << i);
        l->acc = (uint16_t)(l->trig & (n == 4 ? 0x1111u : 0x041u));
        l->len = (uint8_t)g_in(5, 10);
        l->root = (uint8_t)(g_p(0.6f) ? 60 : 48);
        break;
    }
    }
    l->trig |= 1u;
    l->note[0] = (int8_t)(kind == MK_ARP ? l->note[0] : l->note[0] == 6 ? 0 : l->note[0]);
}

/* a recipe's life: more or fewer steps that fire, notes nearer or farther */
/* ------------------------------------------------------------- patterns --- */
/* PATTERNS, Pbind's way (SuperCollider): a life whose notes come from a Pseq of little patterns (a number, Prand,
 * Pxrand, Pseries, Pbrown, Pshuf), its rhythm from Pwrand over lengths, its accents from a Pseq; and each time round
 * (app.c run_step) pat_pass draws its random part anew from the kept life: Pxrand swaps notes, Pshuf reorders them,
 * Pbrown walks them, Pwrand moves the rhythm, Pseries climbs a step a time round. */
enum { PV_XRAND, PV_SHUF, PV_BROWN, PV_WRAND, PV_SERIES, NPV };
enum { PI_NUM, PI_RAND, PI_XRAND, PI_SERIES, PI_BROWN, PI_SHUF, NPI };
typedef struct { uint8_t kind, n, at; int8_t v[4], last, cur; } pitem_t;
static int pat_next(pitem_t *it, int ni, int *ci)
{
    pitem_t *p = &it[*ci];
    int v, len = p->kind == PI_SERIES || p->kind == PI_BROWN || p->kind == PI_SHUF ? p->n : 1;
    switch (p->kind) {
    case PI_RAND: v = p->v[g_r(p->n)]; break;
    case PI_XRAND:
        v = p->v[g_r(p->n)];
        if (v == p->last)
            v = p->v[(g_r(p->n - 1) + 1 + (int)(v == p->v[0] ? 0 : 1)) % p->n];
        break;
    case PI_SERIES: v = p->v[0] + p->v[1] * p->at; break;
    case PI_BROWN:
        if (!p->at)
            p->cur = p->v[0];
        else
            p->cur = (int8_t)g_clamp(p->cur + g_in(-p->v[2], p->v[2]), p->v[0] - 3, p->v[0] + 4);
        v = p->cur;
        break;
    case PI_SHUF:
        if (!p->at) {                    /* a new order each time through */
            int a = g_r(p->n), c = g_r(p->n);
            int8_t t = p->v[a];
            p->v[a] = p->v[c];
            p->v[c] = t;
        }
        v = p->v[p->at % 4];
        break;
    default: v = p->v[0]; break;
    }
    p->last = (int8_t)v;
    if (++p->at >= len) {
        p->at = 0;
        *ci = (*ci + 1) % ni;
    }
    return g_clamp(v, -7, 14);
}
static void pat_life(life_t *l, int low)
{
    static const uint8_t DW[3][4] = {{9, 4, 1, 2}, {5, 6, 2, 3}, {2, 5, 3, 6}};   /* Pwrand over 1, 2, 3, 4 steps */
    pitem_t it[4];
    int ni = g_in(2, 4), i, k, ci = 0, p, ev = 0, busy = g_r(3), acc = g_in(2, 4), rest = g_in(0, 20);
    int home = g_p(0.5f) ? 0 : g_in(0, 4);
    __builtin_memset(it, 0, sizeof it);
    for (i = 0; i < ni; i++) {           /* the Pseq: each item its own little pattern */
        pitem_t *q = &it[i];
        q->kind = (uint8_t)(i == 0 && g_p(0.5f) ? PI_NUM : g_r(NPI));
        q->n = (uint8_t)g_in(2, 4);
        for (k = 0; k < 4; k++)
            q->v[k] = (int8_t)(home + g_in(-3, 5));
        if (q->kind == PI_SERIES) {
            q->v[0] = (int8_t)(home + g_in(-2, 2));
            q->v[1] = (int8_t)(g_p(0.5f) ? 1 : g_p(0.5f) ? -1 : 2);
        } else if (q->kind == PI_BROWN)
            q->v[2] = (int8_t)g_in(1, 2);
        else if (q->kind == PI_NUM)
            q->v[0] = (int8_t)home;
        q->last = 99;
    }
    __builtin_memset(l, 0, sizeof *l);
    l->steps = (uint8_t)(g_p(0.8f) ? 16 : g_p(0.5f) ? 12 : 14);
    l->div = (uint8_t)(low ? 2 : g_p(0.6f) ? 1 : 2);
    l->prob = 127;
    l->root = (uint8_t)(low ? 48 : g_p(0.5f) ? 60 : 72);
    l->len = (uint8_t)(low ? g_in(20, 48) : g_in(6, 16));
    for (p = 0; p < l->steps;) {         /* the durations: Pwrand; now and then a rest (Rest()) */
        int d = 1 + g_weigh(DW[low ? 2 : busy], 4);
        if (p == 0 || g_r(100) >= rest) {
            l->trig |= (uint16_t)(1u << p);
            l->note[p] = (int8_t)pat_next(it, ni, &ci);
            if (ev % acc == 0)           /* the accents: a Pseq of one loud, then quiet ones */
                l->acc |= (uint16_t)(1u << p);
            if (d >= 3 && g_p(0.3f))
                l->slide |= (uint16_t)(1u << p);
            ev++;
        }
        for (k = 1; k < d && p + k < LIFE_MAX; k++)
            l->note[p + k] = l->note[p];
        p += d;
    }
    l->flags = (uint8_t)(LF_TONAL | LF_PAT | (uint8_t)g_r(NPV) << 2 | (uint8_t)g_in(1, 6) << 5);
}
/* a time round of a pattern: r made from the kept life L, its random part drawn anew (its own dice: this runs with the
 * sound, apart from the dice the buttons roll). pass: how many times round */
static void pat_pass(life_t *r, const life_t *L, uint32_t pass, uint32_t seed)
{
    uint32_t x = (seed ^ pass * 0x9E3779B9u) | 1u;
    int op = L->flags >> 2 & 7u, amt = L->flags >> 5 & 7u, n = L->steps ? L->steps : 16, i, w = 0, last = -1;
    int8_t nt[LIFE_MAX];
    int on[LIFE_MAX], m = 0;
#define PR(k) (x ^= x << 13, x ^= x >> 17, x ^= x << 5, (int)(x % (uint32_t)(k)))
    *r = *L;
    for (i = 0; i < n && i < LIFE_MAX; i++)
        if (L->trig >> i & 1u) {
            on[m] = i;
            nt[m++] = L->note[i];
        }
    if (m < 2)
        return;
    switch (op) {
    case PV_XRAND:                       /* some notes swapped for another of the pattern's */
        for (i = 0; i < m; i++)
            if (PR(8) < amt) {
                int8_t v = nt[PR(m)];
                r->note[on[i]] = v != L->note[on[i]] ? v : nt[(i + 1) % m];
            }
        break;
    case PV_SHUF:                        /* the notes in another order */
        for (i = 0; i < amt; i++) {
            int a = PR(m), b = PR(m);
            int8_t t = r->note[on[a]];
            r->note[on[a]] = r->note[on[b]];
            r->note[on[b]] = t;
        }
        break;
    case PV_BROWN:                       /* a walk under the notes, a degree at a time */
        for (i = 0; i < m; i++) {
            w = g_clamp(w + PR(3) - 1, -amt, amt);
            r->note[on[i]] = (int8_t)g_clamp(L->note[on[i]] + w, -7, 14);
        }
        break;
    case PV_WRAND:                       /* the rhythm moved: notes left out, others in */
        for (i = 1; i < n && i < LIFE_MAX; i++) {
            if ((L->trig >> i & 1u) && PR(14) < amt)
                r->trig &= (uint16_t)~(1u << i);
            else if (!(L->trig >> i & 1u) && PR(18) < amt) {
                r->trig |= (uint16_t)(1u << i);
                r->note[i] = (int8_t)(last >= 0 ? r->note[last] : nt[0]);
            }
            if (r->trig >> i & 1u)
                last = i;
        }
        r->acc &= r->trig;
        r->slide &= r->trig;
        break;
    default: {                           /* Pseries: up a step each time round, back after a few */
        int up = (int)(pass % (uint32_t)(amt + 1));
        for (i = 0; i < LIFE_MAX; i++)
            r->note[i] = (int8_t)g_clamp(L->note[i] + up, -7, 14);
        break;
    }
    }
#undef PR
}

static void rcp_life(life_t *l)
{
    int i, n = l->steps ? l->steps : 16;
    if (!g_rc)
        return;
    for (i = 1; i < n; i++) {
        if (g_rc->busy < 64 && g_p((float)(64 - g_rc->busy) / 64.0f))
            l->trig &= (uint16_t)~(1u << i);
        else if (g_rc->busy > 64 && g_p((float)(g_rc->busy - 64) / 80.0f))
            l->trig |= (uint16_t)(1u << i);
    }
    l->acc &= l->trig;
    l->slide &= l->trig;
    if (g_rc->wander != 64)
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = (int8_t)g_clamp(l->note[i] * g_rc->wander / 64, -24, 24);
}

/* the life that goes with a source (a break cut up, a piano riff, offbeat stabs, a hoover's long notes, a reese, a
 * voice now and then), and the styles' beats */
static void made_life(life_t *l, int role, int made)
{
    int i;
    switch (made) {
    case RS_BREAK:                       /* sixteen slices: in order, then edited: repeats, jumps, stutters */
        l->steps = 16;
        l->div = 1;
        l->trig = 0xFFFFu;
        for (i = 1; i < 16; i++)
            if (g_p(0.12f))
                l->trig &= (uint16_t)~(1u << i);
        for (i = 0; i < LIFE_MAX; i++) {
            l->note[i] = (int8_t)i;
            if (i && g_p(0.22f))
                l->note[i] = l->note[i - 1];          /* the one before, again */
            else if (g_p(0.12f))
                l->note[i] = (int8_t)g_r(16);         /* one from elsewhere */
            else if (i >= 2 && g_p(0.08f))
                l->note[i] = l->note[i - 2];
        }
        l->acc = 0x1111u & l->trig;
        l->root = 48;                    /* a multiple of 16: the note's last four bits are the slice */
        l->flags = 0;
        l->len = 14;
        l->ratchet = (uint8_t)(g_p(0.5f) ? g_in(6, 22) : 0);   /* rolls */
        l->prob = (uint8_t)g_in(112, 127);
        l->slide = l->up = 0;
        return;
    case RS_PIANO: {                     /* a riff: 3-3-2, offbeats, or a run of chords */
        static const uint16_t R[6] = {0x49u, 0x92u, 0xAAu, 0x5Bu, 0x6Du, 0x55u};
        l->steps = 8;
        l->div = 2;
        l->trig = R[g_r(6)];
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = (int8_t)(g_p(0.75f) ? 0 : g_p(0.5f) ? 4 : g_p(0.5f) ? 5 : -2);
        l->flags = LF_TONAL;
        l->acc = (uint16_t)(l->trig & 0x11u);
        l->len = (uint8_t)g_in(6, 12);
        l->ratchet = 0;
        l->root = 60;
        l->slide = l->up = 0;
        return;
    }
    case RS_STAB: {                      /* offbeats, dotted, or a few spread */
        static const uint16_t R[5] = {0x4444u, 0x2492u, 0x0808u, 0x4924u, 0x1212u};
        l->steps = 16;
        l->div = 1;
        l->trig = g_p(0.75f) ? R[g_r(5)] : euclid(g_in(3, 6), 16, g_r(16));
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = (int8_t)(g_p(0.8f) ? 0 : g_p(0.5f) ? 2 : -1);
        l->flags = LF_TONAL;
        l->acc = l->trig & (uint16_t)g_u();
        l->len = (uint8_t)g_in(4, 9);
        l->ratchet = (uint8_t)(g_p(0.3f) ? g_in(5, 20) : 0);
        l->root = 60;
        l->slide = l->up = 0;
        return;
    }
    case RS_HOOVER:                      /* a few long notes, gliding into each other */
    case RS_REESE: {
        static const int8_t DEG[8] = {0, 0, 0, -1, 1, 3, 4, -3};
        l->steps = (uint8_t)(made == RS_REESE ? 16 : 8);
        l->div = (uint8_t)(made == RS_REESE ? 2 : (g_p(0.5f) ? 2 : 4));
        l->trig = (uint16_t)(1u | (g_p(0.6f) ? 1u << (l->steps / 2) : 0u) | (g_p(0.4f) ? 1u << (l->steps * 3 / 4) : 0u) |
                             (g_p(0.3f) ? 1u << g_r(l->steps) : 0u));
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = i ? DEG[g_r(8)] : 0;
        l->slide = (uint16_t)(g_u() & l->trig);
        l->up = made == RS_HOOVER ? (uint16_t)(g_u() & g_u() & l->trig) : 0;
        l->flags = LF_TONAL;
        l->acc = 1;
        l->len = (uint8_t)g_in(40, 64);
        l->ratchet = 0;
        l->root = (uint8_t)(made == RS_REESE ? 36 : 48);
        return;
    }
    case RS_VOX:                         /* a word now and then: on a beat, an offbeat, or stuttered */
        l->steps = 16;
        l->div = (uint8_t)(g_p(0.6f) ? 2 : 1);
        l->trig = (uint16_t)(1u << (g_p(0.5f) ? 0 : 4) | (g_p(0.5f) ? 1u << (8 + 4 * g_r(2)) : 0u) |
                             (g_p(0.25f) ? 1u << g_r(16) : 0u));
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = (int8_t)(g_p(0.7f) ? 0 : g_p(0.5f) ? 4 : 2);
        l->flags = LF_TONAL;
        l->len = (uint8_t)g_in(10, 30);
        l->ratchet = (uint8_t)(g_p(0.35f) ? g_in(15, 45) : 0);
        l->root = 60;
        l->slide = l->up = 0;
        return;
    default: break;
    }
    /* the styles' beats: four on the floor; the hats between */
    if (role == R_BEAT && (g_style == ST_TECHNO || g_style == ST_HAPPY || (g_style == ST_RAVE && g_p(0.5f)))) {
        l->steps = 16;
        l->div = 1;
        l->trig = 0x1111u | (g_p(0.3f) ? (uint16_t)(1u << (3 + 4 * g_r(4))) : 0u);
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = 0;
        l->acc = 0x1111u;
        l->ratchet = 0;
        l->prob = 127;
    } else if (role == R_GLITCH && g_style == ST_TECHNO && made == RS_NOISE) {
        l->steps = 16;
        l->div = 1;
        l->trig = 0x4444u | (uint16_t)(g_u() & g_u() & 0xFFFFu);
        l->acc = 0x4444u;
        for (i = 0; i < LIFE_MAX; i++)
            l->note[i] = 0;
    }
}

/* DUNGEON, 80S, 90S: their eras' figures, after the source's own life (a break keeps its sixteen, a piano its riff) */
static int era_base(int role, uint32_t seed)   /* DUNGEON: a pad (DRONE's manner) or a slow tune (LEAD's) */
{
    return role == R_DUNGEON || role == R_STOCH ? ((seed >> 9) & 1u ? R_DRONE : R_LEAD) : role_base(role);
}
static void era_life(life_t *l, int role, int base, int made)
{
    int i, kind = g_r(4);
    if (made == RS_BREAK || (role == R_90S && made == RS_PIANO))
        return;
    switch (role) {
    case R_DUNGEON:
        if (base == R_DRONE) {           /* a pad: a chord a bar, held, the root or its fifth */
            __builtin_memset(l, 0, sizeof *l);
            l->flags = LF_TONAL;
            l->steps = 4;
            l->div = 16;
            l->trig = g_p(0.5f) ? 0x5u : 0xFu;
            for (i = 0; i < 4; i++)
                l->note[i] = (int8_t)(g_p(0.75f) ? 0 : g_p(0.5f) ? 4 : -3);
            l->len = 64;
            l->prob = 127;
            l->root = (uint8_t)(g_p(0.5f) ? 48 : 60);
            return;
        }
        melody_life(l);                  /* a tune, slowed: long notes, room between them */
        l->div = (uint8_t)(l->div * 2 > 4 ? 4 : l->div * 2);
        l->len = (uint8_t)g_clamp(l->len * 3 / 2 + 8, 8, 64);
        l->prob = (uint8_t)g_in(100, 120);
        l->up = 0;
        return;
    case R_80S:
        if (made == RS_DROP)
            kind = 2;
        if (kind == 0) {                 /* italo: sixteenths, the root and its octave in turn */
            __builtin_memset(l, 0, sizeof *l);
            l->flags = LF_TONAL;
            l->steps = 16;
            l->div = 1;
            l->trig = g_p(0.7f) ? 0xFFFFu : 0xEEEEu;
            l->up = 0xAAAAu;
            l->acc = 0x1111u;
            l->len = (uint8_t)g_in(6, 10);
            l->prob = 127;
            l->root = (uint8_t)(g_p(0.5f) ? 36 : 48);
        } else if (kind == 2) {          /* electro: syncopated, the root and its fifth, the octave now and then */
            __builtin_memset(l, 0, sizeof *l);
            l->flags = LF_TONAL;
            l->steps = 16;
            l->div = 1;
            l->trig = euclid(g_in(5, 7), 16, g_r(4));
            for (i = 0; i < 16; i++)
                l->note[i] = (int8_t)(g_p(0.7f) ? 0 : 4);
            l->up = (uint16_t)(g_u() & 0x2222u);
            l->acc = (uint16_t)(l->trig & 0x1111u);
            l->len = (uint8_t)g_in(3, 8);
            l->prob = 127;
            l->root = (uint8_t)(g_p(0.6f) ? 36 : 48);
        } else                           /* synthpop: a hook, a phrase or an arpeggio */
            melody_life(l);
        return;
    case R_90S:
        if (made == RS_REESE) {          /* a sub under it all: long notes, gliding */
            __builtin_memset(l, 0, sizeof *l);
            l->flags = LF_TONAL;
            l->steps = 8;
            l->div = 2;
            l->trig = g_p(0.5f) ? 0x11u : 0x91u;
            for (i = 0; i < 8; i++)
                l->note[i] = (int8_t)(g_p(0.7f) ? 0 : -1);
            l->slide = 0x80u;
            l->len = (uint8_t)g_in(40, 64);
            l->prob = 127;
            l->root = 36;
            return;
        }
        __builtin_memset(l, 0, sizeof *l);
        l->flags = LF_TONAL;
        l->steps = 16;
        l->div = 1;
        l->prob = 127;
        switch (kind) {
        case 0:                          /* eurodance: the bass on the offbeats */
            l->trig = 0x4444u;
            l->len = (uint8_t)g_in(6, 10);
            l->root = 36;
            break;
        case 1:                          /* trance: rolling, all but the beat */
            l->trig = 0xEEEEu;
            l->acc = 0x4444u;
            l->len = (uint8_t)g_in(5, 9);
            l->root = 36;
            break;
        case 2:                          /* stabs: three, three and two, the chord's notes */
            l->trig = g_p(0.5f) ? 0x4925u : 0x2492u;
            for (i = 0; i < 16; i++)
                l->note[i] = (int8_t)(g_p(0.6f) ? 0 : g_p(0.5f) ? 2 : 4);
            l->acc = (uint16_t)(l->trig & 0x0101u);
            l->len = (uint8_t)g_in(8, 14);
            l->root = 60;
            break;
        default:                         /* trip-hop: slow, a few notes, room */
            l->steps = 8;
            l->div = 2;
            l->trig = (uint16_t)(0x11u | (g_u() & 0x44u));
            for (i = 0; i < 8; i++)
                l->note[i] = (int8_t)(g_p(0.6f) ? 0 : g_in(-2, 4));
            l->len = (uint8_t)g_in(20, 40);
            l->root = 48;
            break;
        }
        return;
    default: return;
    }
}

/* NATURE: ten kinds, each its own small circuit (original ones, after how such sounds are made from scratch):
 *   BIRD     a trill: a metro restrikes a quick fall of pitch, high over the note
 *   CRICKET  a high tone chopped by the wings, in chirps
 *   FROG     a low buzz rattled, through a mouth whose vowel moves as the croak dies
 *   RAIN     a hiss of drops, and big drops ringing on leaves
 *   RIVER    noise through a narrow band that jumps about: water over stones
 *   BUBBLES  drops whose pitch rises as they die
 *   WIND     noise through a singing filter that the air moves
 *   THUNDER  deep rumble and crackle, a long fall
 *   WHALE    a moan that rises and falls through a slow mouth
 *   HOWL     a saw rising into a vowel, gliding */
enum { NA_BIRD, NA_CRICKET, NA_FROG, NA_RAIN, NA_RIVER, NA_BUBBLE, NA_WIND, NA_THUNDER, NA_WHALE, NA_HOWL, NNA };
static const char *const NATURE_NAME[NNA] = {"BIRD", "CRICKET", "FROG", "RAIN", "RIVER", "BUBBLES", "WIND", "THUNDER",
                                             "WHALE", "HOWL"};
static uint8_t g_nat;                    /* the last NATURE built: which kind */
static void role_nature(gb_t *b)
{
    patch_t *p = b->p;
    int x = 0, k = g_r(NNA), m, a, c, d;
    mod_t *md;
    g_cur = b;
    g_nat = (uint8_t)k;
    switch (k) {
    case NA_BIRD:
        a = g_add(b, NT_METRO, 0, hzv(4.0f + g_f() * 14.0f), 0, g_in(20, 60), 0, 0);
        d = g_add(b, NT_DECAY, a, 64, 0, msv(0.015f + g_f() * 0.07f), 0, 0);
        c = g_add(b, NT_PITCH, d, 64, SRC_NOTE, rv(3.0f + g_f() * 9.0f), 0, octv(0.3f + g_f() * 1.2f));
        x = g_add(b, NT_SINE, g_or(c, SRC_NOTE), 64, 0, 0, 0, g_in(0, 30));
        x = g_or(g_add(b, NT_MUL, x, 64, d, 96, 0, 0), x);
        amp(p, AM_ADSR, 0, 60, 127, g_in(20, 45));
        break;
    case NA_CRICKET:
        c = g_add(b, NT_SINE, SRC_NOTE, rv(8.0f + g_f() * 7.0f), 0, 0, 0, g_in(0, 40));
        a = g_add(b, NT_METRO, 0, hzv(25.0f + g_f() * 30.0f), 0, g_in(30, 60), 0, 0);   /* the wings */
        a = g_or(g_add(b, NT_SLEW, a, 64, 0, msv(0.002f), 0, msv(0.004f)), a);          /* (soft edges: no clicks) */
        m = g_add(b, NT_METRO, 0, hzv(1.5f + g_f() * 4.0f), 0, g_in(25, 60), 0, 0);      /* the chirps */
        m = g_or(g_add(b, NT_SLEW, m, 64, 0, msv(0.008f), 0, msv(0.015f)), m);
        x = g_add(b, NT_MUL, c, 64, a, 96, 0, 0);
        x = g_or(g_add(b, NT_MUL, x, 64, m, 96, 0, 0), x);
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(5000.0f + g_f() * 4000.0f), 0, 0), x);
        amp(p, AM_ADSR, 10, 60, 127, 40);
        break;
    case NA_FROG:
        c = g_add(b, NT_PULSE, SRC_NOTE, rv(0.5f), 0, g_in(15, 40), 0, 0);
        a = g_add(b, NT_METRO, 0, hzv(10.0f + g_f() * 25.0f), 0, g_in(30, 70), 0, 0);   /* the rattle */
        x = g_add(b, NT_MUL, c, 64, a, 96, 0, 0);
        d = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.12f + g_f() * 0.3f), 0, 0);
        x = g_or(g_add(b, NT_VOWEL, x, 64, d, g_in(40, 90), 0, g_in(30, 60)), x);
        amp(p, AM_PERC, 0, g_in(55, 80), 0, 20);
        break;
    case NA_RAIN:
        a = g_add(b, NT_DUST, 0, hzv(400.0f + g_f() * 3000.0f), 0, 0, 0, 0);
        x = g_add(b, NT_HIP, a, 64, 0, hzv(1500.0f + g_f() * 4000.0f), 0, 0);
        m = g_add(b, NT_DUST, 0, hzv(3.0f + g_f() * 12.0f), 0, 0, 0, 0);    /* the big drops on the leaves */
        c = g_add(b, NT_CPOLE, m, 127, 0, hzv(600.0f + g_f() * 2500.0f), 0, g_in(90, 120));
        x = g_or(g_add(b, NT_MIX, x, 64, c, 64, 0, g_in(30, 70)), x);
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(4000.0f + g_f() * 4000.0f), 0, 0), x);
        amp(p, AM_ADSR, 80, 90, 127, 100);
        break;
    case NA_RIVER:
        a = g_add(b, NT_NOISE, 0, g_in(60, 127), 0, 0, 0, 0);
        m = g_add(b, NT_METRO, 0, hzv(12.0f + g_f() * 25.0f), 0, 30, 0, 0);
        c = g_add(b, NT_RANDOM, m, 64, 0, 127, 0, 0);
        c = g_or(g_add(b, NT_SLEW, c, 64, 0, msv(0.01f), 0, msv(0.02f)), c);
        d = g_add(b, NT_PITCH, c, 64, 0, hzv(300.0f + g_f() * 500.0f), 0, octv(1.5f + g_f()));
        x = g_add(b, NT_BP, a, 64, d, 64, 0, g_in(90, 120));
        amp(p, AM_ADSR, 80, 90, 127, 100);
        break;
    case NA_BUBBLE:
        m = g_add(b, NT_DUST, 0, hzv(8.0f + g_f() * 20.0f), 0, 0, 0, 0);
        d = g_add(b, NT_DECAY, m, 64, 0, msv(0.02f + g_f() * 0.05f), 0, 0);
        c = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.03f + g_f() * 0.06f), 0, 0);   /* a bubble on each note too */
        d = g_or(g_add(b, NT_MAX, d, 64, c, 96, 0, 0), d);
        a = g_add(b, NT_MUL, d, 64, 0, 0, 0, 0);   /* upside down: the pitch rises as it dies */
        c = g_add(b, NT_PITCH, g_or(a, d), 64, SRC_NOTE, rv(1.0f + g_f() * 3.0f), 0, octv(0.8f + g_f() * 1.2f));
        x = g_add(b, NT_SINE, g_or(c, SRC_NOTE), 64, 0, 0, 0, 0);
        x = g_or(g_add(b, NT_MUL, x, 64, d, 96, 0, 0), x);
        amp(p, AM_ADSR, 20, 80, 127, 70);
        break;
    case NA_WIND:
        a = g_add(b, NT_NOISE, 0, g_in(80, 127), 0, 0, 0, 0);
        m = g_mod(b, 0);
        c = g_add(b, NT_PITCH, m, 64, 0, hzv(250.0f + g_f() * 700.0f), 0, octv(1.0f + g_f() * 2.0f));
        x = g_add(b, NT_VCF, a, 64, c, 64, 0, g_in(70, 115));
        amp(p, AM_ADSR, 90, 90, 127, 105);
        break;
    case NA_THUNDER:
        a = g_add(b, NT_NOISE, 0, 127, 0, 0, 0, 0);
        m = g_add(b, NT_DUST, 0, hzv(4.0f + g_f() * 10.0f), 0, 0, 0, 0);    /* the crackle */
        x = g_or(g_add(b, NT_ADD, a, 64, m, g_in(60, 120), 0, 0), a);
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(70.0f + g_f() * 200.0f), 0, 0), x);
        d = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(1.2f + g_f() * 2.5f), 0, 0);
        x = g_or(g_add(b, NT_MUL, x, 64, d, 96, 0, 0), x);
        amp(p, AM_PERC, 0, 120, 0, 100);
        break;
    case NA_WHALE:
        m = g_add(b, NT_VLINE, SRC_GATE, 64, 0, msv(0.6f + g_f() * 1.5f), 0, g_in(40, 100));
        c = g_add(b, NT_PITCH, g_or(m, SRC_LFO1), 64, SRC_NOTE, rv(0.5f + g_f()), 0, octv(0.3f + g_f() * 0.8f));
        a = g_add(b, NT_SINE, g_or(c, SRC_NOTE), 64, 0, 0, 0, g_in(20, 70));
        d = g_mod(b, 0);
        x = g_or(g_add(b, NT_VOWEL, a, 64, d, d ? g_in(50, 90) : g_in(60, 120), 0, g_in(30, 60)), a);
        amp(p, AM_ADSR, g_in(70, 95), 90, 120, g_in(85, 105));
        p->mono = 127;
        p->glide = (uint8_t)g_in(60, 100);
        break;
    default:                             /* HOWL */
        m = g_add(b, NT_VLINE, SRC_GATE, 64, 0, msv(0.4f + g_f() * 0.8f), 0, g_in(20, 60));
        c = g_add(b, NT_PITCH, m, 64, SRC_NOTE, rv(1.0f), 0, octv(0.4f + g_f() * 0.6f));
        a = g_add(b, NT_SAW, g_or(c, SRC_NOTE), 64, 0, g_in(40, 100), 0, 0);
        x = g_or(g_add(b, NT_VOWEL, a, 64, m, g_in(30, 60), 0, g_in(40, 70)), a);
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(1500.0f + g_f() * 2000.0f), 0, 0), x);
        amp(p, AM_ADSR, g_in(40, 70), 90, 110, g_in(70, 95));
        p->mono = 127;
        p->glide = (uint8_t)g_in(40, 80);
        break;
    }
    if (!rcp_fx(p))
        fx(p, FX_ECHO);
    if (k == NA_RAIN || k == NA_RIVER || k == NA_WIND) {   /* gusts: the bed swells and falls */
        p->lfo[0].shape = LS_DRUNK;
        p->lfo[0].rate = (uint8_t)g_in(5, 30);
        if ((md = g_free_mod(p)) != 0) {
            md->src = MS_LFO1;
            md->dest = MD_LEVEL;
            md->amt = (int8_t)-g_in(15, 35);
        }
    }
    p->level = 96;
    g_add(b, NT_OUT, x, 64, 0, 64, 0, 90);
}
/* how each lives: calls and waits, chirping on, beds held for bars, a thunder now and then, slow songs */
static void nature_life(life_t *l, int kind)
{
    int i;
    __builtin_memset(l, 0, sizeof *l);
    l->rsv = (uint8_t)(kind + 1);        /* (the kind, kept for a new life later: sound_life) */
    l->root = 60;
    l->prob = 127;
    l->flags = LF_TONAL;
    switch (kind) {
    case NA_BIRD:                        /* calls of one to three notes, then a wait */
        l->steps = 16;
        l->div = 1;
        l->prob = (uint8_t)g_in(95, 120);
        for (i = g_r(3); i < 16;) {
            int n = g_in(1, 3), at = g_r(6);
            while (n-- > 0 && i < 16) {
                l->trig |= (uint16_t)(1u << i);
                l->note[i] = (int8_t)g_clamp(at + g_in(-1, 1), 0, 7);
                i++;
            }
            i += g_in(2, 6);
        }
        l->len = (uint8_t)g_in(3, 8);
        break;
    case NA_FROG:                        /* a croak on and off */
        l->steps = 16;
        l->div = 1;
        l->trig = euclid(g_in(3, 6), 16, g_r(16));
        for (i = 0; i < 16; i++)
            l->note[i] = (int8_t)(g_p(0.7f) ? 0 : -2);
        l->prob = (uint8_t)g_in(95, 115);
        l->len = 8;
        l->root = 48;
        break;
    case NA_BUBBLE:                      /* bubbles here and there */
        l->steps = 8;
        l->div = 2;
        l->trig = (uint16_t)(g_u() | 1u);
        for (i = 0; i < 8; i++)
            l->note[i] = (int8_t)g_r(8);
        l->len = 10;
        break;
    case NA_THUNDER:                     /* a bar now and then */
        l->steps = 8;
        l->div = 16;
        l->trig = (uint16_t)(1u | (g_p(0.5f) ? 1u << g_in(3, 6) : 0u));
        l->len = 64;
        l->root = 36;
        l->flags = 0;
        break;
    case NA_WHALE:                       /* a slow song: two or three long calls */
        l->steps = 8;
        l->div = 4;
        l->trig = g_p(0.5f) ? 0x11u : 0x15u;
        for (i = 0; i < 8; i++)
            l->note[i] = (int8_t)(g_p(0.5f) ? 0 : g_in(-2, 4));
        l->len = 64;
        l->root = 48;
        break;
    case NA_HOWL:                        /* a howl, an answer */
        l->steps = 4;
        l->div = 16;
        l->trig = g_p(0.5f) ? 0x1u : 0x5u;
        l->note[0] = 0;
        l->note[2] = (int8_t)(g_p(0.5f) ? 4 : 2);
        l->len = 48;
        break;
    default:                             /* CRICKET, RAIN, RIVER, WIND: held, struck again every few bars */
        l->steps = 4;
        l->div = 16;
        l->trig = 1u;
        l->len = 64;
        l->flags = 0;
        break;
    }
}

/* INSTRUMENTS: real instruments, each its own small circuit (original ones, after how each makes its sound):
 *   GUITAR      a plucked string (a delay line) through a wooden body's resonance
 *   ELEC GUITAR a bright string driven into a valve's soft clip, through a cabinet's low pass
 *   BASS        a dark, round string an octave or two down
 *   SAX         a reed on a bore, pushed into a soft clip, a honk of a formant
 *   FLUTE       a near-sine with a breath of noise tuned to the note, a chiff at the start
 *   CLARINET    the reed on its closed tube as it is: the odd harmonics, woody
 *   TRUMPET     a saw whose filter opens as the lips blow harder, the note scooped up into
 *   VIOLIN      a bowed saw, slow in, vibrato coming late, through the body's formants
 *   CELLO       the same, lower and darker
 *   PIANO       struck partials, the high ones dying first, a hammer
 *   MARIMBA     a mallet on a wooden bar (or a metal one, VIBES, with its tremolo)
 *   HARP        a bright string left to ring
 *   ORGAN       drawbars, held, a slow swell */
enum { IN_GUITAR, IN_EGUITAR, IN_BASS, IN_SAX, IN_FLUTE, IN_CLAR, IN_TRUMPET, IN_VIOLIN, IN_CELLO, IN_PIANO, IN_MARIMBA,
       IN_HARP, IN_ORGAN, NIN };
static const char *const INSTR_NAME[NIN] = {"GUITAR", "ELEC GUITAR", "BASS", "SAX", "FLUTE", "CLARINET", "TRUMPET",
                                            "VIOLIN", "CELLO", "PIANO", "MARIMBA", "HARP", "ORGAN"};
static uint8_t g_inst;                   /* the last INSTRUMENTS built: which one */
static int g_force_inst = -1;            /* (the tests) the one every roll builds, -1 any */
/* the note with a vibrato from LFO1 (set here: about 5 Hz, fading in after the note starts): a frequency source */
static int i_vib(gb_t *b, int depth, int late)
{
    patch_t *p = b->p;
    p->lfo[0].shape = LS_SINE;
    p->lfo[0].rate = (uint8_t)g_in(88, 96);
    p->lfo[0].fade = (uint8_t)late;
    return g_or(g_add(b, NT_PITCH, SRC_LFO1, depth, SRC_NOTE, 64, 0, 2), SRC_NOTE);
}
static void role_instr(gb_t *b)
{
    patch_t *p = b->p;
    int x = 0, k = g_r(NIN), f, a, c, d;
    if (g_force_inst >= 0)
        k = g_force_inst % NIN;
    mod_t *md;
    g_cur = b;
    g_inst = (uint8_t)k;
    switch (k) {
    case IN_GUITAR:
        a = g_add(b, NT_PLUCK, SRC_NOTE, 64, SRC_GATE, 64, 0, g_in(45, 75));
        c = g_add(b, NT_BP, a, 64, 0, hzv(100.0f + g_f() * 120.0f), 0, g_in(30, 60));   /* the body */
        x = g_or(g_add(b, NT_ADD, a, 64, c, g_in(76, 90), 0, 0), a);
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(4500.0f + g_f() * 3000.0f), 0, 0), x);
        amp(p, AM_PERC, 0, g_in(100, 112), g_in(20, 60), 0);   /* (struck once: it rings on after the key) */
        break;
    case IN_EGUITAR:
        a = g_add(b, NT_PLUCK, SRC_NOTE, 64, SRC_GATE, 64, 0, g_in(70, 105));
        x = g_or(g_add(b, NT_TANH, a, g_in(64, 90), 0, g_in(40, 110), 0, 0), a);        /* the valve */
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(2200.0f + g_f() * 2500.0f), 0, 0), x);  /* the cabinet */
        amp(p, AM_PERC, 0, g_in(98, 110), g_in(10, 40), 0);
        break;
    case IN_BASS:
        a = g_add(b, NT_PLUCK, SRC_NOTE, 64, SRC_GATE, 64, 0, g_in(20, 50));
        x = g_or(g_add(b, NT_VCF, a, 64, 0, hzv(600.0f + g_f() * 700.0f), 0, 0), a);     /* (12 dB: no fizz) */
        c = g_add(b, NT_SINE, SRC_NOTE, 64, 0, 0, 0, 0);                                  /* the round body under it */
        c = g_or(g_add(b, NT_MUL, c, 64, SRC_ENV1, 96, 0, 0), c);
        x = g_or(g_add(b, NT_ADD, x, 64, c, g_in(70, 78), 0, 0), x);
        x = g_or(g_add(b, NT_TANH, x, 64, 0, g_in(10, 50), 0, 0), x);
        amp(p, AM_PERC, 0, g_in(95, 105), g_in(20, 50), 0);
        break;
    case IN_SAX:
        f = i_vib(b, g_in(10, 14), g_in(35, 60));
        a = g_add(b, NT_BLOW, f, 64, SRC_ENV1, g_in(62, 70), 0, g_in(35, 60));
        a = g_or(g_add(b, NT_TANH, a, 64, 0, g_in(30, 60), 0, 0), a);                  /* the brass of its bell */
        c = g_add(b, NT_VOWEL, a, 64, 0, g_in(10, 45), 0, 64);                           /* the honk */
        x = g_or(g_add(b, NT_MIX, a, 64, c, 64, 0, g_in(45, 75)), a);
        x = g_or(g_add(b, NT_HIP, x, 64, 0, hzv(120.0f), 0, 0), x);
        amp(p, AM_ADSR, g_in(10, 22), 70, 120, g_in(25, 40));
        break;
    case IN_FLUTE:
        f = i_vib(b, g_in(9, 13), g_in(30, 55));
        a = g_add(b, NT_SINE, f, 64, 0, 0, 0, g_in(4, 18));
        c = g_add(b, NT_NOISE, 0, g_in(90, 120), 0, 0, 0, 0);                            /* the breath, on the note */
        c = g_or(g_add(b, NT_BP, c, 64, f, 64, 0, g_in(70, 100)), c);
        d = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.03f + g_f() * 0.04f), 0, 0);      /* the chiff */
        d = g_or(g_add(b, NT_ADD, d, 64, 0, g_in(72, 80), 0, 0), d);
        c = g_or(g_add(b, NT_MUL, c, 64, d, 96, 0, 0), c);
        x = g_or(g_add(b, NT_ADD, a, 64, c, g_in(74, 84), 0, 0), a);
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(5000.0f + g_f() * 3000.0f), 0, 0), x);
        amp(p, AM_ADSR, g_in(16, 30), 70, 120, g_in(25, 40));
        break;
    case IN_CLAR:
        f = i_vib(b, g_in(6, 9), g_in(45, 70));
        a = g_add(b, NT_BLOW, f, 64, SRC_ENV1, g_in(60, 68), 0, g_in(20, 60));
        x = g_or(g_add(b, NT_LOP, a, 64, 0, hzv(3000.0f + g_f() * 2500.0f), 0, 0), a);
        amp(p, AM_ADSR, g_in(10, 20), 70, 120, g_in(25, 40));
        break;
    case IN_TRUMPET:
        d = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.04f + g_f() * 0.05f), 0, 0);      /* the scoop up into the note */
        c = g_add(b, NT_ADD, SRC_LFO1, g_in(8, 12), d, g_in(44, 52), 0, 0);
        p->lfo[0].shape = LS_SINE;
        p->lfo[0].rate = (uint8_t)g_in(88, 96);
        p->lfo[0].fade = (uint8_t)g_in(40, 60);
        f = g_or(g_add(b, NT_PITCH, c, 64, SRC_NOTE, 64, 0, 2), SRC_NOTE);
        a = g_add(b, NT_SAW, f, 64, 0, 0, 0, 0);
        c = g_add(b, NT_PITCH, SRC_ENV1, 64, f, rv(1.2f + g_f() * 0.8f), 0, octv(2.2f + g_f() * 1.2f));   /* the lips */
        x = g_or(g_add(b, NT_VCF, a, 64, g_or(c, f), 64, 0, g_in(15, 40)), a);
        x = g_or(g_add(b, NT_TANH, x, 64, 0, g_in(20, 60), 0, 0), x);
        amp(p, AM_ADSR, g_in(6, 14), 75, 115, g_in(25, 40));
        break;
    case IN_VIOLIN:
    case IN_CELLO:
        f = i_vib(b, g_in(12, 17), g_in(45, 70));
        a = g_add(b, NT_SAW, f, 64, 0, g_in(0, 12), 0, 0);
        c = g_add(b, NT_VOWEL, a, 64, 0, k == IN_VIOLIN ? g_in(20, 50) : g_in(60, 100), 0, k == IN_VIOLIN ? g_in(66, 80) : g_in(48, 60));
        x = g_or(g_add(b, NT_MIX, a, 64, c, 64, 0, g_in(55, 85)), a);                    /* the body */
        x = g_or(g_add(b, NT_LOP, x, 64, 0, hzv(k == IN_VIOLIN ? 5000.0f + g_f() * 3000.0f : 2200.0f + g_f() * 1500.0f), 0, 0), x);
        x = g_or(g_add(b, NT_HIP, x, 64, 0, hzv(k == IN_VIOLIN ? 180.0f : 60.0f), 0, 0), x);
        amp(p, AM_ADSR, g_in(30, 55), 80, 120, g_in(40, 60));
        break;
    case IN_PIANO:
        a = g_add(b, NT_PIANO, SRC_NOTE, 64, SRC_GATE, 64, 0, 8);
        x = g_or(g_add(b, NT_LOP, a, 64, 0, hzv(5000.0f + g_f() * 4000.0f), 0, 0), a);
        amp(p, AM_PERC, 0, g_in(108, 118), g_in(10, 40), 0);
        break;
    case IN_MARIMBA:
        d = g_add(b, NT_DECAY, SRC_GATE, 64, 0, msv(0.002f + g_f() * 0.003f), 0, 0);     /* the mallet */
        if (g_p(0.6f)) {                 /* wood */
            x = g_or(g_add(b, NT_MODAL, d, 64, SRC_NOTE, 64, 0, g_in(71, 74)), d);
        } else {                         /* VIBES: a metal bar, and its motor's tremolo */
            x = g_or(g_add(b, NT_MODAL, d, 64, SRC_NOTE, 64, 0, g_in(10, 15)), d);
            p->lfo[1].shape = LS_SINE;
            p->lfo[1].rate = (uint8_t)g_in(78, 90);
            if ((md = g_free_mod(p)) != 0) {
                md->src = MS_LFO2;
                md->dest = MD_LEVEL;
                md->amt = (int8_t)-g_in(15, 30);
            }
        }
        amp(p, AM_PERC, 0, g_in(100, 112), g_in(10, 40), 0);
        break;
    case IN_HARP:
        a = g_add(b, NT_PLUCK, SRC_NOTE, 64, SRC_GATE, 64, 0, g_in(85, 115));
        x = g_or(g_add(b, NT_LOP, a, 64, 0, hzv(5000.0f + g_f() * 3000.0f), 0, 0), a);
        amp(p, AM_PERC, 0, g_in(106, 116), g_in(10, 40), 0);
        break;
    default:                             /* ORGAN */
        a = g_add(b, NT_ORGAN, SRC_NOTE, 64, 0, 8, 0, g_in(0, 127));
        x = g_or(g_add(b, NT_LOP, a, 64, 0, hzv(4000.0f + g_f() * 4000.0f), 0, 0), a);
        amp(p, AM_ADSR, g_in(5, 25), 80, 127, g_in(30, 50));
        p->lfo[1].shape = LS_SINE;       /* a slow swell, as on the pedal */
        p->lfo[1].rate = (uint8_t)g_in(20, 40);
        if ((md = g_free_mod(p)) != 0) {
            md->src = MS_LFO2;
            md->dest = MD_LEVEL;
            md->amt = (int8_t)-g_in(8, 18);
        }
        break;
    }
    if (!rcp_fx(p))
        fx(p, FX_ECHO);
    p->level = 100;
    g_add(b, NT_OUT, x, 64, 0, 64, 0, 90);
}
/* how each plays: a melody in the song's key (MELODY's kinds), in the instrument's own range; the bowed and the blown
 * held long, the bass low */
static void instr_life(life_t *l, int kind)
{
    melody_life(l);
    l->rsv = (uint8_t)(kind + 1);        /* (the kind, kept for a new life later: sound_life) */
    switch (kind) {
    case IN_BASS: l->root = 36; break;
    case IN_CELLO: l->root = 48; break;
    case IN_GUITAR: case IN_EGUITAR: case IN_CLAR: case IN_TRUMPET: case IN_SAX: l->root = 60; break;
    case IN_FLUTE: case IN_VIOLIN: l->root = g_p(0.5f) ? 72 : 60; break;
    default: l->root = 60; break;
    }
    if (kind == IN_SAX || kind == IN_FLUTE || kind == IN_CLAR || kind == IN_TRUMPET || kind == IN_VIOLIN ||
        kind == IN_CELLO || kind == IN_ORGAN)
        l->len = (uint8_t)(l->len < 24 ? 24 : l->len);   /* breathed and bowed: held */
}

/* a new life for a sound, as its source would have it (SONG's wake and evolve) */
static void sound_life(sound_t *s)
{
    int nat = s->life.rsv, base = era_base(s->role, s->seed);
    gen_life(&s->life, base);
    made_life(&s->life, base, s->made ? s->made - 1 : NRS);
    if (s->role == R_MELODY)
        melody_life(&s->life);
    else if (s->role == R_INSTR)
        instr_life(&s->life, nat ? (nat - 1) % NIN : g_r(NIN));
    else if (s->role == R_NATURE)
        nature_life(&s->life, nat ? (nat - 1) % NNA : g_r(NNA));
    else if (s->role >= R_DUNGEON)
        era_life(&s->life, s->role, base, s->made ? s->made - 1 : NRS);
}

/* the boxes held by hand (ENV page) come back into a newly rolled circuit at their places: what the dice put there
 * moves to a free place (its cables and knobs follow), a held box nobody listens to goes into OUT */
static patch_t g_held;
static void lock_merge(sound_t *s, const patch_t *old)
{
    patch_t *p = &s->p;
    int j, f, q, k, out = -1;
    __builtin_memcpy(p->lock, old->lock, sizeof p->lock);
    for (j = 0; j < NNODE; j++) {
        if (!node_locked(p, j))
            continue;
        if (p->node[j].type) {           /* the new one here moves out of the way */
            for (f = NNODE - 1; f >= 0; f--)
                if (!p->node[f].type && !node_locked(p, f))
                    break;
            if (f >= 0) {
                p->node[f] = p->node[j];
                for (q = 0; q < NNODE; q++)
                    for (k = 0; k < 3; k++)
                        if (p->node[q].src[k] == NS(j))
                            p->node[q].src[k] = (uint8_t)NS(f);
                for (q = 0; q < NKNOB; q++)
                    for (k = 0; k < NBEND; k++)
                        if (s->bend[q][k].tgt < BT_SLOT0 && s->bend[q][k].tgt / 3 == j)
                            s->bend[q][k].tgt = (uint8_t)(f * 3 + s->bend[q][k].tgt % 3);
            } else {                     /* no room: what pointed at it points nowhere */
                for (q = 0; q < NNODE; q++)
                    for (k = 0; k < 3; k++)
                        if (p->node[q].src[k] == NS(j))
                            p->node[q].src[k] = 0;
                for (q = 0; q < NKNOB; q++)
                    for (k = 0; k < NBEND; k++)
                        if (s->bend[q][k].tgt < BT_SLOT0 && s->bend[q][k].tgt / 3 == j)
                            s->bend[q][k].depth = 0;
            }
        }
        p->node[j] = old->node[j];
    }
    for (j = 0; j < NNODE; j++)
        if (p->node[j].type == NT_OUT && !node_locked(p, j))
            out = j;
    for (j = 0; j < NNODE && out >= 0; j++) {
        int heard = p->node[j].type == NT_OUT;
        if (!node_locked(p, j) || heard)
            continue;
        for (q = 0; q < NNODE && !heard; q++)
            for (k = 0; k < 3; k++)
                heard |= p->node[q].src[k] == NS(j) && q != j;
        if (!heard && !p->node[out].src[1]) {
            p->node[out].src[1] = (uint8_t)NS(j);
            p->node[out].val[1] = 56;
        }
    }
}
static int g_force_src = -1;             /* RS_*: the source every try starts from (gen_granular), -1 the recipe's */
static recipe_t g_force_rc;
/* the CPU: what a sound's graph may cost a sample (patch.h NODE_COST), by the manner it is built in; drones hold fewer
 * notes, hits overlap. A try over it is thrown again; when none of the tries fits, the cheapest one that sounds */
static int g_budget(int base)
{
    return base == R_DRONE ? 150 : base == R_BEAT || base == R_ACID ? 90 : 120;
}
static void gen_sound(sound_t *s, int role, uint32_t seed)
{
    int tries, base = role_base(role), held = s->p.lock[0] | s->p.lock[1] | s->p.lock[2];
    int best = 0, best_score = 0x7FFFFFFF, t;
    if (role == R_EXPER) {               /* EXPERIMENTAL: built in any of three manners, picked by the seed */
        static const uint8_t EB[4] = {R_LEAD, R_GLITCH, R_DRONE, R_LEAD};
        base = EB[(seed >> 9) & 3u];
    } else if (role == R_DUNGEON)
        base = era_base(role, seed);
    if (held)
        g_held = s->p;
    for (tries = 0; tries <= 12; tries++) {
        gb_t b;
        int lv, cost;
        t = tries < 12 ? tries : best;   /* the 13th: the best of the twelve, made again */
        g_rng = (seed + (uint32_t)t * 0x6D2B79F5u) | 1u;
        __builtin_memset(s, 0, sizeof *s);
        s->seed = seed;
        s->role = (uint8_t)role;
        b.p = &s->p;
        b.n = 0;
        b.role = base;                   /* (built in its base role's manner) */
        g_rc = role < NROLE && g_rcps.magic == RCP_MAGIC && g_rcps.r[role].on ? &g_rcps.r[role]
               : role >= R_RAVE ? role_recipe(role) : style_recipe(g_style, role);
        if (g_force_src >= 0) {          /* one source only (the LFO page's GRANULAR), the rest as the recipe says */
            if (g_rc)
                g_force_rc = *g_rc;
            else {                       /* (EXPERIMENTAL leans nowhere: every chance as built) */
                __builtin_memset(&g_force_rc, 0, sizeof g_force_rc);
                g_force_rc.dirt = g_force_rc.filt = g_force_rc.fb = g_force_rc.chop = g_force_rc.layer = 64;
                g_force_rc.busy = g_force_rc.wander = 64;
            }
            __builtin_memset(g_force_rc.src, 0, sizeof g_force_rc.src);
            g_force_rc.src[g_force_src] = 15;
            g_force_rc.on = 1;
            g_rc = &g_force_rc;
        }
        g_made = NRS;
        g_scown = (uint8_t)role_sc_own(role);
        g_scok = (uint8_t)(g_scown || (role < NROLE && g_rcps.magic == RCP_MAGIC && g_rcps.r[role].scon));
        chain_default(&s->p);
        if (role == R_NATURE)
            role_nature(&b);
        else if (role == R_INSTR)
            role_instr(&b);
        else switch (base) {
        case R_BEAT: role_beat(&b); break;
        case R_GLITCH: role_glitch(&b); break;
        case R_LEAD: role_lead(&b); break;
        case R_ACID: role_acid(&b); break;
        default: role_drone(&b); break;
        }
        if ((role == R_NATURE || role == R_GRANULAR) && g_peek(2) == 0)
            sc_color(&b);                /* SC mixed in freely: a box of its own on the way out */
        made_finish(&s->p, g_made);
        {                                /* the OUT, if a full graph lost it */
            int j, has = 0;
            for (j = 0; j < NNODE; j++)
                has |= s->p.node[j].type == NT_OUT;
            if (!has) {
                node_t *o = &s->p.node[NNODE - 1];
                o->type = NT_OUT;
                o->src[0] = (uint8_t)NS(b.n > 0 ? b.n - 1 : 0);
                o->val[0] = 64;
                o->val[2] = 90;
            }
        }
        if (held)
            lock_merge(s, &g_held);
        lv = g_level(&s->p, base);
        if (tries == 12)
            break;
        cost = s->p.slot[SL_OSCA].type == OA_PATCH ? graph_cost(s->p.node) : 0;
        if (lv == 0 && cost <= g_budget(base))
            break;
        if (cost + (lv ? 10000 : 0) < best_score) {
            best_score = cost + (lv ? 10000 : 0);
            best = tries;
        }
    }
    g_name(s->p.name, role);
    if (role == R_INSTR) {               /* its name: the instrument's own */
        const char *nm = INSTR_NAME[g_inst];
        int q;
        __builtin_memset(s->p.name, 0, sizeof s->p.name);
        for (q = 0; nm[q] && q < (int)sizeof s->p.name - 1; q++)   /* (no libc on the FM-1) */
            s->p.name[q] = nm[q];
    }
    if (role == R_EXPER)                 /* a variant a key: its seed (never 0) */
        s->p.rsv = (uint8_t)(1u + g_r(255));
    bend_roll(s, -1);
    if (role == R_ACID)
        acid_bends(s);
    gen_life(&s->life, base);
    rcp_life(&s->life);
    made_life(&s->life, base, g_made);
    if (role == R_STOCH)                 /* a pattern, Pbind's way: its random part drawn anew each time round */
        pat_life(&s->life, base == R_DRONE);
    else if (role == R_MELODY)           /* its own melody, whatever the source's own life would be */
        melody_life(&s->life);
    else if (role == R_INSTR)
        instr_life(&s->life, g_inst);
    else if (role == R_NATURE)
        nature_life(&s->life, g_nat);
    else if (role >= R_DUNGEON)
        era_life(&s->life, role, base, g_made);
    if ((role == R_EXPER || role == R_MUTABLE) && g_peek(4) == 0)   /* (patterns: SC's groups only) */
        pat_life(&s->life, base == R_DRONE);   /* now and then a pattern elsewhere too */
    if (role == R_MUTABLE) {             /* its ears: the neighbours' loudness opens (or shuts) a filter of its own, and
                                          * ducks it or moves its FX */
        mod_t *m;
        patch_t *p = &s->p;
        if (p->slot[SL_FILT].type == FI_OFF) {
            p->slot[SL_FILT].type = FI_LP;
            p->slot[SL_FILT].k[0] = (uint8_t)g_in(55, 95);
            p->slot[SL_FILT].k[1] = (uint8_t)g_in(20, 75);
        }
        if ((m = g_free_mod(p)) != 0) {
            m->src = MS_NEAR;
            m->dest = MD_SLOT0 + SL_FILT * NKNOB;
            m->amt = (int8_t)(g_p(0.6f) ? g_in(30, 60) : -g_in(30, 60));
        }
        if ((m = g_free_mod(p)) != 0) {
            m->src = MS_NEAR;
            m->dest = g_p(0.5f) ? MD_LEVEL : MD_SLOT0 + SL_FX * NKNOB + g_r(2);
            m->amt = (int8_t)(m->dest == MD_LEVEL ? -g_in(15, 40) : g_in(-50, 50));
        }
    }
    s->made = (uint8_t)(g_made < NRS ? g_made + 1 : 0);
    g_rc = 0;
}

/* GRANULAR (the LFO page): a new sound in the track's role and style, its source a cloud of grains from the sample
 * `which` (the sound before it, resampled): the sound designer's loop in one turn */
static void gen_granular(sound_t *s, int role, uint32_t seed, int which)
{
    int tries;
    g_force_src = RS_GRAIN;
    g_force_smp = which;
    for (tries = 0; tries < 6; tries++) {    /* a recipe's FX or a role's own may still leave the grains out */
        int j, has = 0;
        gen_sound(s, role, seed + (uint32_t)tries * 0x9E3779B9u);
        for (j = 0; j < NNODE; j++)
            has |= s->p.node[j].type == NT_GRAIN && s->p.node[j].rsv == which;
        if (has)
            break;
    }
    g_force_src = -1;
    g_force_smp = -1;
}

/* MOTION (the LFO page's PRESET): the dice for the two LFOs and where they go; the circuit, its knobs and its life
 * stay. Each LFO a new shape, speed, fade and retrigger (on the tempo or free); the matrix's LFO rows new targets
 * and depths, one more row when there is room */
static void gen_motion(sound_t *s)
{
    static const uint8_t DEST[] = {MD_PITCH, MD_LEVEL, MD_PAN, MD_SLOT0 + SL_FILT * 4, MD_SLOT0 + SL_FILT * 4 + 1,
                                   MD_SLOT0 + SL_SHAPE * 4, MD_SLOT0 + SL_FX * 4, MD_SLOT0 + SL_FX * 4 + 1,
                                   MD_SLOT0 + SL_OSCA * 4, MD_SLOT0 + SL_OSCA * 4 + 1};
    patch_t *p = &s->p;
    int i, m, free_row = -1, rows = 0;
    for (i = 0; i < 2; i++) {
        lfo_t *l = &p->lfo[i];
        int sync = g_p(0.5f);
        l->shape = (uint8_t)(g_r(NLS) | (sync ? LFO_SYNC : 0u));
        l->rate = sync ? (uint8_t)(g_r(NLDIV) * 128 / NLDIV + 7) : (uint8_t)g_in(i ? 30 : 8, i ? 110 : 80);
        l->fade = g_p(0.3f) ? (uint8_t)g_in(20, 90) : 0;
        l->retrig = g_p(0.4f) ? 127 : 0;
    }
    for (m = 0; m < NMOD; m++) {
        mod_t *d = &p->mod[m];
        if (d->src == MS_LFO1 || d->src == MS_LFO2) {
            d->src = (uint8_t)(g_p(0.5f) ? MS_LFO1 : MS_LFO2);
            d->dest = DEST[g_r((int)sizeof DEST)];
            d->amt = (int8_t)(d->dest == MD_PITCH ? g_in(-6, 6) : g_in(-60, 60));
            rows++;
        } else if (d->src == MS_OFF && free_row < 0)
            free_row = m;
    }
    if (free_row >= 0 && (rows == 0 || g_p(0.5f))) {
        mod_t *d = &p->mod[free_row];
        d->src = (uint8_t)(g_p(0.5f) ? MS_LFO1 : MS_LFO2);
        d->dest = DEST[3 + g_r((int)sizeof DEST - 3)];   /* (not pitch: a new row should not detune) */
        d->amt = (int8_t)g_in(-60, 60);
    }
    for (i = 0; i < NNODE; i++) {        /* the circuit's own cables from an LFO: new depths */
        node_t *n = &p->node[i];
        int k;
        for (k = 0; k < 3; k++)
            if (n->src[k] == SRC_LFO1 || n->src[k] == SRC_LFO2)
                n->val[k] = (uint8_t)g_in(8, 60);
    }
}

/* a mutation: a few small changes, tested like a new one (or undone) */
static int mut_once(sound_t *s)
{
    patch_t *p = &s->p;
    int j, k, tries;
    int op = g_r(10);
    for (tries = 0; tries < 10; tries++) {
        node_t *n;
        j = g_r(NNODE);
        n = &p->node[j];
        if (!n->type || n->type >= NNT || n->type == NT_OUT || node_locked(p, j))
            continue;                    /* (a box held by hand is left alone) */
        k = g_r(3);
        if (!NODE_KIND[n->type][k])
            continue;
        if (op < 4) {                    /* a value nudged */
            n->val[k] = (uint8_t)g_clamp((int)n->val[k] + g_in(10, 40) * (g_p(0.5f) ? 1 : -1), 0, 127);
        } else if (op < 6) {             /* a cable moved */
            int s2 = g_p(0.7f) ? NS(g_r(NNODE)) : SRC_NOTE + g_r(SRC_IN - SRC_NOTE);   /* (inlet~ is an FX circuit's) */
            if (s2 == NS(j) || (s2 < SRC_NOTE && !p->node[s2 - SRC_NODE0].type))
                continue;
            if (NODE_KIND[n->type][k] == IK_HZ && s2 < SRC_NOTE)
                continue;                /* a frequency inlet keeps a frequency */
            n->src[k] = (uint8_t)s2;
            n->val[k] = (uint8_t)g_in(20, 100);
        } else if (op < 8 && node_smp(n->type)) {   /* another sample of its kind, or played another way */
            const smp_t *sm = smp_get(n->rsv);
            if (g_p(0.7f) || n->type > NT_GRAIN)
                n->rsv = (uint8_t)g_sample(1u << (sm ? sm->kind : SK_HIT));
            else
                n->type = (uint8_t)(NT_SAMP + g_r(3));
        } else if (op < 8) {             /* a part swapped for a cousin */
            static const uint8_t FAM[][9] = {{NT_SINE, NT_SAW, NT_PULSE, NT_WTBL, NT_SAW},
                                             {NT_LOGIS, NT_BYTE, NT_LORENZ, NT_DUST, NT_NOISE},
                                             {NT_TANH, NT_FOLD, NT_WRAP, NT_CRUSH, NT_RECT, NT_POW, NT_COS},
                                             {NT_LOP, NT_HIP, NT_BP, NT_VCF, NT_VCF, NT_BOB, NT_BIQUAD, NT_SLOP, NT_CPOLE},
                                             {NT_ADD, NT_MUL, NT_SUB, NT_MIN, NT_MAX},
                                             {NT_RANDOM, NT_DRUNK}, {NT_LINE, NT_SLEW}, {NT_VLINE, NT_DECAY},
                                             {NT_RPOLE, NT_RZERO}, {NT_DELAY, NT_VD}};
            int f, m, found = -1, nf = (int)(sizeof FAM / sizeof FAM[0]), cnt = 0;
            for (f = 0; f < nf && found < 0; f++)
                for (m = 0; m < 9; m++)
                    if (FAM[f][m] && FAM[f][m] == n->type)
                        found = f;
            if (found < 0)
                continue;
            while (cnt < 9 && FAM[found][cnt])
                cnt++;
            n->type = FAM[found][g_r(cnt)];
            if (node_kinds(n->type))
                n->rsv = (uint8_t)g_r(node_kinds(n->type));
            if (n->type == NT_LORENZ || n->type == NT_NOISE || n->type == NT_DUST) {
                n->src[0] = 0;           /* those take no frequency in */
                n->val[0] = (uint8_t)g_in(40, 120);
            }
        } else if (op < 9 && g_p(0.5f) && s->role != R_ACID) {   /* a knob rewired (ACID's stay a 303's) */
            bend_roll(s, g_r(NKNOB));
        } else if (op < 9) {             /* its life: a step flipped, a note moved */
            life_t *l = &s->life;
            int st = g_r(l->steps ? l->steps : 1);
            if (s->role == R_ACID && g_p(0.5f))   /* a slide, an accent, an octave moved */
                *(g_p(0.4f) ? &l->slide : g_p(0.5f) ? &l->acc : &l->up) ^= (uint16_t)(1u << st);
            else if (g_p(0.5f) && st)
                l->trig ^= (uint16_t)(1u << st);
            else
                l->note[st] = (int8_t)g_clamp(l->note[st] + g_in(-7, 7), -24, 24);
        } else {                         /* the chain after it */
            int sl = g_p(0.5f) ? SL_AMP : SL_FX;
            int kk = g_r(4);
            p->slot[sl].k[kk] = (uint8_t)g_clamp((int)p->slot[sl].k[kk] + g_in(10, 40) * (g_p(0.5f) ? 1 : -1), 0, 127);
            if (sl == SL_FX && g_p(0.3f))
                p->slot[SL_FX].type = (uint8_t)g_r(NFX);
        }
        return 1;
    }
    return 0;
}
static void gen_mutate(sound_t *s, int amount)
{
    sound_t keep = *s;
    int tries, i;
    for (tries = 0; tries < 8; tries++) {
        *s = keep;
        for (i = 0; i < amount; i++)
            mut_once(s);
        if (g_level(&s->p, role_base(s->role)) == 0)
            break;
    }
    if (tries == 8)
        *s = keep;
    s->muts = (uint8_t)(keep.muts + 1u);
}

/* a child's name: its parent's, a letter or two changed (a vowel for a vowel, a consonant for a consonant) */
static void g_name_mut(char *d, int letters)
{
    static const char C[] = "BDGKLMNPRSTVZXJ";
    static const char V[] = "AEIOUY";
    int n = 0, k, tries;
    while (d[n])
        n++;
    for (k = 0; k < letters && n; k++)
        for (tries = 0; tries < 8; tries++) {
            int i = g_r(n), v = 0, j;
            for (j = 0; V[j]; j++)
                v |= d[i] == V[j];
            {
                char c = v ? V[g_r(6)] : C[g_r(15)];
                if (c != d[i]) {
                    d[i] = c;
                    break;
                }
            }
        }
}

/* MUTABLE's breeding (every 8 bars while PLAY runs, app.c mut_tick): a child of the sound and a neighbour's. One of
 * three: a part of the neighbour's circuit grafted on (its boxes from a cut on, their cables as they come), its chain
 * (shaper, filter, FX, sometimes its envelope), or the values of the boxes the two share met halfway; then a small
 * mutation. Tested like a new sound: when no try sounds, it stays as it was (0). Its rhythm takes some steps from the
 * neighbour's; its ears (the NEAR rows) are kept. */
static int gen_cross(sound_t *s, const sound_t *nb)
{
    int tries, j, k;
    for (tries = 0; tries < 8; tries++) {
        sound_t c = *s;
        int op = g_r(3), has = 0;
        if (op == 0) {
            int cut = g_in(NNODE / 4, NNODE - 2);
            for (j = cut; j < NNODE; j++)
                if (!node_locked(&c.p, j))
                    c.p.node[j] = nb->p.node[j];
        } else if (op == 1) {
            c.p.slot[SL_SHAPE] = nb->p.slot[SL_SHAPE];
            c.p.slot[SL_FX] = nb->p.slot[SL_FX];
            if (nb->p.slot[SL_FILT].type != FI_OFF)
                c.p.slot[SL_FILT] = nb->p.slot[SL_FILT];
            if (g_p(0.5f))
                c.p.slot[SL_AMP] = nb->p.slot[SL_AMP];
        } else {
            for (j = 0; j < NNODE; j++)
                if (c.p.node[j].type && c.p.node[j].type == nb->p.node[j].type)
                    for (k = 0; k < 3; k++)
                        c.p.node[j].val[k] = (uint8_t)(((int)c.p.node[j].val[k] + nb->p.node[j].val[k] + 1) / 2);
        }
        gen_mutate(&c, 1);
        for (j = 0; j < NNODE; j++)
            has |= c.p.node[j].type == NT_OUT;
        if (!has || g_level(&c.p, R_LEAD) != 0)
            continue;
        {
            uint16_t mask = (uint16_t)g_u();
            c.life.trig = (uint16_t)((c.life.trig & mask) | (nb->life.trig & (uint16_t)~mask));
            if (!c.life.trig)
                c.life.trig = 1u;
        }
        c.role = s->role;
        g_name_mut(c.p.name, 1);
        *s = c;
        return 1;
    }
    return 0;
}
