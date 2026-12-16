/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the PATCH graph. Block-based, as Pd runs its DSP: each node, in order, fills its block from its
 * inlets; an inlet reads a node's block (an earlier node's from this block, a later one's from the last: a feedback
 * loop), the voice's signals, or its knob. Frequencies, gains and signals are read every frame; times, cutoffs and
 * the like once a block. Floats only, no double. */
#include <stdint.h>
#include "fastmath.h"
#include "nodes.h"
#include "smp.h"

#define SR 44100.0f
#define ISR (1.0f / 44100.0f)

static inline uint32_t xr(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}
static inline float rnd2(uint32_t *s) { return (float)(int32_t)xr(s) * (1.0f / 2147483648.0f); }
static inline float rnd1(uint32_t *s) { return (float)(xr(s) >> 8) * (1.0f / 16777216.0f); }
/* the cheap ones, measured (tests/cpu.txt): a sine from a table, exp2 and tanh from short polynomials */
#define SINE_N 1024
static float sine_t[SINE_N + 1];
/* WTBL's eight single cycles, made here: sine, triangle, saw, square, a thin pulse, an organ (odd harmonics), a
 * formant (a high partial in a window), a fixed noisy cycle */
#define WT_N 256
static int8_t wt[8][WT_N];
void nodes_init(void)
{
    int i, w;
    uint32_t r = 0x13572468u;
    for (i = 0; i <= SINE_N; i++)
        sine_t[i] = fm_sin_turns((float)i * (1.0f / SINE_N));
    for (i = 0; i < WT_N; i++) {
        float p = (float)i / (float)WT_N, v[8];
        v[0] = fm_sin_turns(p);
        v[1] = 1.0f - 4.0f * fm_fabsf(p - 0.5f);
        v[2] = 2.0f * p - 1.0f;
        v[3] = p < 0.5f ? 0.9f : -0.9f;
        v[4] = p < 0.15f ? 0.9f : -0.3f;
        v[5] = 0.7f * (fm_sin_turns(p) + fm_sin_turns(3.0f * p) / 3.0f + fm_sin_turns(5.0f * p) / 5.0f +
                       fm_sin_turns(7.0f * p) / 7.0f);
        v[6] = fm_sin_turns(7.0f * p) * fm_sin_turns(0.5f * p);
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        v[7] = 0.5f * fm_sin_turns(p) + 0.5f * ((float)(r >> 24) * (1.0f / 128.0f) - 1.0f);
        for (w = 0; w < 8; w++)
            wt[w][i] = (int8_t)(fm_clampf(v[w], -1.0f, 1.0f) * 127.0f);
    }
}
static inline float sin_t(float ph)      /* ph in turns, |ph| < 2^20 */
{
    float p = ph * (float)SINE_N, fr;
    int32_t ii = (int32_t)p;
    uint32_t i;
    if ((float)ii > p)                   /* below zero: (int) rounded up */
        ii--;
    fr = p - (float)ii;
    i = (uint32_t)ii & (SINE_N - 1u);
    return sine_t[i] + (sine_t[i + 1] - sine_t[i]) * fr;
}
static inline float sin_n(float ph)      /* ph >= 0 in turns: the nearest of the table, no blend (-56 dB): for
                                          * partials under others (ORGAN's drawbars) */
{
    return sine_t[(uint32_t)(int32_t)(ph * (float)SINE_N + 0.5f) & (SINE_N - 1u)];
}
static inline float exp2_q(float x)      /* x in -126..126; 0.01 % (a sixth of a cent) */
{
    union {
        float f;
        int32_t i;
    } u;
    float fl = fm_floorf(x), f = x - fl, p;
    p = 1.0f + f * (0.6951786f + f * (0.2261598f + f * 0.0781806f));
    u.i = ((int32_t)fl + 127) << 23;
    return u.f * p;
}
static inline float tanh_q(float x)      /* a rational fit, exact at 0 and at the ends */
{
    float x2;
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
/* a second-order allpass (Pd's biquad~ as hilbert~ uses it), direct form II: w its two states */
static inline float ap2(float *w, float fb1, float fb2, float x)
{
    float v = x + fb1 * w[0] + fb2 * w[1], y = -fb2 * v - fb1 * w[0] + w[1];
    w[1] = w[0];
    w[0] = v;
    return y;
}
static inline float c01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
static inline float ratio(uint8_t v) { return fm_exp2f(((float)v - 64.0f) * (8.0f / 127.0f)); }   /* 1/16 .. 16 */
static inline float base_s(uint8_t v) { return 0.0005f * fm_exp2f((float)v * (13.0f / 127.0f)); } /* 0.5 ms .. 4 s */
static inline float blep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

void nodes_reset(nstate_t *s, uint32_t seed)
{
    __builtin_memset(s, 0, sizeof *s);
    s->rng = seed | 1u;
}

static uint32_t byte_f(uint32_t t, int f)
{
    switch (f) {
    case 0: return t * ((t >> 5) | (t >> 8));
    case 1: return t * (((t >> 12) | (t >> 8)) & 63u & (t >> 4));
    case 2: return ((t * 5u) & (t >> 7)) | ((t * 3u) & (t >> 10));
    case 3: return t & (t >> 8);
    case 4: return (((t >> 6) | t | (t >> (t >> 16 & 15u))) * 10u) + ((t >> 11) & 7u);
    case 5: return (t | ((t >> 9) | (t >> 7))) * t & ((t >> 11) | (t >> 9));
    case 6: return ((t * 9u) & (t >> 4)) | ((t * 5u) & (t >> 7)) | ((t * 3u) & (t >> 10));
    default: return (t >> 4) * (t & 16u ? 5u : 4u) * (t >> 7 & 3u) ^ t >> 3;
    }
}

#define IN(k, i) (p[k] ? p[k][i] * mul[k] + add[k] : add[k])

#ifdef PLAT_HOST
double node_pt[NNT];
uint32_t node_pn[NNT];
#endif
/* the nodes that reach what is heard (the OUTs, or the last node when there is none), as a mask: one walk back
 * through the inlets, again until nothing is added (a source later in the list is its last block, so loops count) */
uint32_t nodes_live(const node_t *g)
{
    uint32_t live = 0, was;
    int j, k, last = -1;
    for (j = 0; j < NNODE; j++)
        if (g[j].type != NT_OFF && g[j].type < NNT) {
            last = j;
            if (g[j].type == NT_OUT)
                live |= 1u << j;
        }
    if (!live && last >= 0)
        live = 1u << last;
    do {
        was = live;
        for (j = 0; j < NNODE; j++) {
            if (!(live >> j & 1u))
                continue;
            for (k = 0; k < 3; k++) {
                uint8_t src = g[j].src[k];
                if (NODE_KIND[g[j].type][k] && src >= SRC_NODE0 && src < SRC_NODE0 + NNODE
                    && g[src - SRC_NODE0].type != NT_OFF && g[src - SRC_NODE0].type < NNT)
                    live |= 1u << (src - SRC_NODE0);
            }
        }
    } while (live != was);
    return live;
}

/* a circuit's tape read between samples: pos in its own (half-rate) samples, anywhere: wrapped */
static inline float tape_rd(const int16_t *b, uint32_t len, float pos)
{
    uint32_t r0;
    float fr, a;
    float l = (float)len;
    if (pos >= 0.0f && pos < l - 1.0f) { /* (most reads: no wrap, the next sample in the tape) */
        r0 = (uint32_t)pos;
        a = (float)b[r0];
        return (a + ((float)b[r0 + 1u] - a) * (pos - (float)r0)) * (1.0f / 8192.0f);
    }
    if (pos < 0.0f)                      /* (the reads stay within a length or two of the tape: no division) */
        pos += pos < -l ? 2.0f * l : l;
    if (pos >= l)
        pos -= pos >= 2.0f * l ? 2.0f * l : l;
    if (!(pos >= 0.0f && pos < l))
        pos = 0.0f;
    r0 = (uint32_t)pos;
    if (r0 >= len)
        r0 = 0;
    fr = pos - (float)r0;
    a = (float)b[r0];
    return (a + ((float)b[r0 + 1u >= len ? 0u : r0 + 1u] - a) * fr) * (1.0f / 8192.0f);
}
/* the delay-line boxes: two lines of NODE_DELAY, a voice's or the front of an FX circuit's tape */
static inline int node_line(int t) { return t == NT_DELAY || t == NT_PLUCK || t == NT_VD || t == NT_BLOW || t == NT_PSHIFT; }

void nodes_run(const node_t *g, const nctl_t *c, nstate_t *s, int16_t *dl0, int16_t *dl1, float *out, uint32_t n)
{
    int j, k, outs = 0, last = -1, ndl = 0, ngr = 0, ntp = 0;
    uint32_t i, tbase = 0, tlen = 0;
    if (c->tape) {                       /* an FX circuit: its lines at the tape's front, the tape boxes share the rest */
        int lines = 0, tapes = 0;
        dl0 = c->tape;
        dl1 = c->tape + NODE_DELAY;
        for (j = 0; j < NNODE; j++)
            if (g[j].type && g[j].type < NNT) {
                lines += node_line(g[j].type);
                tapes += node_tape(g[j].type);
            }
        tbase = NODE_DELAY * (uint32_t)(lines < 2 ? lines : 2);
        tlen = tapes ? (NODE_TAPE - tbase) / (uint32_t)tapes : 0u;
    }
    for (i = 0; i < n; i++)
        out[i] = 0.0f;
    for (j = 0; j < NNODE; j++) {
        const node_t *nd = &g[j];
        uint8_t ty = nd->type;
        float *o = s->out[j], *st = s->st[j];
        const float *p[3];
        float mul[3], add[3];
        int con[3];
        if (ty == NT_OFF || ty >= NNT)
            continue;
        last = j;
        /* the inlets: a block to read (scaled), or a number for the block */
        for (k = 0; k < 3; k++) {
            uint8_t kind = NODE_KIND[ty][k], src = nd->src[k], v = nd->val[k];
            float m = 0.0f, a = 0.0f, cv = 0.0f;
            p[k] = 0;
            con[k] = 0;
            switch (kind) {
            case IK_HZ: m = ratio(v); a = 0.5f * fm_exp2f((float)v * (15.29f / 127.0f)); break;
            case IK_LIN: m = ((float)v - 64.0f) * (1.0f / 32.0f); a = ((float)v - 64.0f) * (1.0f / 64.0f); break;
            case IK_UNI: m = (float)v * (1.0f / 63.5f); a = (float)v * (1.0f / 127.0f); break;
            case IK_IN: m = (float)v * (1.0f / 64.0f); a = 0.0f; break;
            case IK_MS: m = base_s(v); a = base_s(v); break;
            case IK_PER: m = ratio(v); a = base_s(v); break;
            default: break;
            }
            if (!kind || !src || src >= NSRC) {
                mul[k] = 0.0f;
                add[k] = kind ? a : 0.0f;
                continue;
            }
            /* connected: the source scaled by the knob (a time: the knob's time stretched by the source) */
            con[k] = 1;
            add[k] = kind == IK_MS ? a * 0.05f : 0.0f;
            mul[k] = m;
            if (src < SRC_NODE0 + NNODE) {
                p[k] = s->out[src - SRC_NODE0];
                continue;
            }
            if (src == SRC_IN) {         /* inlet~: the channel, sample by sample (a voice hears nothing there) */
                p[k] = c->in;
                if (!c->in)
                    mul[k] = 0.0f;
                continue;
            }
            switch (src) {
            case SRC_NOTE: cv = c->note_hz; break;
            case SRC_GATE: cv = c->gate; break;
            case SRC_VEL: cv = c->vel; break;
            case SRC_PRESS: cv = c->press; break;
            case SRC_RAND: cv = c->rnd; break;
            case SRC_M1: case SRC_M2: case SRC_M3: case SRC_M4: cv = c->m[src - SRC_M1]; break;
            case SRC_LFO1: cv = c->lfo1; break;
            case SRC_LFO2: cv = c->lfo2; break;
            case SRC_ENV1: cv = c->env1; break;
            default: cv = c->env2; break;
            }
            add[k] += cv * m;
            mul[k] = 0.0f;
        }
#ifdef PLAT_HOST
        double t0 = ENG_CYC();
#endif
        switch (ty) {
        case NT_SINE: {
            float ph = st[0], z = st[1], fb = c01(IN(2, 0)) * 0.7f;
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                if (ph >= 1.0f || ph < 0.0f)
                    ph -= fm_floorf(ph);
                z = sin_t(ph + IN(1, i) + fb * z);
                o[i] = z;
            }
            st[0] = ph;
            st[1] = z;
            break;
        }
        case NT_SAW: {
            float ph = st[0], sh = c01(IN(1, 0));
            for (i = 0; i < n; i++) {
                float dt = fm_minf(fm_fabsf(IN(0, i)) * ISR, 0.45f), sw, tri;
                ph += dt;
                ph -= fm_floorf(ph);
                sw = 2.0f * ph - 1.0f - blep(ph, dt);
                tri = 1.0f - 4.0f * fm_fabsf(ph - 0.5f);
                o[i] = sw + (tri - sw) * sh;
            }
            st[0] = ph;
            break;
        }
        case NT_PULSE: {
            float ph = st[0];
            for (i = 0; i < n; i++) {
                float dt = fm_minf(fm_fabsf(IN(0, i)) * ISR, 0.45f), w = 0.05f + 0.9f * c01(IN(1, i)), q;
                ph += dt;
                ph -= fm_floorf(ph);
                q = ph - w + 1.0f;
                q -= fm_floorf(q);
                o[i] = (ph < w ? 1.0f : -1.0f) + blep(ph, dt) - blep(q, dt);
            }
            st[0] = ph;
            break;
        }
        case NT_PHASOR: {
            float ph = st[0];
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                ph -= fm_floorf(ph);
                o[i] = ph;
            }
            st[0] = ph;
            break;
        }
        case NT_NOISE: {
            float z = st[0], col = c01(IN(0, 0)), cf = 0.01f + 0.99f * col * col;
            for (i = 0; i < n; i++) {
                z += (rnd2(&s->rng) - z) * cf;
                o[i] = z * (1.0f + 2.0f * (1.0f - col));
            }
            st[0] = z;
            break;
        }
        case NT_DUST:
            for (i = 0; i < n; i++)
                o[i] = rnd1(&s->rng) < IN(0, i) * ISR ? rnd2(&s->rng) : 0.0f;
            break;
        case NT_SH: {
            float ph = st[0], h = st[1];
            for (i = 0; i < n; i++) {
                ph += IN(1, i) * ISR;
                if (ph >= 1.0f) {
                    ph -= fm_floorf(ph);
                    h = IN(0, i);
                }
                o[i] = h;
            }
            st[0] = ph;
            st[1] = h;
            break;
        }
        case NT_LOGIS: {
            float ph = st[0], x = st[1] > 0.0f && st[1] < 1.0f ? st[1] : 0.37f, r = 3.4f + 0.6f * c01(IN(1, 0));
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                if (ph >= 1.0f) {
                    ph -= fm_floorf(ph);
                    x = r * x * (1.0f - x);
                    if (x <= 0.001f || x >= 0.999f)
                        x = 0.05f + 0.9f * rnd1(&s->rng);
                }
                o[i] = 2.0f * x - 1.0f;
            }
            st[0] = ph;
            st[1] = x;
            break;
        }
        case NT_LORENZ: {
            float x = st[0], y = st[1], z = st[2], dt = 0.0004f + c01(IN(0, 0)) * 0.012f;
            float rho = 20.0f + c01(IN(1, 0)) * 30.0f, ax = IN(2, 0);
            if (x == 0.0f && y == 0.0f && z == 0.0f)
                x = 0.1f + 0.1f * rnd2(&s->rng);
            for (i = 0; i < n; i++) {
                float dx = 10.0f * (y - x), dy = x * (rho - z) - y, dz = x * y - 2.6666667f * z;
                x += dx * dt;
                y += dy * dt;
                z += dz * dt;
                o[i] = ax < 0.33f ? x * 0.05f : ax < 0.66f ? y * 0.04f : (z - 25.0f) * 0.04f;
            }
            if (!(fm_fabsf(x) < 200.0f && fm_fabsf(y) < 200.0f && fm_fabsf(z) < 300.0f))
                x = 0.1f, y = 0.0f, z = 0.0f;
            st[0] = x;
            st[1] = y;
            st[2] = z;
            break;
        }
        case NT_BYTE: {
            float ph = st[0], h = st[1];
            int f = (int)(c01(IN(1, 0)) * 7.99f), tw = (int)(c01(IN(2, 0)) * 8.99f);
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                if (ph >= 1.0f) {
                    uint32_t t, b;
                    ph -= fm_floorf(ph);
                    t = ++s->u[j];
                    b = byte_f(t, f);
                    if (tw)
                        b ^= t >> (uint32_t)(tw + 3);
                    h = (float)(b & 255u) * (1.0f / 128.0f) - 1.0f;
                }
                o[i] = h;
            }
            st[0] = ph;
            st[1] = h;
            break;
        }
        case NT_ADD:
            for (i = 0; i < n; i++)
                o[i] = IN(0, i) + IN(1, i);
            break;
        case NT_MUL:
            for (i = 0; i < n; i++)
                o[i] = IN(0, i) * IN(1, i);
            break;
        case NT_MIX:
            for (i = 0; i < n; i++) {
                float a = IN(0, i);
                o[i] = a + (IN(1, i) - a) * c01(IN(2, i));
            }
            break;
        case NT_TANH: {
            float d = 1.0f + c01(IN(1, 0)) * 19.0f;
            for (i = 0; i < n; i++)
                o[i] = tanh_q(IN(0, i) * d);
            break;
        }
        case NT_FOLD:
            for (i = 0; i < n; i++)
                o[i] = sin_t((IN(0, i) * (1.0f + c01(IN(1, i)) * 8.0f) + IN(2, i)) * 0.25f);
            break;
        case NT_WRAP:
            for (i = 0; i < n; i++) {
                float z = IN(0, i) * (1.0f + c01(IN(1, i)) * 7.0f) + IN(2, i);
                o[i] = z - 2.0f * fm_floorf((z + 1.0f) * 0.5f);
            }
            break;
        case NT_CRUSH: {
            float ph = st[0], h = st[1], q = fm_exp2f(15.0f - c01(IN(1, 0)) * 13.5f);
            for (i = 0; i < n; i++) {
                ph += IN(2, i) * ISR;
                if (ph >= 1.0f) {
                    ph -= fm_floorf(ph);
                    h = (float)(int32_t)(IN(0, i) * q) / q;
                }
                o[i] = h;
            }
            st[0] = ph;
            st[1] = h;
            break;
        }
        case NT_RECT:
            for (i = 0; i < n; i++)
                o[i] = fm_fabsf(IN(0, i));
            break;
        case NT_LOP:
        case NT_HIP: {
            float z = st[0], cf = 1.0f - fm_expf(-6.2831853f * fm_clampf(IN(1, 0), 5.0f, 20000.0f) * ISR);
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                z += (x - z) * cf;
                o[i] = ty == NT_LOP ? z : x - z;
            }
            st[0] = fm_flush(z);
            break;
        }
        case NT_BP:
        case NT_VCF: {
            float gg = fm_tanf(3.14159265f * fm_clampf(IN(1, 0), 16.0f, 18000.0f) * ISR);
            float kk = ty == NT_BP ? 2.0f - 1.97f * c01(IN(2, 0)) : 2.0f - 1.96f * c01(IN(2, 0));
            float a1 = 1.0f / (1.0f + gg * (gg + kk)), a2 = gg * a1, a3 = gg * a2, ic1 = st[0], ic2 = st[1];
            for (i = 0; i < n; i++) {
                float x = IN(0, i), v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                o[i] = ty == NT_BP ? v1 * kk : v2;
            }
            st[0] = fm_flush(ic1);
            st[1] = fm_flush(ic2);
            break;
        }
        case NT_DELAY: {
            int16_t *b = ndl == 0 ? dl0 : ndl == 1 ? dl1 : 0;
            uint32_t *w = &s->dw[ndl < 2 ? ndl : 0];
            float d, damp = st[0];
            ndl++;
            if (!b) {                    /* a third DELAY: silent */
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            if (con[1])                  /* connected: a frequency, the delay its period (a tuned comb) */
                d = SR / fm_maxf(fm_fabsf(IN(1, 0)), 22.0f);
            else
                d = add[1] * SR;
            d = fm_clampf(d, 1.0f, (float)(NODE_DELAY - 3u));
            for (i = 0; i < n; i++) {
                float rp = (float)*w - d, fr, y, x = IN(0, i), fb = fm_clampf(IN(2, i), -0.995f, 0.995f);
                uint32_t r0;
                if (rp < 0.0f)
                    rp += (float)NODE_DELAY;
                r0 = (uint32_t)rp;
                fr = rp - (float)r0;
                y = ((float)b[r0 % NODE_DELAY] + ((float)b[(r0 + 1u) % NODE_DELAY] - (float)b[r0 % NODE_DELAY]) * fr) *
                    (1.0f / 8192.0f);
                damp += (y - damp) * 0.75f;
                b[*w] = (int16_t)(fm_clampf(x + fb * damp, -3.9f, 3.9f) * 8192.0f);
                *w = (*w + 1u) % NODE_DELAY;
                o[i] = y;
            }
            st[0] = fm_flush(damp);
            break;
        }
        case NT_ENV: {
            float e = st[0], a = fm_maxf(IN(0, 0), 0.0005f), d = fm_maxf(IN(1, 0), 0.0005f), su = c01(IN(2, 0));
            float ainc = ISR / a, dc = fm_expf(-5.0f * ISR / d);
            uint32_t stg = s->u[j];      /* 0 attack, 1 decay, 2 release */
            if (c->gate > 0.5f && stg == 2u && st[1] < 0.5f)
                stg = 0;
            if (c->gate < 0.5f)
                stg = 2;
            for (i = 0; i < n; i++) {
                if (stg == 0u) {
                    e += ainc;
                    if (e >= 1.0f) {
                        e = 1.0f;
                        stg = 1;
                    }
                } else if (stg == 1u) {
                    e = su + (e - su) * dc;
                } else {
                    e *= dc;
                }
                o[i] = e;
            }
            st[0] = fm_flush(e);
            st[1] = c->gate;
            s->u[j] = stg;
            break;
        }
        case NT_DECAY: {
            float e = st[0], prev = st[1], dc = fm_expf(-5.0f * ISR / fm_maxf(IN(1, 0), 0.0005f));
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                if (x > 0.5f && prev <= 0.5f)
                    e = 1.0f;
                prev = x;
                e *= dc;
                o[i] = e;
            }
            st[0] = fm_flush(e);
            st[1] = prev;
            break;
        }
        case NT_SLEW: {
            float y = st[0], up = 1.0f - fm_expf(-ISR / fm_maxf(IN(1, 0), 0.0002f)),
                  dn = 1.0f - fm_expf(-ISR / fm_maxf(IN(2, 0), 0.0002f));
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                y += (x - y) * (x > y ? up : dn);
                o[i] = y;
            }
            st[0] = fm_flush(y);
            break;
        }
        case NT_PITCH: {
            float sp = c01(IN(2, 0)) * 8.0f;
            if (!p[0]) {                 /* the bend a number: one exp2 for the block */
                float e = exp2_q(fm_clampf(IN(0, 0) * sp, -12.0f, 12.0f));
                for (i = 0; i < n; i++)
                    o[i] = fm_minf(IN(1, i) * e, 22000.0f);
            } else
                for (i = 0; i < n; i++)
                    o[i] = fm_minf(IN(1, i) * exp2_q(fm_clampf(IN(0, i) * sp, -12.0f, 12.0f)), 22000.0f);
            break;
        }
        case NT_SAMP: {                  /* the sample from START, again at each rise of TRIG; a tone or texture loops */
            const smp_t *sm = smp_get(nd->rsv);
            float pos = st[0], prev = st[1], base, start, end;
            if (!sm) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            base = sm->step / (440.0f * exp2_q(((float)sm->root - 69.0f) * (1.0f / 12.0f)));
            start = c01(IN(2, 0)) * (float)(sm->len - 2u);
            end = (float)(sm->len - 2u);
            if (!s->u[j]) {              /* the voice's start */
                pos = start;
                s->u[j] = 1;
            }
            for (i = 0; i < n; i++) {
                float tg = IN(1, i);
                if (tg > 0.5f && prev <= 0.5f)
                    pos = start;
                prev = tg;
                o[i] = pos < end ? smp_at(sm, pos) : 0.0f;
                pos += fm_fabsf(IN(0, i)) * base;
                if (pos >= end && sm->loop >= 0 && end > (float)sm->loop + 8.0f)
                    pos -= end - (float)sm->loop;
                else if (pos > end)
                    pos = end;
            }
            st[0] = pos;
            st[1] = prev;
            break;
        }
        case NT_SLICE: {                 /* cut in 8 (a loop: 16); CLOCK plays the next, CHAOS jumps and reverses */
            const smp_t *sm = smp_get(nd->rsv);
            float pos = st[0], prev = st[1], s0 = st[2], dir = st[3] != 0.0f ? st[3] : 1.0f, base, sl, chaos;
            uint32_t nsl;
            if (!sm) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            nsl = sm->kind == SK_LOOP ? 16u : 8u;
            sl = (float)(sm->len / nsl) - 2.0f;
            base = sm->step / (440.0f * exp2_q(((float)sm->root - 69.0f) * (1.0f / 12.0f)));
            chaos = c01(IN(2, 0));
            if (!s->u[j]) {
                pos = s0 = 0.0f;
                dir = 1.0f;
                s->u[j] = 1;
            }
            for (i = 0; i < n; i++) {
                float tg = IN(1, i), in_sl, e;
                if (tg > 0.5f && prev <= 0.5f) {   /* the next slice, or one anywhere */
                    uint32_t k2 = rnd1(&s->rng) < chaos ? xr(&s->rng) % nsl : s->u[j] % nsl;
                    s->u[j] = k2 + 2u;
                    s0 = (float)(k2 * (sm->len / nsl));
                    dir = rnd1(&s->rng) < chaos * 0.5f ? -1.0f : 1.0f;
                    pos = dir > 0.0f ? s0 : s0 + sl;
                }
                prev = tg;
                in_sl = pos - s0;
                if (in_sl >= 0.0f && in_sl <= sl) {
                    e = fm_minf(fm_minf(in_sl, sl - in_sl) * (1.0f / 24.0f), 1.0f);   /* no clicks at its ends */
                    o[i] = smp_at(sm, pos) * e;
                    pos += dir * fm_fabsf(IN(0, i)) * base;
                } else
                    o[i] = 0.0f;
            }
            st[0] = pos;
            st[1] = prev;
            st[2] = s0;
            st[3] = dir;
            break;
        }
        case NT_GRAIN: {                 /* four grains at a time from around POS; DENSE: longer, closer */
            const smp_t *sm = smp_get(nd->rsv);
            float (*gr)[4] = s->gr[ngr < 2 ? ngr : 1];
            float base, dens, glen, gap, wait = st[0], len;
            int g;
            ngr++;
            if (!sm || ngr > 2) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            len = (float)(sm->len - 2u);
            base = sm->step / (440.0f * exp2_q(((float)sm->root - 69.0f) * (1.0f / 12.0f)));
            dens = c01(IN(2, 0));
            glen = (0.03f + 0.22f * dens * dens) * SR;
            gap = glen / (1.2f + 2.6f * dens);
            for (i = 0; i < n; i++) {
                float y = 0.0f;
                if ((wait -= 1.0f) <= 0.0f) {   /* a new grain, in the oldest's place */
                    int old = 0;
                    for (g = 1; g < 4; g++)
                        if (gr[g][2] / fm_maxf(gr[g][3], 1.0f) > gr[old][2] / fm_maxf(gr[old][3], 1.0f))
                            old = g;
                    gr[old][0] = fm_clampf(c01(IN(1, i)) + rnd2(&s->rng) * 0.02f, 0.0f, 1.0f) * len;
                    gr[old][1] = IN(0, i) * base * (1.0f + rnd2(&s->rng) * 0.004f);
                    gr[old][2] = 0.0f;
                    gr[old][3] = glen;
                    wait += gap * (0.75f + 0.5f * rnd1(&s->rng));
                }
                for (g = 0; g < 4; g++) {
                    float *q = gr[g], w;
                    if (q[3] <= 0.0f || q[2] >= q[3])
                        continue;
                    w = sin_t(0.5f * q[2] / q[3]);
                    y += smp_at(sm, q[0]) * w * w;
                    q[0] += q[1];
                    if (q[0] >= len)
                        q[0] -= len;
                    else if (q[0] < 0.0f)
                        q[0] += len;
                    q[2] += 1.0f;
                }
                o[i] = y * 0.7f;
            }
            st[0] = wait;
            break;
        }
        case NT_MODAL: {                 /* four two-pole modes, their ratios and ring by the material */
            static const float RAT[8][4] = {{1.0f, 2.756f, 5.404f, 8.933f},   /* a bar */
                                            {1.0f, 1.594f, 2.136f, 2.653f},   /* a plate */
                                            {0.5f, 1.0f, 1.19f, 1.5f},        /* a bell: hum, prime, tierce, quint */
                                            {1.0f, 2.32f, 4.25f, 6.63f},      /* glass */
                                            {1.0f, 3.91f, 8.97f, 15.1f},      /* wood */
                                            {1.0f, 2.0f, 3.0f, 4.0f},         /* a tube */
                                            {1.0f, 1.42f, 1.95f, 2.53f},      /* a gong */
                                            {1.0f, 2.01f, 3.03f, 4.06f}};     /* a string */
            float *e = s->ex[j], f0 = fm_fabsf(IN(1, 0)), mat = c01(IN(2, 0)) * 7.999f, c[4], r2[4], gn[4];
            int m = (int)mat, q;
            float t60 = 0.06f + 2.5f * (mat - (float)m) * (mat - (float)m) + (m == 2 || m == 6 ? 1.2f : 0.0f);
            for (q = 0; q < 4; q++) {
                float f = f0 * RAT[m][q], r;
                if (f >= SR * 0.45f) {
                    c[q] = r2[q] = gn[q] = 0.0f;
                    continue;
                }
                r = exp2_q(-9.9658f / ((t60 / (1.0f + 0.6f * (float)q)) * SR));
                c[q] = 2.0f * r * sin_t(f * ISR + 0.25f);
                r2[q] = r * r;
                gn[q] = (1.0f - r) * (q == 0 ? 2.0f : 1.4f / (float)(q + 1));
            }
            for (i = 0; i < n; i++) {
                float x = IN(0, i), y = 0.0f;
                for (q = 0; q < 4; q++) {
                    float v = c[q] * e[2 * q] - r2[q] * e[2 * q + 1] + x * gn[q];
                    e[2 * q + 1] = e[2 * q];
                    e[2 * q] = v;
                    y += v;
                }
                o[i] = y * 8.0f;
            }
            for (q = 0; q < 8; q++)
                e[q] = fm_flush(e[q]);
            break;
        }
        case NT_PLUCK: {                 /* a burst of noise into a line its period long, averaged as it goes round */
            int16_t *b = ndl == 0 ? dl0 : ndl == 1 ? dl1 : 0;
            uint32_t *w = &s->dw[ndl < 2 ? ndl : 0];
            float per, br = c01(IN(2, 0)), keep = 0.990f + 0.0095f * br, lpc = 0.25f + 0.7f * br, prev = st[0];
            float z = st[2];
            uint32_t burst = s->u[j];
            ndl++;
            if (!b) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            per = fm_clampf(SR / fm_maxf(fm_fabsf(IN(0, 0)), 20.0f), 2.0f, (float)(NODE_DELAY - 3u));
            if (st[3] == 0.0f) {         /* the voice's start: plucked */
                burst = (uint32_t)per;
                st[3] = 1.0f;
            }
            for (i = 0; i < n; i++) {
                float tg = IN(1, i), rp = (float)*w - per, fr, y;
                uint32_t r0;
                if (tg > 0.5f && prev <= 0.5f)
                    burst = (uint32_t)per;
                prev = tg;
                if (rp < 0.0f)
                    rp += (float)NODE_DELAY;
                r0 = (uint32_t)rp;
                fr = rp - (float)r0;
                y = ((float)b[r0 % NODE_DELAY] + ((float)b[(r0 + 1u) % NODE_DELAY] - (float)b[r0 % NODE_DELAY]) * fr) *
                    (1.0f / 8192.0f);
                z += (y - z) * lpc;
                y = z * keep;
                if (burst) {
                    y += rnd2(&s->rng) * 0.8f;
                    burst--;
                }
                b[*w] = (int16_t)(fm_clampf(y, -3.9f, 3.9f) * 8192.0f);
                *w = (*w + 1u) % NODE_DELAY;
                o[i] = y;
            }
            st[0] = prev;
            st[2] = fm_flush(z);
            s->u[j] = burst;
            break;
        }
        case NT_VOWEL: {                 /* three state-variable band passes at a vowel's formants, between two vowels */
            static const float VF[5][3] = {{800, 1150, 2900}, {400, 2000, 2550}, {300, 2300, 3000}, {450, 800, 2830},
                                           {325, 700, 2530}};
            static const float VG[5][3] = {{1.0f, 0.5f, 0.25f}, {1.0f, 0.35f, 0.3f}, {1.0f, 0.3f, 0.25f},
                                           {1.0f, 0.4f, 0.15f}, {1.0f, 0.2f, 0.1f}};
            float *e = s->ex[j], vw = c01(IN(1, 0)) * 3.999f, fr2, sh = exp2_q(fm_clampf(IN(2, 0), -1.0f, 1.0f)), f[3], g[3];
            int a = (int)vw, q;
            fr2 = vw - (float)a;
            for (q = 0; q < 3; q++) {
                float hz = fm_minf((VF[a][q] + (VF[a + 1][q] - VF[a][q]) * fr2) * sh, 5500.0f);
                f[q] = 2.0f * sin_t(hz * ISR * 0.5f);
                g[q] = VG[a][q] + (VG[a + 1][q] - VG[a][q]) * fr2;
            }
            for (i = 0; i < n; i++) {
                float x = IN(0, i), y = 0.0f;
                for (q = 0; q < 3; q++) {   /* low += f band; high = x - low - band/Q; band += f high */
                    float hi = x - e[2 * q] - 0.12f * e[2 * q + 1];
                    e[2 * q + 1] += f[q] * hi;
                    e[2 * q] += f[q] * e[2 * q + 1];
                    y += e[2 * q + 1] * g[q];
                }
                o[i] = y * 0.35f;
            }
            for (q = 0; q < 6; q++)
                e[q] = fm_flush(e[q]);
            break;
        }
        case NT_WTBL: {                  /* eight waves, morphed between two; WARP bends the phase */
            float ph = st[0], mo = c01(IN(1, 0)) * 6.999f, wp = 0.5f - c01(IN(2, 0)) * 0.45f, fr2;
            int a = (int)mo;
            fr2 = mo - (float)a;
            for (i = 0; i < n; i++) {
                float p2, x, y;
                uint32_t k0;
                ph += IN(0, i) * ISR;
                if (ph >= 1.0f || ph < 0.0f)
                    ph -= fm_floorf(ph);
                p2 = ph < wp ? ph * 0.5f / wp : 0.5f + (ph - wp) * 0.5f / (1.0f - wp);
                p2 *= (float)WT_N;
                k0 = (uint32_t)p2 & (WT_N - 1u);
                x = (float)wt[a][k0];
                y = (float)wt[a + 1][k0];
                o[i] = (x + (y - x) * fr2) * (1.0f / 127.0f);
            }
            st[0] = ph;
            break;
        }
        case NT_COMP: {                  /* a gate: a above b (a little hysteresis) */
            float on = st[0];
            for (i = 0; i < n; i++) {
                float a = IN(0, i), b2 = IN(1, i);
                on = a > b2 + 0.02f ? 1.0f : a < b2 - 0.02f ? 0.0f : on;
                o[i] = on;
            }
            st[0] = on;
            break;
        }
        case NT_COUNT: {                 /* a step at each rise of CLOCK, round STEPS; RESET to 0 */
            float prev = st[0], prr = st[1];
            uint32_t steps = 2u + (uint32_t)(c01(IN(1, 0)) * 14.0f), cnt = s->u[j] % steps;
            for (i = 0; i < n; i++) {
                float tg = IN(0, i), rs2 = IN(2, i);
                if (tg > 0.5f && prev <= 0.5f)
                    cnt = (cnt + 1u) % steps;
                if (rs2 > 0.5f && prr <= 0.5f)
                    cnt = 0;
                prev = tg;
                prr = rs2;
                o[i] = (float)cnt / (float)(steps - 1u);
            }
            st[0] = prev;
            st[1] = prr;
            s->u[j] = cnt;
            break;
        }
        case NT_SUPER: {                 /* five saws spread around FREQ; SHAPE turns them to pulse-saws (a saw cut by a
                                          * square) whose width wobbles, with one an octave down: the hoover. The CPU: each
                                          * saw's step a block's factor, the wobble's sine once a block (a line between) */
            static const float SPREAD[5] = {0.0f, -1.0f, 1.0f, -2.2f, 2.2f};
            float *e = s->ex[j], det = c01(IN(1, 0)) * 0.011f, sh = c01(IN(2, 0));
            float mx = c01((sh - 0.3f) * 2.5f), sub = c01((sh - 0.5f) * 2.0f) * 0.7f;
            float depth = 0.12f + 0.22f * sh, kf[5], w, dw;
            int q;
            for (q = 0; q < 7; q++)      /* (a box that was another kind: its state out of range) */
                if (!(e[q] >= 0.0f && e[q] < 1.0f))
                    e[q] = 0.0f;
            for (q = 0; q < 5; q++)
                kf[q] = (1.0f + SPREAD[q] * det) * ISR;
            w = 0.5f + depth * sin_t(e[5]);
            e[5] += 5.3f * ISR * (float)n;
            e[5] -= fm_floorf(e[5]);
            dw = (0.5f + depth * sin_t(e[5]) - w) / (float)n;
            for (i = 0; i < n; i++) {
                float f = fm_fabsf(IN(0, i)), y = 0.0f;
                for (q = 0; q < 5; q++) {
                    float dt = fm_minf(f * kf[q], 0.45f), ph = e[q] + dt, sw;
                    if (ph >= 1.0f)
                        ph -= 1.0f;
                    e[q] = ph;
                    sw = 2.0f * ph - 1.0f - blep(ph, dt);
                    y += mx > 0.0f && ph >= w ? sw - 2.0f * sw * mx : sw;
                }
                if (sub > 0.0f) {        /* the octave under: a pulse-saw too, its width the other way */
                    float dt = fm_minf(f * 0.5f * ISR, 0.45f), sw, ph = e[6] + dt;
                    if (ph >= 1.0f)
                        ph -= 1.0f;
                    e[6] = ph;
                    sw = 2.0f * ph - 1.0f - blep(ph, dt);
                    y += sub * 2.0f * sw * (ph < 1.0f - w ? 1.0f : -1.0f);
                }
                o[i] = y * 0.32f;
                w += dw;
            }
            break;
        }
        case NT_ORGAN: {                 /* drawbars on each note of a chord; a click as a key goes down */
            static const float CH[8][4] = {{1, 0, 0, 0}, {1, 2, 0, 0}, {1, 1.4983f, 2, 0}, {1, 1.1892f, 1.4983f, 0},
                                           {1, 1.2599f, 1.4983f, 0}, {1, 1.1892f, 1.4983f, 1.7818f},
                                           {1, 1.2599f, 1.4983f, 1.8877f}, {1, 1.3348f, 1.4983f, 2}};
            static const float H[8][3] = {{2, 4, 6}, {2, 4, 8}, {1, 2, 4}, {2, 3, 4},   /* in half the note: 1 a sub */
                                          {2, 6, 10}, {2, 4, 12}, {2, 8, 16}, {1, 2, 3}};
            static const float W[8][3] = {{1, .6f, .4f}, {1, .5f, .35f}, {.7f, 1, .5f}, {1, .5f, .5f},
                                          {1, .5f, .3f}, {1, .4f, .3f}, {1, .4f, .3f}, {.8f, 1, .5f}};
            float *e = s->ex[j], ck = st[2];
            int chd = (int)(c01(IN(1, 0)) * 7.999f), reg = (int)(c01(IN(2, 0)) * 7.999f), q, nn = 0;
            float norm;
            while (nn < 4 && CH[chd][nn] > 0.0f)
                nn++;
            norm = 0.55f / ((float)nn * (W[reg][0] + W[reg][1] + W[reg][2]) * 0.6f + 0.4f);
            if (c->gate > 0.5f && st[3] <= 0.5f)
                ck = 1.0f;               /* the key's click */
            st[3] = c->gate;
            for (i = 0; i < n; i++) {
                float f = fm_fabsf(IN(0, i)) * 0.5f * ISR, y = 0.0f;
                for (q = 0; q < nn; q++) {   /* (the drawbars from the table's nearest: the CPU) */
                    float ph = e[q] + f * CH[chd][q];
                    if (!(ph >= 0.0f && ph < 1.0f))
                        ph -= fm_floorf(ph);
                    e[q] = ph;
                    y += W[reg][0] * sin_n(ph * H[reg][0]) + W[reg][1] * sin_n(ph * H[reg][1]) +
                         W[reg][2] * sin_n(ph * H[reg][2]);
                }
                if (ck > 0.001f) {
                    y += rnd2(&s->rng) * ck * 0.8f;
                    ck *= 0.985f;
                }
                o[i] = y * norm;
            }
            st[2] = ck;
            break;
        }
        case NT_PIANO: {                 /* a chord struck: four partials a note, the high ones dying first; a hammer */
            static const float CH[8][4] = {{1, 0, 0, 0}, {1, 2, 0, 0}, {1, 1.4983f, 2, 0}, {1, 1.1892f, 1.4983f, 0},
                                           {1, 1.2599f, 1.4983f, 0}, {1, 1.1892f, 1.4983f, 2}, {1, 1.2599f, 1.4983f, 2},
                                           {1, 1.2599f, 1.4983f, 1.7818f}};
            static const float AMP[4] = {1.0f, 0.55f, 0.32f, 0.22f};
            float *e = s->ex[j], t = st[0], prev = st[1], hm = st[2], g[4], f0 = fm_fabsf(IN(0, 0));
            float br = 0.6f + 0.6f * c->vel, norm;
            int chd = (int)(c01(IN(2, 0)) * 7.999f), q, h, nn = 0;
            while (nn < 4 && CH[chd][nn] > 0.0f)
                nn++;
            norm = 0.5f / (float)nn;
            if (!s->u[j]) {              /* the voice's start: struck */
                t = 0.0f;
                hm = 1.0f;
                s->u[j] = 1;
            }
            for (i = 0; i < n; i++) {
                float tg = IN(1, i);
                if (tg > 0.5f && prev <= 0.5f) {
                    t = 0.0f;
                    hm = 1.0f;
                }
                prev = tg;
            }
            for (h = 0; h < 4; h++)       /* the partials' levels, once a block: higher, sooner gone */
                g[h] = AMP[h] * (h ? br : 1.0f) * exp2_q(-t * (0.9f + 2.4f * (float)h + f0 * 0.0016f * (float)(h + 1)));
            for (i = 0; i < n; i++) {
                float y = 0.0f, f = f0 * ISR;
                for (q = 0; q < nn; q++) {
                    float ph = e[q] + f * CH[chd][q];
                    ph -= fm_floorf(ph);
                    e[q] = ph;
                    {            /* the four partials from one sine and one cosine: sin 2x = 2sc, sin 3x = s(3 - 4s^2),
                                  * sin 4x = 4sc(1 - 2s^2) (two table reads instead of four) */
                        float sn = sin_t(ph), cs = sin_t(ph + 0.25f), s2 = sn * sn;
                        y += sn * (g[0] + g[2] * (3.0f - 4.0f * s2)) + sn * cs * (2.0f * g[1] + 4.0f * g[3] * (1.0f - 2.0f * s2));
                    }
                }
                if (hm > 0.001f) {        /* the hammer: a knock under it */
                    st[3] += (rnd2(&s->rng) - st[3]) * 0.3f;
                    y += st[3] * hm * 1.5f;
                    hm *= 0.993f;
                }
                o[i] = y * norm;
            }
            st[0] = t + (float)n * ISR;
            st[1] = prev;
            st[2] = hm;
            st[3] = fm_flush(st[3]);
            break;
        }
        case NT_VOX: {                   /* a voice: a buzz at PITCH (or a breath) through three formants that move
                                          * through a syllable's vowels; each rise of TRIG says the WORD again */
            enum { V_A, V_E, V_I, V_O, V_U, V_H, V_K };
            static const uint8_t SEG[8][4][2] = {{{V_H, 4}, {V_E, 11}, {V_I, 9}, {0, 0}},     /* hey */
                                                 {{V_O, 22}, {V_U, 6}, {0, 0}, {0, 0}},       /* oh */
                                                 {{V_I, 5}, {V_E, 9}, {V_A, 16}, {0, 0}},     /* yeah */
                                                 {{V_K, 2}, {V_O, 20}, {0, 0}, {0, 0}},       /* go */
                                                 {{V_I, 4}, {V_O, 18}, {0, 0}, {0, 0}},       /* yo */
                                                 {{V_U, 7}, {V_O, 16}, {0, 0}, {0, 0}},       /* woo */
                                                 {{V_A, 24}, {0, 0}, {0, 0}, {0, 0}},         /* ah */
                                                 {{V_H, 3}, {V_O, 20}, {0, 0}, {0, 0}}};      /* ho */
            static const float VF[5][3] = {{800, 1150, 2900}, {400, 2000, 2550}, {300, 2300, 3000}, {450, 800, 2830},
                                           {325, 700, 2530}};
            static const float VG[5][3] = {{1.0f, 0.5f, 0.25f}, {1.0f, 0.35f, 0.3f}, {1.0f, 0.3f, 0.25f},
                                           {1.0f, 0.4f, 0.15f}, {1.0f, 0.2f, 0.1f}};
            float *e = s->ex[j], t = st[0], prev = st[1], amp = e[7], ff[3], gg[3], f[3], at = 0.0f, ms, buzz, br;
            int wd = (int)(c01(IN(2, 0)) * 7.999f), sg = 0, q, v0, v1;
            float sfr = 0.0f, tot = 0.0f;
            if (!s->u[j]) {
                t = 0.0f;
                s->u[j] = 1;
            }
            for (i = 0; i < n; i++) {     /* a rise: the word from its start */
                float tg = IN(1, i);
                if (tg > 0.5f && prev <= 0.5f)
                    t = 0.0f;
                prev = tg;
            }
            ms = t * 100.0f;              /* in 10 ms */
            for (q = 0; q < 4 && SEG[wd][q][1]; q++) {
                if (ms >= tot && ms < tot + (float)SEG[wd][q][1]) {
                    sg = q;
                    sfr = (ms - tot) / (float)SEG[wd][q][1];
                }
                tot += (float)SEG[wd][q][1];
            }
            if (ms >= tot) {              /* said: the last vowel, fading */
                sg = q - 1;
                sfr = 1.0f;
            }
            v0 = SEG[wd][sg][0];
            v1 = sg + 1 < 4 && SEG[wd][sg + 1][1] ? SEG[wd][sg + 1][0] : v0;
            br = v0 >= V_H ? 1.0f : 0.0f;  /* a breath or a burst: noise, shaped as the vowel after it */
            if (v0 >= V_H)
                v0 = v1 < V_H ? v1 : V_E;
            if (v1 >= V_H)
                v1 = v0;
            {
                float gl = c01((sfr - 0.6f) * 2.5f);   /* the last of a segment glides to the next */
                for (q = 0; q < 3; q++) {
                    ff[q] = VF[v0][q] + (VF[v1][q] - VF[v0][q]) * gl;
                    gg[q] = VG[v0][q] + (VG[v1][q] - VG[v0][q]) * gl;
                    f[q] = 2.0f * sin_t(fm_minf(ff[q], 5000.0f) * ISR * 0.5f);
                }
            }
            if (ms < tot + 6.0f)
                at = SEG[wd][sg][0] == V_K ? 2.2f : 1.0f;
            buzz = br > 0.0f ? 0.15f : 1.0f;
            for (i = 0; i < n; i++) {
                float dt = fm_minf(fm_fabsf(IN(0, i)) * ISR, 0.45f), x, y = 0.0f;
                e[6] += dt;
                e[6] -= fm_floorf(e[6]);
                amp += (at - amp) * 0.004f;
                x = ((2.0f * e[6] - 1.0f - blep(e[6], dt)) * buzz + rnd2(&s->rng) * (br + 0.05f)) * amp;
                for (q = 0; q < 3; q++) {
                    float hi = x - e[2 * q] - 0.12f * e[2 * q + 1];
                    e[2 * q + 1] += f[q] * hi;
                    e[2 * q] += f[q] * e[2 * q + 1];
                    y += e[2 * q + 1] * gg[q];
                }
                o[i] = y * 0.4f;
            }
            for (q = 0; q < 6; q++)
                e[q] = fm_flush(e[q]);
            e[7] = fm_flush(amp);
            st[0] = t + (float)n * ISR;
            st[1] = prev;
            break;
        }
        case NT_BREAK: {                 /* a break in sixteen: each rise plays the slice the note names (C a 0, C# a
                                          * 1 ..), on through the next; CHOP sometimes repeats one, jumps, or turns it back */
            const smp_t *sm = smp_get(nd->rsv);
            float pos = st[0], prev = st[1], dir = st[2] != 0.0f ? st[2] : 1.0f, *e = s->ex[j];
            float rate, chop, sl, end;
            if (!sm) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            rate = sm->step * exp2_q((c01(IN(0, 0)) - 0.5f) * 2.0f);
            chop = c01(IN(2, 0));
            sl = (float)(sm->len / 16u);
            end = (float)(sm->len - 2u);
            for (i = 0; i < n; i++) {
                float tg = IN(1, i);
                if ((tg > 0.5f && prev <= 0.5f) || !s->u[j]) {
                    int32_t nt = (int32_t)(12.0f * fm_log2f(fm_maxf(c->note_hz, 8.0f) * (1.0f / 440.0f)) + 69.5f);
                    uint32_t k2 = (uint32_t)(nt & 15), r = xr(&s->rng) & 1023u;
                    if ((float)r < chop * 300.0f && s->u[j])
                        k2 = (uint32_t)e[1];               /* the one before, again */
                    else if ((float)r < chop * 450.0f)
                        k2 = xr(&s->rng) & 15u;            /* one anywhere */
                    dir = rnd1(&s->rng) < chop * 0.25f ? -1.0f : 1.0f;
                    pos = (float)k2 * sl + (dir < 0.0f ? sl - 2.0f : 0.0f);
                    e[1] = (float)k2;
                    e[0] = 0.0f;
                    s->u[j] = 1;
                }
                prev = tg;
                if (pos >= 0.0f && pos < end) {
                    o[i] = smp_at(sm, pos) * fm_minf(e[0] * (1.0f / 24.0f), 1.0f);
                    pos += dir * rate;
                    e[0] += 1.0f;
                } else
                    o[i] = 0.0f;
            }
            st[0] = pos;
            st[1] = prev;
            st[2] = dir;
            break;
        }
        /* ------------------------------------------------ Pd vanilla's own (phase 8) --- */
        case NT_SUB:
            for (i = 0; i < n; i++)
                o[i] = IN(0, i) - IN(1, i);
            break;
        case NT_DIV:
            for (i = 0; i < n; i++) {
                float b = IN(1, i);
                o[i] = fm_fabsf(b) > 0.001f ? fm_clampf(IN(0, i) / b, -4.0f, 4.0f) : 0.0f;
            }
            break;
        case NT_MIN:
        case NT_MAX:
            for (i = 0; i < n; i++)
                o[i] = ty == NT_MIN ? fm_minf(IN(0, i), IN(1, i)) : fm_maxf(IN(0, i), IN(1, i));
            break;
        case NT_CLIP:
            for (i = 0; i < n; i++) {
                float lo = IN(1, i), hi = IN(2, i);
                o[i] = lo < hi ? fm_clampf(IN(0, i), lo, hi) : fm_clampf(IN(0, i), hi, lo);
            }
            break;
        case NT_POW: {
            float e = exp2_q((c01(IN(1, 0)) - 0.5f) * 4.0f);
            for (i = 0; i < n; i++) {
                float x = IN(0, i), a = fm_fabsf(x);
                a = a > 1.0e-6f ? exp2_q(fm_clampf(e * fm_log2f(a), -60.0f, 3.0f)) : 0.0f;
                o[i] = x < 0.0f ? -a : a;
            }
            break;
        }
        case NT_EXP: {
            float k = 1.0f + 7.0f * c01(IN(1, 0));
            for (i = 0; i < n; i++)
                o[i] = exp2_q(fm_clampf(IN(0, i) * k, -24.0f, 2.0f));
            break;
        }
        case NT_LOG: {
            float k = 1.0f / (2.0f + 14.0f * c01(IN(1, 0)));
            for (i = 0; i < n; i++)
                o[i] = fm_log2f(fm_maxf(fm_fabsf(IN(0, i)), 1.0e-5f)) * k;
            break;
        }
        case NT_SQRT:
            for (i = 0; i < n; i++) {
                float x = IN(0, i), a = fm_sqrtf(fm_fabsf(x));
                o[i] = x < 0.0f ? -a : a;
            }
            break;
        case NT_COS: {
            float k = 1.0f + 7.0f * c01(IN(1, 0));
            for (i = 0; i < n; i++)
                o[i] = sin_t(IN(0, i) * k + 0.25f);
            break;
        }
        case NT_SIG:
            for (i = 0; i < n; i++)
                o[i] = IN(0, i);
            break;
        case NT_DBTORMS: {
            float range = 20.0f + 100.0f * c01(IN(1, 0));
            for (i = 0; i < n; i++)
                o[i] = exp2_q((c01(IN(0, i)) - 1.0f) * range * (1.0f / 6.0206f));
            break;
        }
        case NT_MODW: {
            float m = 0.05f + 1.95f * c01(IN(1, 0)), im = 1.0f / m;
            for (i = 0; i < n; i++) {
                float x = IN(0, i) * im;
                o[i] = (x - fm_floorf(x)) * 2.0f - 1.0f;
            }
            break;
        }
        case NT_SAMPH: {
            float h = st[0], prev = st[1];
            for (i = 0; i < n; i++) {
                float c2 = IN(1, i);
                if (c2 < prev)
                    h = IN(0, i);
                prev = c2;
                o[i] = h;
            }
            st[0] = h;
            st[1] = prev;
            break;
        }
        case NT_RPOLE: {
            float y = st[0], c2 = fm_clampf(IN(1, 0), -0.999f, 0.999f), g = 1.0f - fm_fabsf(c2);
            for (i = 0; i < n; i++)
                o[i] = y = IN(0, i) * g + c2 * y;
            st[0] = fm_flush(y);
            break;
        }
        case NT_RZERO: {
            float x1 = st[0], c2 = fm_clampf(IN(1, 0), -1.0f, 1.0f);
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                o[i] = (x - c2 * x1) * 0.5f;
                x1 = x;
            }
            st[0] = x1;
            break;
        }
        case NT_BIQUAD: {                /* the RBJ cookbook's; the kind in rsv */
            float w = 6.2831853f * fm_clampf(IN(1, 0), 16.0f, 18000.0f) * ISR, cs = fm_cosf(w), sn = fm_sinf(w);
            float q = 0.5f + 19.5f * c01(IN(2, 0)) * c01(IN(2, 0)), al = sn / (2.0f * q), b0, b1, b2, a0, a1, a2;
            float x1 = st[0], x2 = st[1], y1 = st[2], y2 = st[3];
            a0 = 1.0f + al;
            a1 = -2.0f * cs;
            a2 = 1.0f - al;
            switch (nd->rsv % NBIQ) {
            case 0: b1 = 1.0f - cs; b0 = b2 = b1 * 0.5f; break;                  /* low pass */
            case 1: b1 = -(1.0f + cs); b0 = b2 = -b1 * 0.5f; break;              /* high pass */
            case 2: b0 = al; b1 = 0.0f; b2 = -al; break;                         /* band pass */
            case 3: b0 = b2 = 1.0f; b1 = a1; break;                              /* notch */
            case 4: {                                                            /* a peak, +12 dB */
                float A = 1.9952623f;
                b0 = 1.0f + al * A;
                b1 = a1;
                b2 = 1.0f - al * A;
                a0 = 1.0f + al / A;
                a2 = 1.0f - al / A;
                break;
            }
            default: b0 = a2; b1 = a1; b2 = a0; break;                           /* all pass */
            }
            a0 = 1.0f / a0;
            b0 *= a0;
            b1 *= a0;
            b2 *= a0;
            a1 *= a0;
            a2 *= a0;
            for (i = 0; i < n; i++) {
                float x = IN(0, i), y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1;
                x1 = x;
                y2 = y1;
                y1 = y;
                o[i] = y;
            }
            st[0] = x1;
            st[1] = x2;
            st[2] = fm_flush(y1);
            st[3] = fm_flush(y2);
            break;
        }
        case NT_BOB: {                   /* four one-poles, the last fed back through a tanh */
            float g = fm_tanf(3.14159265f * fm_clampf(IN(1, 0), 16.0f, 16000.0f) * ISR), G = g / (1.0f + g);
            float k = 4.2f * c01(IN(2, 0)), *e = s->ex[j];
            int q;
            for (i = 0; i < n; i++) {
                float x = tanh_q(IN(0, i) - k * e[4]);
                for (q = 0; q < 4; q++) {
                    float v = (x - e[q]) * G, y = v + e[q];
                    e[q] = y + v;
                    x = y;
                }
                e[4] = x;
                o[i] = x * (1.0f + 0.5f * k);
            }
            for (q = 0; q < 5; q++)
                e[q] = fm_flush(e[q]);
            break;
        }
        case NT_SLOP: {
            float y = st[0], cf = 1.0f - fm_expf(-6.2831853f * fm_clampf(IN(1, 0), 5.0f, 20000.0f) * ISR);
            float lim = 0.0005f * exp2_q(c01(IN(2, 0)) * 10.0f);
            for (i = 0; i < n; i++) {
                y += fm_clampf((IN(0, i) - y) * cf, -lim, lim);
                o[i] = y;
            }
            st[0] = fm_flush(y);
            break;
        }
        case NT_CPOLE: {                 /* y = x + r e^(iw) y: rings at the frequency */
            float w = 6.2831853f * fm_clampf(IN(1, 0), 16.0f, 18000.0f) * ISR, r = 0.9f + 0.0999f * c01(IN(2, 0));
            float cr = r * fm_cosf(w), ci = r * fm_sinf(w), re = st[0], im = st[1], g = (1.0f - r) * 2.0f;
            for (i = 0; i < n; i++) {
                float x = IN(0, i) * g, nr = x + cr * re - ci * im;
                im = ci * re + cr * im;
                re = nr;
                o[i] = re;
            }
            st[0] = fm_flush(re);
            st[1] = fm_flush(im);
            break;
        }
        case NT_ALLPASS: {               /* four first-order allpasses, the last fed back: a phaser's notches */
            float t = fm_tanf(3.14159265f * fm_clampf(IN(1, 0), 30.0f, 16000.0f) * ISR), a = (t - 1.0f) / (t + 1.0f);
            float fb = fm_clampf(IN(2, 0), -0.95f, 0.95f), *e = s->ex[j], last = st[0];
            int q;
            for (i = 0; i < n; i++) {
                float x = IN(0, i) + fb * last;
                for (q = 0; q < 4; q++) {
                    float y = a * x + e[q * 2] - a * e[q * 2 + 1];
                    e[q * 2] = x;
                    e[q * 2 + 1] = y;
                    x = y;
                }
                last = x;
                o[i] = x;
            }
            for (q = 0; q < 8; q++)
                e[q] = fm_flush(e[q]);
            st[0] = fm_flush(last);
            break;
        }
        case NT_VD: {                    /* a delay line read anywhere, the time moving sample by sample */
            int16_t *b = ndl == 0 ? dl0 : ndl == 1 ? dl1 : 0;
            uint32_t *w = &s->dw[ndl < 2 ? ndl : 0];
            ndl++;
            if (!b) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            for (i = 0; i < n; i++) {
                float d = fm_clampf(IN(1, i) * SR, 1.0f, (float)(NODE_DELAY - 3u)), rp = (float)*w - d, fr, y;
                uint32_t r0;
                if (rp < 0.0f)
                    rp += (float)NODE_DELAY;
                r0 = (uint32_t)rp;
                fr = rp - (float)r0;
                y = ((float)b[r0 % NODE_DELAY] + ((float)b[(r0 + 1u) % NODE_DELAY] - (float)b[r0 % NODE_DELAY]) * fr) *
                    (1.0f / 8192.0f);
                b[*w] = (int16_t)(fm_clampf(IN(0, i) + fm_clampf(IN(2, i), -0.98f, 0.98f) * y, -3.9f, 3.9f) * 8192.0f);
                *w = (*w + 1u) % NODE_DELAY;
                o[i] = y;
            }
            break;
        }
        case NT_LINE: {                  /* st: where, the target, the step, the frames left */
            float y = st[0], tg = st[1], stp = st[2], left = st[3], x = IN(0, 0);
            if (fm_fabsf(x - tg) > 0.0005f) {
                tg = x;
                left = fm_maxf(IN(1, 0) * SR, 1.0f);
                stp = (tg - y) / left;
            }
            for (i = 0; i < n; i++) {
                if (left > 0.0f) {
                    y += stp;
                    left -= 1.0f;
                    if (left <= 0.0f)
                        y = tg;
                }
                o[i] = y;
            }
            st[0] = y;
            st[1] = tg;
            st[2] = stp;
            st[3] = left;
            break;
        }
        case NT_VLINE: {                 /* up over TIME, down over TIME x FALL */
            float y = st[0], prev = st[1], up = ISR / fm_maxf(IN(1, 0), 0.0005f);
            float dn = up / (0.1f + 3.9f * c01(IN(2, 0)));
            uint32_t rising = s->u[j];
            for (i = 0; i < n; i++) {
                float tg = IN(0, i);
                if (tg > 0.5f && prev <= 0.5f)
                    rising = 1;
                prev = tg;
                if (rising) {
                    y += up;
                    if (y >= 1.0f) {
                        y = 1.0f;
                        rising = 0;
                    }
                } else
                    y = fm_maxf(y - dn, 0.0f);
                o[i] = y;
            }
            st[0] = y;
            st[1] = prev;
            s->u[j] = rising;
            break;
        }
        case NT_THRESH: {
            float hi = IN(1, 0), lo = hi - 0.5f * c01(IN(2, 0)) - 0.001f, y = st[0];
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                if (x > hi)
                    y = 1.0f;
                else if (x < lo)
                    y = 0.0f;
                o[i] = y;
            }
            st[0] = y;
            break;
        }
        case NT_ENVF: {
            float z = st[0], cf = 1.0f - fm_expf(-ISR / fm_maxf(IN(1, 0), 0.001f)), y = fm_sqrtf(z);
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                z += (x * x - z) * cf;
                o[i] = y;
            }
            st[0] = fm_flush(z);
            y = fm_sqrtf(z);
            for (i = 0; i < n; i++)      /* the level at the block's end, eased in over the block */
                o[i] += (y - o[i]) * (float)(i + 1u) / (float)n;
            break;
        }
        case NT_BONK: {                  /* a fast follower over a slow one: an attack; then WAIT before the next */
            float fa = st[0], sl = st[1], hold = st[2], wait = st[3], ratio2 = 1.3f + 3.0f * (1.0f - c01(IN(1, 0)));
            float waitn = fm_maxf(IN(2, 0), 0.01f) * SR;
            for (i = 0; i < n; i++) {
                float a = fm_fabsf(IN(0, i));
                fa += (a - fa) * 0.05f;
                sl += (a - sl) * 0.0005f;
                if (wait > 0.0f)
                    wait -= 1.0f;
                else if (fa > sl * ratio2 && fa > 0.02f) {
                    hold = 220.0f;
                    wait = waitn;
                }
                o[i] = hold > 0.0f ? 1.0f : 0.0f;
                if (hold > 0.0f)
                    hold -= 1.0f;
            }
            st[0] = fm_flush(fa);
            st[1] = fm_flush(sl);
            st[2] = hold;
            st[3] = wait;
            break;
        }
        case NT_METRO: {
            float ph = st[0], w = 0.02f + 0.96f * c01(IN(1, 0));
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                ph -= fm_floorf(ph);
                o[i] = ph < w ? 1.0f : 0.0f;
            }
            st[0] = ph;
            break;
        }
        case NT_RANDOM:
        case NT_DRUNK: {
            float y = st[0], prev = st[1], k = c01(IN(1, 0));
            for (i = 0; i < n; i++) {
                float tg = IN(0, i);
                if (tg > 0.5f && prev <= 0.5f) {
                    if (ty == NT_RANDOM) {
                        y = rnd1(&s->rng);
                        if (k > 0.02f) {         /* in steps: 2 .. 16 of them */
                            float nst = 2.0f + fm_floorf(k * 14.0f);
                            y = fm_floorf(y * nst) / (nst - 1.0f);
                        }
                        y = 2.0f * y - 1.0f;
                    } else {
                        y += rnd2(&s->rng) * (0.02f + 0.5f * k);
                        if (y > 1.0f || y < -1.0f)
                            y = y > 1.0f ? 2.0f - y : -2.0f - y;
                    }
                }
                prev = tg;
                o[i] = y;
            }
            st[0] = y;
            st[1] = prev;
            break;
        }
        case NT_TDEL: {                  /* st: the frames to the pulse, the pulse left, the last trigger */
            float left = st[0], pulse = st[1], prev = st[2], d = fm_maxf(IN(1, 0) * SR, 1.0f);
            for (i = 0; i < n; i++) {
                float tg = IN(0, i);
                if (tg > 0.5f && prev <= 0.5f && left <= 0.0f)   /* (a rise while one waits is let go) */
                    left = d;
                prev = tg;
                if (left > 0.0f) {
                    left -= 1.0f;
                    if (left <= 0.0f)
                        pulse = 220.0f;
                }
                o[i] = pulse > 0.0f ? 1.0f : 0.0f;
                if (pulse > 0.0f)
                    pulse -= 1.0f;
            }
            st[0] = left;
            st[1] = pulse;
            st[2] = prev;
            break;
        }
        case NT_SPIGOT: {
            float g = st[0];
            for (i = 0; i < n; i++) {
                g += ((IN(1, i) > 0.5f ? 1.0f : 0.0f) - g) * 0.01f;
                o[i] = IN(0, i) * g;
            }
            st[0] = g;
            break;
        }
        case NT_TABREAD: {
            const smp_t *sm = smp_get(nd->rsv);
            float span;
            if (!sm) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            span = (0.02f + 0.98f * c01(IN(1, 0))) * (float)(sm->len - 2u);
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                x -= fm_floorf(x);
                o[i] = smp_at(sm, x * span);
            }
            break;
        }
        case NT_TABOSC: {                /* 1024 frames from WHERE, played round as one cycle */
            const smp_t *sm = smp_get(nd->rsv);
            float ph = st[0], at, wl;
            if (!sm || sm->len < 64u) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            wl = fm_minf(1024.0f, (float)(sm->len - 2u));
            at = c01(IN(1, 0)) * ((float)(sm->len - 2u) - wl);
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                ph -= fm_floorf(ph);
                o[i] = smp_at(sm, at + ph * wl);
            }
            st[0] = ph;
            break;
        }
        case NT_LRSHIFT: {               /* the last eight inputs in ex */
            float *e = s->ex[j], mix = IN(2, 0);
            uint32_t sh = 1u + (uint32_t)(c01(IN(1, 0)) * 7.0f), q, at = s->u[j];
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                q = (at + 8u - sh) & 7u;
                o[i] = x + mix * e[q];
                e[at] = x;
                at = (at + 1u) & 7u;
            }
            s->u[j] = at;
            break;
        }
        case NT_SIGMUND: {               /* rising zero crossings counted against time, smoothed: Hz */
            float hz = st[0], since = st[1], prev = st[2], lp = st[3], sm2 = 0.02f + 0.9f * (1.0f - c01(IN(1, 0)));
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                lp += (x - lp) * 0.3f;
                since += 1.0f;
                if (lp > 0.0f && prev <= 0.0f && since > 20.0f) {
                    hz += (SR / since - hz) * sm2;
                    since = 0.0f;
                }
                prev = lp;
                if (since > 4410.0f)     /* nothing heard for a tenth of a second */
                    hz *= 0.999f;
                o[i] = hz;
            }
            st[0] = fm_flush(hz);
            st[1] = fm_minf(since, 44100.0f);
            st[2] = prev;
            st[3] = fm_flush(lp);
            break;
        }
        case NT_FEXPR: {                 /* y from x, a, b and y's last two (st 0, 1): eight recursions */
            float y1 = st[0], y2 = st[1], y;
            int f = nd->rsv % NFEXPR;
            for (i = 0; i < n; i++) {
                float x = IN(0, i), a = IN(1, i), b = IN(2, i);
                switch (f) {
                case 0: y = x + a * y1 + b * y2; break;                           /* a two-pole, raw */
                case 1: y = sin_t(x + a * y1 * 0.5f + b * 0.25f); break;          /* a sine fed by itself */
                case 2: y = tanh_q(x * (1.0f + 4.0f * a) + y1 * b * 1.5f); break; /* a hot loop */
                case 3: y = x * y1 + a; break;                                     /* a multiplying loop */
                case 4: y = y1 + (x - y1) * c01(0.5f + 0.5f * a) - b * 0.1f * y2; break;
                case 5: y = x > y1 ? x : y1 * (0.999f - 0.01f * c01(a)) - 0.001f * b; break;   /* a peak keeper */
                case 6: y = fm_fabsf(x - y1) * (1.0f + a) - 0.5f + b * y2; break;  /* a folding difference */
                default: y = x - y1 * y1 * (0.5f + a) + b * 0.25f; break;          /* a squaring map */
                }
                y = fm_clampf(y, -4.0f, 4.0f);
                y2 = y1;
                y1 = y;
                o[i] = y;
            }
            st[0] = fm_flush(y1);
            st[1] = fm_flush(y2);
            break;
        }
        case NT_FTOM:
            for (i = 0; i < n; i++)
                o[i] = fm_log2f(fm_maxf(fm_fabsf(IN(0, i)), 1.0f) * (1.0f / 261.6256f));
            break;
        case NT_SEL: {
            float v = IN(1, 0), wd = 0.01f + 0.5f * c01(IN(2, 0));
            for (i = 0; i < n; i++)
                o[i] = fm_fabsf(IN(0, i) - v) < wd ? 1.0f : 0.0f;
            break;
        }
        case NT_MOSES:
            for (i = 0; i < n; i++) {
                float x = IN(0, i);
                o[i] = x < IN(1, i) ? x : 0.0f;
            }
            break;
        case NT_PAF: {                   /* a bell once a period (exp of -sin^2) carrying the two harmonics either side of
                                          * CENTRE, crossfaded: the formant glides between them, the phases aligned */
            float ph = st[0], f0 = fm_maxf(fm_fabsf(IN(0, 0)), 1.0f), k = fm_clampf(IN(1, 0) / f0, 0.0f, 60.0f);
            float fl = fm_floorf(k), fr = k - fl, bw = 1.0f + 12.0f * c01(IN(2, 0)), b2 = bw * bw * 1.442695f;
            for (i = 0; i < n; i++) {
                float sn, g, c1, c2;
                ph += IN(0, i) * ISR;
                ph -= fm_floorf(ph);
                sn = sin_t(ph * 0.5f);
                g = exp2_q(fm_maxf(-b2 * sn * sn, -100.0f));
                c1 = sin_t(fl * ph + 0.25f);
                c2 = sin_t((fl + 1.0f) * ph + 0.25f);
                o[i] = g * (c1 + (c2 - c1) * fr);
            }
            st[0] = ph;
            break;
        }
        case NT_FSHIFT: {                /* hilbert~ (Pd's: two pairs of allpass biquads, 90 degrees apart from 60 Hz to
                                          * 15 kHz), then a complex sine: up, down, or both */
            float *e = s->ex[j], ph = st[0], dir = fm_clampf(IN(2, 0), -1.0f, 1.0f);
            for (i = 0; i < n; i++) {
                float x = IN(0, i), a, q;
                a = ap2(e + 0, 1.94632f, -0.94657f, x);
                a = ap2(e + 2, 0.83774f, -0.06338f, a);
                q = ap2(e + 4, -0.02569f, 0.260502f, x);
                q = ap2(e + 6, 1.8685f, -0.870686f, q);
                ph += IN(1, i) * ISR;
                ph -= fm_floorf(ph);
                o[i] = q * sin_t(ph + 0.25f) - dir * a * sin_t(ph);
            }
            for (k = 0; k < 8; k++)
                e[k] = fm_flush(e[k]);
            st[0] = ph;
            break;
        }
        case NT_BLOW: {                  /* a reed on a bore (a closed tube: the line half the period, inverted at the
                                          * bell): the breath against what comes back, the reed letting it through */
            int16_t *b = ndl == 0 ? dl0 : ndl == 1 ? dl1 : 0;
            uint32_t *w = &s->dw[ndl < 2 ? ndl : 0];
            float tone = c01(IN(2, 0)), x1 = st[0], per, lpa = 0.4f + 0.4f * tone, ns = 0.03f + 0.27f * tone;
            ndl++;
            if (!b) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            per = fm_clampf(SR / fm_maxf(fm_fabsf(IN(0, 0)), 20.0f) * 0.5f - 1.5f, 2.0f, (float)(NODE_DELAY - 3u));
            for (i = 0; i < n; i++) {
                float br = c01(IN(1, i)), rp = (float)*w - per, fr, y, lp, pd, rd;
                uint32_t r0;
                br = fm_minf(br * 6.0f, 0.6f) + 0.38f * br;   /* (the reed speaks from 0.6 to 1: any breath past a
                                                               * whisper is in it) */
                br += br * ns * rnd2(&s->rng);
                if (rp < 0.0f)
                    rp += (float)NODE_DELAY;
                r0 = (uint32_t)rp;
                fr = rp - (float)r0;
                y = ((float)b[r0 % NODE_DELAY] + ((float)b[(r0 + 1u) % NODE_DELAY] - (float)b[r0 % NODE_DELAY]) * fr) *
                    (1.0f / 8192.0f);
                lp = lpa * y + (1.0f - lpa) * x1;   /* the bell's loss: a one-zero low pass */
                x1 = y;
                pd = -0.95f * lp - br;
                rd = fm_clampf(0.7f - 0.3f * pd, -1.0f, 1.0f);
                b[*w] = (int16_t)(fm_clampf(br + pd * rd, -3.9f, 3.9f) * 8192.0f);
                *w = (*w + 1u) % NODE_DELAY;
                o[i] = y;
            }
            st[0] = fm_flush(x1);
            break;
        }
        case NT_PSHIFT: {                /* two taps sliding through a window of the line, each faded by sin^2 (they add
                                          * to one): the pitch moved, the time kept */
            int16_t *b = ndl == 0 ? dl0 : ndl == 1 ? dl1 : 0;
            uint32_t *w = &s->dw[ndl < 2 ? ndl : 0];
            float ph = st[0], win = fm_clampf(IN(2, 0), 0.004f, 0.044f) * SR;
            float rate = (1.0f - exp2_q(fm_clampf(IN(1, 0), -2.0f, 2.0f))) / win;
            ndl++;
            if (!b) {
                for (i = 0; i < n; i++)
                    o[i] = 0.0f;
                break;
            }
            for (i = 0; i < n; i++) {
                float y = 0.0f, p2;
                int t2;
                ph += rate;
                ph -= fm_floorf(ph);
                for (t2 = 0; t2 < 2; t2++) {
                    float pp = t2 ? ph + 0.5f - fm_floorf(ph + 0.5f) : ph, rp = (float)*w - (pp * win + 1.0f), fr, g;
                    uint32_t r0;
                    if (rp < 0.0f)
                        rp += (float)NODE_DELAY;
                    r0 = (uint32_t)rp;
                    fr = rp - (float)r0;
                    g = sin_t(pp * 0.5f);
                    y += g * g * ((float)b[r0 % NODE_DELAY] +
                                  ((float)b[(r0 + 1u) % NODE_DELAY] - (float)b[r0 % NODE_DELAY]) * fr) * (1.0f / 8192.0f);
                }
                p2 = IN(0, i);
                b[*w] = (int16_t)(fm_clampf(p2, -3.9f, 3.9f) * 8192.0f);
                *w = (*w + 1u) % NODE_DELAY;
                o[i] = y;
            }
            st[0] = ph;
            break;
        }
        case NT_HENON: {                 /* x' = 1 - a x^2 + y, y' = b x, a step at each tick of the clock */
            float x = st[0], y = st[1], ph = st[2], a = 1.05f + 0.35f * c01(IN(1, 0)), bb = 0.15f + 0.2f * c01(IN(2, 0));
            if (x == 0.0f && y == 0.0f)
                x = 0.1f;
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                if (ph >= 1.0f) {
                    float nx = 1.0f - a * x * x + y;
                    ph -= fm_floorf(ph);
                    y = bb * x;
                    x = nx;
                    if (!(fm_fabsf(x) < 3.0f)) {   /* (escaped: back in) */
                        x = 0.1f;
                        y = 0.0f;
                    }
                }
                o[i] = (x - 0.25f) * 0.6f;
            }
            st[0] = x;
            st[1] = y;
            st[2] = ph;
            break;
        }
        /* ---- phase 11, in SuperCollider's manner (our own code, from the ideas) ---- */
        case NT_GENDY: {                 /* six breakpoints, joined by lines; at each, its height and its share of the
                                          * period take a random step, kept inside by mirrors. e: the heights;
                                          * u: the shares (5 bits each, bit 31: started); st: 0 where in the segment,
                                          * 1 which, 2 the step a sample */
            float *e = s->ex[j], ph = st[0], inc = st[2], aw = c01(IN(1, 0)) * 0.35f, tw = c01(IN(2, 0)) * 12.0f;
            uint32_t du = s->u[j];
            int seg = (int)st[1] % 6, q;
            if (!(du >> 31)) {
                for (q = 0; q < 6; q++)
                    e[q] = rnd2(&s->rng) * 0.8f;
                du = (xr(&s->rng) & 0x3FFFFFFFu) | 0x80000000u;
                inc = 0.0f;
            }
            for (i = 0; i < n; i++) {
                if (inc <= 0.0f || ph >= 1.0f) {
                    float a, sum = 0.0f, hz = fm_clampf(fm_fabsf(IN(0, i)), 1.0f, 6000.0f);
                    int d;
                    if (inc > 0.0f) {
                        ph -= 1.0f;
                        seg = seg == 5 ? 0 : seg + 1;
                    } else
                        ph = 0.0f;
                    a = e[seg] + rnd2(&s->rng) * aw;
                    e[seg] = a > 1.0f ? 2.0f - a : a < -1.0f ? -2.0f - a : a;
                    d = (int)(du >> (seg * 5) & 31u) + (int)(rnd2(&s->rng) * tw);
                    d = d < 0 ? -d : d > 31 ? 62 - d : d;
                    d = d < 0 ? 0 : d > 31 ? 31 : d;
                    du = (du & ~(31u << (seg * 5))) | (uint32_t)d << (seg * 5);
                    for (q = 0; q < 6; q++)
                        sum += 0.5f + (float)(du >> (q * 5) & 31u) * (1.0f / 31.0f);
                    inc = hz * ISR * sum / (0.5f + (float)d * (1.0f / 31.0f));
                    if (ph >= 1.0f)
                        ph = 0.0f;
                }
                {
                    float a0 = e[seg], a1 = e[seg == 5 ? 0 : seg + 1];
                    o[i] = (a0 + (a1 - a0) * ph) * 0.8f;
                }
                ph += inc;
            }
            st[0] = ph;
            st[1] = (float)seg;
            st[2] = inc;
            s->u[j] = du;
            break;
        }
        case NT_MAPS: {                  /* a chaotic map, a step at each tick of its clock (held between). st: 0 x,
                                          * 1 y, 2 the clock's phase */
            float x = st[0], y = st[1], ph = st[2], a = c01(IN(1, 0)), bb = c01(IN(2, 0));
            int kind = g[j].rsv % NMAPS;
            if (x == 0.0f && y == 0.0f)
                x = 0.31f, y = 0.17f;
            for (i = 0; i < n; i++) {
                ph += IN(0, i) * ISR;
                if (ph >= 1.0f) {
                    float nx;
                    ph -= fm_floorf(ph);
                    switch (kind) {
                    case 0: {            /* latoocarfian: x' = sin(b y) + c sin(b x), y' = sin(a x) + d sin(a y) */
                        float pa = 0.5f + 2.5f * a, pb = 0.5f + 2.5f * bb;
                        nx = fm_sinf(pb * y) + 0.5f * fm_sinf(pb * x);
                        y = fm_sinf(pa * x) + 0.5f * fm_sinf(pa * y);
                        x = nx;
                        break;
                    }
                    case 1:              /* standard: p' = p + k sin x, x' = x + p' (both round 2 pi) */
                        y += (0.6f + 3.4f * a) * fm_sinf(x);
                        y -= fm_floorf(y * 0.15915494f) * 6.2831853f;
                        x += y + bb * 0.3f;
                        x -= fm_floorf(x * 0.15915494f) * 6.2831853f;
                        break;
                    case 2:              /* gingerbread man: x' = 1 - y + |x|, y' = x */
                        nx = 1.0f - y + fm_fabsf(x) * (0.9f + 0.2f * a);
                        y = x + (bb - 0.5f) * 0.1f;
                        x = nx;
                        break;
                    case 3:              /* cusp: x' = a - b sqrt|x| */
                        x = (0.9f + 0.2f * a) - (1.6f + 0.4f * bb) * fm_sqrtf(fm_fabsf(x));
                        break;
                    default:             /* crackle: y0 = |p y1 - y2 - 0.05| */
                        nx = fm_fabsf((1.5f + 0.49f * a) * x - y - 0.05f);
                        y = x;
                        x = nx;
                        break;
                    }
                    if (!(fm_fabsf(x) < 50.0f && fm_fabsf(y) < 50.0f))   /* (escaped: back in) */
                        x = 0.31f, y = 0.17f;
                }
                o[i] = kind == 1 ? (x * 0.31830989f - 1.0f) * 0.7f : kind == 2 ? (x - 1.5f) * 0.18f
                     : kind == 4 ? x * 1.2f - 0.6f : x * 0.45f;
            }
            st[0] = x;
            st[1] = y;
            st[2] = ph;
            break;
        }
        case NT_RINGZ: {                 /* a two-pole resonance, its ring the decay asked (to -60 dB) */
            float f = fm_clampf(fm_fabsf(IN(1, 0)), 10.0f, SR * 0.45f), w = f * ISR;
            float r = exp2_q(-9.9658f * ISR / fm_maxf(IN(2, 0), 0.002f)), c = 2.0f * r * sin_t(w + 0.25f), r2 = r * r;
            float gn = 0.4f * sin_t(w) + (1.0f - r), y1 = st[0], y2 = st[1];
            for (i = 0; i < n; i++) {
                float y = c * y1 - r2 * y2 + IN(0, i) * gn;
                y2 = y1;
                y1 = y;
                y = fm_clampf(y, -1.5f, 1.5f);
                o[i] = y - y * y * y * (1.0f / 6.75f);
            }
            st[0] = fm_flush(y1);
            st[1] = fm_flush(y2);
            break;
        }
        case NT_BLIP: {                  /* N equal cosines, summed in one division (Dirichlet), no aliasing */
            float ph = st[0], f = fm_clampf(fm_fabsf(IN(0, 0)), 1.0f, SR * 0.45f);
            float nh = fm_minf(1.0f + c01(IN(1, 0)) * 63.0f, SR * 0.45f / f), inv;
            nh = fm_floorf(nh < 1.0f ? 1.0f : nh);
            inv = 1.0f / nh;
            for (i = 0; i < n; i++) {
                float den = sin_t(ph * 0.5f), y;
                y = fm_fabsf(den) < 1.0e-4f ? nh : sin_t((nh + 0.5f) * ph) / (2.0f * den) - 0.5f;
                o[i] = y * inv * 0.9f;
                ph += fm_fabsf(IN(0, i)) * ISR;
                ph -= ph >= 1.0f ? 1.0f : 0.0f;
            }
            st[0] = ph;
            break;
        }
        case NT_FORMANT: {               /* each period, a grain of sine at the formant under a raised cosine as long as
                                          * the width allows */
            float ph = st[0], f0 = fm_clampf(fm_fabsf(IN(0, 0)), 1.0f, 4000.0f), ff = fm_fabsf(IN(1, 0));
            float bw = fm_maxf(fm_fabsf(IN(2, 0)), f0), rw = f0 / bw, rf = ff / f0;
            for (i = 0; i < n; i++) {
                float wp = ph * rw * (1.0f / 1.0f), g = 0.0f;
                if (wp < 1.0f) {
                    g = sin_t(wp * 0.5f);
                    g *= g;
                }
                o[i] = sin_t(ph * rf) * g;
                ph += f0 * ISR;
                ph -= ph >= 1.0f ? 1.0f : 0.0f;
            }
            st[0] = ph;
            break;
        }
        case NT_LFNOISE: {               /* random values at freq: held, or joined by lines, or by curves. st: 0 phase,
                                          * 1 the last value, 2 the next */
            float ph = st[0], a = st[1], b = st[2], dp = c01(IN(1, 0)) * 2.0f;
            int kind = g[j].rsv % NLFN;
            if (a == 0.0f && b == 0.0f)
                b = rnd2(&s->rng);
            for (i = 0; i < n; i++) {
                float t;
                ph += fm_fabsf(IN(0, i)) * ISR;
                if (ph >= 1.0f) {
                    ph -= fm_floorf(ph);
                    a = b;
                    b = rnd2(&s->rng);
                }
                t = kind == 0 ? 0.0f : kind == 1 ? ph : ph * ph * (3.0f - 2.0f * ph);
                o[i] = (kind == 0 ? b : a + (b - a) * t) * dp;
            }
            st[0] = ph;
            st[1] = a;
            st[2] = b;
            break;
        }
        /* ---- the tape boxes (an FX circuit's): each records its inlet at half rate into its share of the tape and
         * plays it back in its own way; with no tape (in a voice) or too small a share they pass the input */
        case NT_REVERSE: case NT_SHATTER: case NT_GLITCH: case NT_MELT: {
            float *e = s->ex[j];
            uint32_t L = tlen, base = tbase + (uint32_t)ntp * tlen, *w = &s->u[j];
            int16_t *b = c->tape && L >= 256u ? c->tape + base : 0;
            ntp++;
            if (!b) {
                for (i = 0; i < n; i++)
                    o[i] = IN(0, i);
                break;
            }
            if (*w >= L)
                *w = 0;
            /* what moves slowly, once a block: SHATTER's jump and glide, MELT's drunk walks, filter and bits */
            float sh_ratio = 1.0f, sh_win = 1.0f, sh_iw = 1.0f, ml_wow = 0.0f, ml_loss = 0.0f, ml_cf = 0.0f, ml_q = 1.0f,
                  ml_iq = 1.0f, ml_dd = 0.0f, ml_fl = 0.0f, ml_fd = 0.0f;
            if (ty == NT_SHATTER) {      /* e: 0 now (semitones), 1 where to, 2 glide */
                float rng = c01(IN(1, 0)) * 24.0f, rate = fm_fabsf(IN(2, 0));
                if (rnd1(&s->rng) < rate * (float)n * ISR) {   /* a jump */
                    float r = rnd1(&s->rng), sgn = rnd1(&s->rng) < 0.5f ? -1.0f : 1.0f, to;
                    if (r < 0.4f && rng >= 12.0f)
                        to = sgn * (rng >= 24.0f && rnd1(&s->rng) < 0.5f ? 24.0f : 12.0f);
                    else if (r < 0.65f && rng >= 7.0f)
                        to = sgn * 7.0f;
                    else
                        to = fm_floorf((rnd1(&s->rng) * 2.0f - 1.0f) * rng + 0.5f);
                    if (rng > 20.0f && rnd1(&s->rng) < 0.12f)
                        to = -24.0f;     /* the robot's drop */
                    e[1] = to;
                    e[2] = rnd1(&s->rng) < 0.5f ? 1.0f : 0.012f + rnd1(&s->rng) * 0.1f;   /* a step, or a glide */
                }
                e[0] += (e[1] - e[0]) * e[2];
                sh_ratio = exp2_q(e[0] * (1.0f / 12.0f));
                sh_win = fm_minf(1100.0f, (float)L * 0.45f);
                sh_iw = (1.0f - sh_ratio) * 0.5f / sh_win;
            } else if (ty == NT_MELT) {  /* e: 0 the drunk wow, 1 the flutter's phase, 2 the dropout's gain, 3 the
                                          * sagging filter, 4 another drunk (the filter's), 5 the wow a block ago */
                float cf;
                ml_wow = c01(IN(1, 0));
                ml_loss = c01(IN(2, 0));
                e[5] = e[0];
                e[0] = fm_clampf(e[0] + rnd2(&s->rng) * 0.011f - e[0] * 0.0006f, -1.0f, 1.0f);
                e[4] = fm_clampf(e[4] + rnd2(&s->rng) * 0.0057f, 0.0f, 1.0f);
                ml_dd = (e[0] - e[5]) / (float)n;
                {                        /* the flutter (7.3 Hz): a sine at the block's two ends, drawn straight between */
                    float f1 = e[1] + 7.3f * ISR * (float)n;
                    f1 -= f1 >= 1.0f ? 1.0f : 0.0f;
                    ml_fl = sin_t(e[1]);
                    ml_fd = (sin_t(f1) - ml_fl) / (float)n;
                    e[1] = f1;
                }
                cf = 0.05f + 0.9f * (1.0f - ml_loss * 0.85f) * (0.55f + 0.45f * e[4]);
                ml_cf = cf * cf;
                ml_q = exp2_q(15.0f - ml_loss * 11.0f);
                ml_iq = 1.0f / ml_q;
                if (rnd1(&s->rng) < ml_loss * 1.5f * (float)n * ISR)
                    e[2] = 0.05f + rnd1(&s->rng) * 0.3f;   /* a dropout */
            }
            for (i = 0; i < n; i++) {
                float x = IN(0, i), y = x, wp;
                /* the recording: two samples averaged into one */
                if (e[6] > 0.5f) {
                    b[*w] = (int16_t)(fm_clampf((e[7] + x) * 0.5f, -3.9f, 3.9f) * 8192.0f);
                    *w = *w + 1u >= L ? 0u : *w + 1u;
                    e[6] = 0.0f;
                } else {
                    e[7] = x;
                    e[6] = 1.0f;
                }
                wp = (float)*w + 0.5f * e[6];
                if (ty == NT_REVERSE) {  /* st: 0 backwards?, 1 where, 2 samples left, 3 speed; e: 0 done, 1 all */
                    if (st[2] <= 0.0f) {
                        float lc = 64.0f + c01(IN(1, i)) * ((float)L * 0.9f - 64.0f), r = rnd1(&s->rng);
                        lc = fm_clampf(lc * (0.5f + rnd1(&s->rng)), 48.0f, (float)L * 0.9f);
                        if (rnd1(&s->rng) < c01(IN(2, i))) {
                            st[0] = 1.0f;
                            st[1] = wp;
                            st[3] = r < 0.7f ? 0.5f : r < 0.85f ? 0.25f : 1.0f;   /* as it was, an octave down, up */
                            st[2] = lc / st[3];
                        } else {
                            st[0] = 0.0f;
                            st[2] = lc * 2.0f;
                        }
                        e[0] = 0.0f;
                        e[1] = st[2];
                    }
                    if (st[0] > 0.5f) {
                        float r = tape_rd(b, L, st[1]), env = fm_minf(fm_minf(e[0], st[2]) * (1.0f / 96.0f), 1.0f);
                        st[1] -= st[3];
                        y = x + (r - x) * env;
                    }
                    e[0] += 1.0f;
                    st[2] -= 1.0f;
                } else if (ty == NT_SHATTER) {   /* st: 0 the taps' phase (two taps half a window apart, their
                                                  * triangles summing to one) */
                    float pp, q2, g;
                    st[0] += sh_iw;
                    st[0] -= st[0] >= 1.0f ? 1.0f : st[0] < 0.0f ? -1.0f : 0.0f;
                    pp = st[0];
                    q2 = pp + 0.5f >= 1.0f ? pp - 0.5f : pp + 0.5f;
                    g = 1.0f - fm_fabsf(2.0f * pp - 1.0f);
                    y = g * tape_rd(b, L, wp - (pp * sh_win + 2.0f)) + (1.0f - g) * tape_rd(b, L, wp - (q2 * sh_win + 2.0f));
                } else if (ty == NT_GLITCH) {   /* st: 0 what (0 by, 1 roll, 2 freeze, 3 stop), 1 where in the slice,
                                                 * 2 samples left, 3 speed; e: 0 the slice's start, 1 its length,
                                                 * 2 repeats left, 3 since its start */
                    float sz = c01(IN(2, i)), ls = 128.0f + sz * sz * ((float)L * 0.8f - 128.0f);
                    if (st[2] <= 0.0f) {
                        if (st[0] == 1.0f && e[2] > 0.0f) {   /* a roll goes on, each repeat shorter */
                            e[2] -= 1.0f;
                            e[1] = fm_maxf(e[1] * 0.72f, 24.0f);
                            st[1] = 0.0f;
                            st[2] = e[1] * 2.0f;
                            e[3] = 0.0f;
                        } else if (rnd1(&s->rng) < c01(IN(1, i))) {
                            float r = rnd1(&s->rng);
                            st[1] = 0.0f;
                            e[3] = 0.0f;
                            if (r < 0.55f) {
                                st[0] = 1.0f;
                                e[1] = ls;
                                e[0] = wp - ls;
                                e[2] = (float)(1 + (int)(rnd1(&s->rng) * 7.0f));
                                st[3] = 0.5f;
                                st[2] = ls * 2.0f;
                            } else if (r < 0.8f) {
                                st[0] = 2.0f;
                                e[1] = 64.0f + rnd1(&s->rng) * 192.0f;
                                e[0] = wp - e[1];
                                st[3] = 0.5f;
                                st[2] = ls * 2.0f;
                            } else {
                                st[0] = 3.0f;
                                e[0] = wp - 4.0f;
                                e[1] = ls;
                                st[3] = 0.5f;
                                st[2] = ls * 2.0f;
                            }
                        } else {
                            st[0] = 0.0f;
                            st[2] = ls * 2.0f;
                        }
                    }
                    if (st[0] > 0.5f) {
                        float r, env;
                        if (st[0] == 3.0f) {   /* the tape stops: it reads on ever slower, from where it stopped */
                            st[3] = fm_maxf(st[3] - 0.5f / fm_maxf(e[1] * 2.0f, 1.0f), 0.0f);
                            r = tape_rd(b, L, e[0] + st[1]) * (0.3f + 1.4f * st[3]);
                        } else {
                            if (st[1] >= e[1])
                                st[1] -= e[1];
                            r = tape_rd(b, L, e[0] + st[1]);
                        }
                        st[1] += st[3];
                        env = fm_minf(fm_minf(e[3], st[2]) * (1.0f / 48.0f), 1.0f);
                        y = x + (r - x) * env;
                    }
                    e[3] += 1.0f;
                    st[2] -= 1.0f;
                } else {                 /* MELT: the wow glides through the block, the flutter turns */
                    float d;
                    d = 260.0f + ml_wow * (220.0f * (e[5] + ml_dd * (float)i) + 30.0f * (ml_fl + ml_fd * (float)i));
                    d = fm_clampf(d, 8.0f, (float)L - 8.0f);
                    y = tape_rd(b, L, wp - d) * e[2];
                    e[2] += (1.0f - e[2]) * 0.0006f;
                    e[3] = fm_flush(e[3] + (y - e[3]) * ml_cf);
                    y = fm_clampf(e[3] * 1.3f, -1.5f, 1.5f);
                    y -= y * y * y * (1.0f / 6.75f);       /* the tape's soft saturation (a cubic, 1 at 1.5) */
                    y = (float)(int32_t)(y * ml_q) * ml_iq;
                }
                o[i] = y;
            }
            break;
        }
        case NT_OUT:
            for (i = 0; i < n; i++) {
                o[i] = (IN(0, i) + IN(1, i)) * c01(IN(2, i)) * 2.0f;
                out[i] += o[i];
            }
            outs++;
            break;
        default: break;
        }
#ifdef PLAT_HOST
        node_pt[ty] += ENG_CYC() - t0;
        node_pn[ty] += n;
#endif
        /* a node gone wild (inf, NaN) is silenced and starts again */
        if (!(fm_fabsf(o[n - 1]) < 1.0e6f)) {
            for (i = 0; i < n; i++)
                o[i] = 0.0f;
            st[0] = st[1] = st[2] = st[3] = 0.0f;
        }
    }
    if (!outs && last >= 0)              /* no OUT: the last node is heard */
        for (i = 0; i < n; i++)
            out[i] = s->out[last][i];
    for (i = 0; i < n; i++)
        out[i] = fm_clampf(out[i], -4.0f, 4.0f);
}
