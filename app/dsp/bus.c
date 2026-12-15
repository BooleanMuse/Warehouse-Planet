/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the SPACE bus (bus.h). Floats only, fastmath only.
 *
 * All of it runs at half the rate (22.05 kHz), as a cheap tape and an old digital reverb would: the input is averaged
 * in pairs and the output drawn between the last two results. That is half the work, half the memory, and the top
 * octave a space doesn't need anyway.
 * The echo: a line per side, ping-pong (the input enters the left, each side feeds the other), its time a division
 * of the beat; when the time changes the head glides there (the pitch bends, as tape does). Each pass is darker (a
 * low pass in the loop) and a little saturated; wow and flutter move the head.
 * The reverb: a feedback delay network. Four allpasses smear the input, eight delays of prime lengths feed each other
 * through a Hadamard matrix, each pass damped; two of them drift slowly, so the tail moves. FREEZE keeps the tail and
 * lets nothing in. Its output is stereo (the even lines left, the odd right).
 * When nothing goes in and the tails have died, the bus sleeps: it costs nothing until a send wakes it.
 * The cost was measured in the simulator (tests/cpu.txt): no %, no per-sample sines or exponentials, no divisions. */
#include <stdint.h>
#include "fastmath.h"
#include "plat.h"
#include "engine.h"
#include "bus.h"

#define HSR 22050.0f
static const float ECHO_BEATS[NECHO_DIV] = {0.25f, 0.3333f, 0.5f, 0.6667f, 0.75f, 1.0f, 1.5f, 2.0f};

/* ------------------------------------------------------------------- echo --- */
#define ECHO_N 16384u                    /* per side at 22.05 kHz: 0.74 s (longer times are clamped) */
#define ECHO_M (ECHO_N - 1u)
static int16_t echo_buf[2][ECHO_N] PLAT_POOL;
static uint32_t echo_w;
static float echo_d = 4000.0f, echo_lp[2], wow_ph, flut_ph;

/* ----------------------------------------------------------------- reverb --- */
#define NLINE 8
static const uint16_t LINE_LEN[NLINE] = {521, 661, 761, 887, 977, 1063, 1181, 1277};   /* at 22.05 kHz */
#define LINE_PAD 16u
#define LINE_TOT (521 + 661 + 761 + 887 + 977 + 1063 + 1181 + 1277 + NLINE * 16)
static int16_t rv_buf[LINE_TOT] PLAT_POOL;
static uint16_t rv_off[NLINE], rv_w[NLINE];
static float rv_lp[NLINE], rv_ph;
static const uint16_t AP_LEN[4] = {71, 53, 191, 139};
static float ap_buf[71 + 53 + 191 + 139];
static uint16_t ap_off[4], ap_w[4];

/* --------------------------------------------------------------- the run --- */
static float in_e, in_s;                 /* the first of a pair */
static float out_prev[2], out_now[2];    /* the half-rate output: the last two */
static uint32_t odd, quiet;              /* half-rate ticks with nothing in and nothing out */
static float duck_env;

void bus_init(void)
{
    int i;
    uint16_t o = 0;
    __builtin_memset(echo_buf, 0, sizeof echo_buf);
    __builtin_memset(rv_buf, 0, sizeof rv_buf);
    __builtin_memset(ap_buf, 0, sizeof ap_buf);
    for (i = 0; i < NLINE; i++) {
        rv_off[i] = o;
        o = (uint16_t)(o + LINE_LEN[i] + LINE_PAD);
        rv_w[i] = 0;
        rv_lp[i] = 0.0f;
    }
    o = 0;
    for (i = 0; i < 4; i++) {
        ap_off[i] = o;
        o = (uint16_t)(o + AP_LEN[i]);
        ap_w[i] = 0;
    }
}

static inline float echo_tap(const int16_t *b, float pos)   /* pos in samples behind the head, < ECHO_N - 2 */
{
    float p = (float)echo_w + (float)ECHO_N - pos;
    uint32_t i0 = (uint32_t)p;
    float fr = p - (float)i0, a = (float)b[i0 & ECHO_M];
    return (a + ((float)b[(i0 + 1u) & ECHO_M] - a) * fr) * (1.0f / 12000.0f);
}
/* ------------------------------------------------------------- DJ mode --- */
static volatile uint8_t dj_on, scr_hold;
static volatile int32_t scr_target = 1500;   /* where the hand holds the record: half-rate samples behind the head */
static float scr_pos = 1500.0f, scr_mix, scr_acc[2];
static uint32_t scr_odd;

void bus_dj(int on)
{
    if (on && !dj_on) {
        __builtin_memset(echo_buf, 0, sizeof echo_buf);
        echo_w = 0;
    }
    scr_hold = 0;
    dj_on = (uint8_t)(on != 0);
}
int bus_dj_on(void) { return dj_on; }
int bus_scratch_on(void) { return scr_hold || scr_mix > 0.01f; }
void bus_scratch_hold(int on)
{
    if (on && !scr_hold) {
        scr_target = 1500;
        scr_pos = 1500.0f;
    }
    scr_hold = (uint8_t)(on != 0);
}
void bus_scratch_move(int32_t d)
{
    int32_t t = scr_target - d;
    scr_target = t < 8 ? 8 : t > (int32_t)ECHO_N - 64 ? (int32_t)ECHO_N - 64 : t;
}
void bus_dj_sample(float *l, float *r)
{
    if (!scr_hold) {                     /* the master kept, at half rate */
        scr_acc[0] += *l;
        scr_acc[1] += *r;
        if ((scr_odd ^= 1u) == 0u) {
            float a = scr_acc[0] * 0.5f * 12000.0f, b = scr_acc[1] * 0.5f * 12000.0f;
            echo_buf[0][echo_w] = (int16_t)(a > 32000.0f ? 32000.0f : a < -32000.0f ? -32000.0f : a);
            echo_buf[1][echo_w] = (int16_t)(b > 32000.0f ? 32000.0f : b < -32000.0f ? -32000.0f : b);
            echo_w = (echo_w + 1u) & ECHO_M;
            scr_acc[0] = scr_acc[1] = 0.0f;
        }
    }
    scr_mix += ((scr_hold ? 1.0f : 0.0f) - scr_mix) * 0.005f;   /* in and out in a few ms */
    if (scr_mix > 0.001f) {              /* the record under the hand: it follows with a little weight (its pitch) */
        float yl, yr;
        scr_pos += ((float)scr_target - scr_pos) * 0.002f;
        yl = echo_tap(echo_buf[0], scr_pos);
        yr = echo_tap(echo_buf[1], scr_pos);
        *l += (yl - *l) * scr_mix;
        *r += (yr - *r) * scr_mix;
    }
}

static inline float soft(float x)        /* the tape's saturation, cheaper than tanh */
{
    x = fm_clampf(x, -1.5f, 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}

void bus_run(const float *echo_in, const float *space_in, const float *key, float *l, float *r, uint32_t n)
{
    const global_t *g = &eng_global;
    float bpm = 60.0f + (float)g->tempo;
    float target = ECHO_BEATS[g->echo_div % NECHO_DIV] * 60.0f / bpm * HSR;
    float fb = (float)g->echo_fb * (1.0f / 127.0f) * 0.95f;
    float tq = (float)g->echo_tone * (1.0f / 127.0f), tone = 0.08f + 0.9f * tq * tq;
    float wow = (float)g->echo_wow * (1.0f / 127.0f);
    float size = 0.3f + 0.7f * (float)g->sp_size * (1.0f / 127.0f);
    float t60 = 0.4f * fm_exp2f((float)g->sp_decay * (6.0f / 127.0f));   /* 0.4 .. 26 s */
    float damp = 0.05f + 0.9f * (float)g->sp_tone * (1.0f / 127.0f);
    int freeze = g->sp_freeze > 63u;
    float ret = (float)g->ret * (1.0f / 127.0f) * 1.6f, duck = (float)g->duck * (1.0f / 127.0f);
    float gain[NLINE], mod_a, mod_b, ehead, ehead_step, wl;
    uint32_t i, dly[NLINE], half = (n + 1u) / 2u;
    float in_sum = 0.0f;
    int k;
    for (i = 0; i < n; i++)
        in_sum += fm_fabsf(echo_in[i]) + fm_fabsf(space_in[i]);
    if (in_sum > 1e-5f || freeze)
        quiet = 0;
    else if (quiet > 22050u) {           /* asleep (a second of silence): only the duck's envelope moves */
        duck_env *= fm_exp2f(-(float)n * (1.0f / 1600.0f));
        return;
    }
    if (target > (float)(ECHO_N - 64u))
        target = (float)(ECHO_N - 64u);
    for (k = 0; k < NLINE; k++) {
        float len = (float)LINE_LEN[k] * size;
        dly[k] = (uint32_t)len;
        gain[k] = freeze ? 0.9995f : fm_exp2f(-9.9658f * len / (t60 * HSR));   /* 10^(-3 len / (T60 SR)) */
    }
    if (freeze)
        damp = 1.0f;
    /* what moves slowly is stepped per block: the reverb's drift, the tape's wow */
    rv_ph += 0.13f * (float)half / HSR;
    rv_ph -= fm_floorf(rv_ph);
    mod_a = 6.0f + 6.0f * fm_sin_turns(rv_ph);
    mod_b = 6.0f + 6.0f * fm_sin_turns(rv_ph + 0.37f);
    wow_ph += 0.6f * (float)half / HSR;
    flut_ph += 7.3f * (float)half / HSR;
    wow_ph -= fm_floorf(wow_ph);
    flut_ph -= fm_floorf(flut_ph);
    wl = 1.0f + wow * (0.006f * fm_sin_turns(wow_ph) + 0.0012f * fm_sin_turns(flut_ph));
    ehead = echo_d * wl;
    echo_d += (target - echo_d) * (1.0f - fm_exp2f(-(float)half * (1.0f / 1700.0f)));   /* the head glides */
    ehead_step = (echo_d * wl - ehead) / (float)(half ? half : 1u);
    for (i = 0; i < n; i++) {
        float kv = fm_fabsf(key[i]), d;
        duck_env = kv > duck_env ? kv : duck_env * 0.9996f;
        d = 1.0f - duck * fm_minf(duck_env * 3.0f, 1.0f);
        if (!(odd ^= 1u)) {              /* the second of a pair: a half-rate tick */
            float ein = (in_e + echo_in[i]) * 0.5f, x = (in_s + space_in[i]) * 0.5f;
            float yl, yr, y[NLINE], a, b2, rl, rr;
            /* ---- the echo (DJ mode: its memory is the scratch's, no echo) ---- */
            ehead += ehead_step;
            if (dj_on) {
                yl = yr = 0.0f;
            } else {
                yl = echo_tap(echo_buf[0], ehead);
                yr = echo_tap(echo_buf[1], ehead);
                echo_lp[0] = fm_flush(echo_lp[0] + (yr - echo_lp[0]) * tone);   /* each side hears the other */
                echo_lp[1] = fm_flush(echo_lp[1] + (yl - echo_lp[1]) * tone);
                echo_buf[0][echo_w] = (int16_t)(soft(ein + echo_lp[0] * fb) * 12000.0f);
                echo_buf[1][echo_w] = (int16_t)(soft(echo_lp[1] * fb) * 12000.0f);
                echo_w = (echo_w + 1u) & ECHO_M;
            }
            /* ---- the cloud ---- */
            x = freeze ? 0.0f : x + (yl + yr) * 0.3f;
            for (k = 0; k < 4; k++) {    /* smeared */
                float *b = &ap_buf[ap_off[k]], v = b[ap_w[k]], u = x + 0.62f * v;
                b[ap_w[k]] = fm_flush(u);
                x = v - 0.62f * u;
                if (++ap_w[k] >= AP_LEN[k])
                    ap_w[k] = 0;
            }
            for (k = 0; k < NLINE; k++) {
                const int16_t *bb = &rv_buf[rv_off[k]];
                uint32_t len = LINE_LEN[k] + LINE_PAD;
                float v;
                if (k == 1 || k == 5) {  /* the two that drift: read between samples */
                    float rp = (float)rv_w[k] - (float)dly[k] - (k == 1 ? mod_a : mod_b);
                    uint32_t i0, i1;
                    float fr;
                    if (rp < 0.0f)
                        rp += (float)len;
                    i0 = (uint32_t)rp;
                    fr = rp - (float)i0;
                    i1 = i0 + 1u >= len ? 0u : i0 + 1u;
                    v = (float)bb[i0] + ((float)bb[i1] - (float)bb[i0]) * fr;
                } else {
                    int32_t ri = (int32_t)rv_w[k] - (int32_t)dly[k];
                    if (ri < 0)
                        ri += (int32_t)len;
                    v = (float)bb[ri];
                }
                rv_lp[k] = fm_flush(rv_lp[k] + (v * (1.0f / 8000.0f) - rv_lp[k]) * damp);
                y[k] = rv_lp[k] * gain[k];
            }
            rl = (y[0] + y[2] + y[4] + y[6]) * 0.5f;
            rr = (y[1] + y[3] + y[5] + y[7]) * 0.5f;
            /* Hadamard: three rounds of butterflies, scaled by 1/sqrt(8) */
            for (k = 0; k < 8; k += 2) {
                a = y[k];
                b2 = y[k + 1];
                y[k] = a + b2;
                y[k + 1] = a - b2;
            }
            for (k = 0; k < 8; k += 4) {
                a = y[k];
                b2 = y[k + 2];
                y[k] = a + b2;
                y[k + 2] = a - b2;
                a = y[k + 1];
                b2 = y[k + 3];
                y[k + 1] = a + b2;
                y[k + 3] = a - b2;
            }
            for (k = 0; k < 4; k++) {
                a = y[k];
                b2 = y[k + 4];
                y[k] = a + b2;
                y[k + 4] = a - b2;
            }
            for (k = 0; k < NLINE; k++) {
                float w = y[k] * 0.35355339f + ((k & 1) ? -0.5f : 0.5f) * x;
                int16_t *bb = &rv_buf[rv_off[k]];
                bb[rv_w[k]] = (int16_t)(fm_clampf(w, -4.0f, 4.0f) * 8000.0f);
                if (++rv_w[k] >= LINE_LEN[k] + LINE_PAD)
                    rv_w[k] = 0;
            }
            out_prev[0] = out_now[0];
            out_prev[1] = out_now[1];
            out_now[0] = yl * 0.8f + rl;
            out_now[1] = yr * 0.8f + rr;
            if (fm_fabsf(out_now[0]) + fm_fabsf(out_now[1]) < 2e-5f)
                quiet++;
            else
                quiet = 0;
            l[i] += out_now[0] * ret * d;
            r[i] += out_now[1] * ret * d;
        } else {                         /* the first of a pair: kept, and the output between the last two */
            in_e = echo_in[i];
            in_s = space_in[i];
            l[i] += (out_prev[0] + out_now[0]) * 0.5f * ret * d;
            r[i] += (out_prev[1] + out_now[1]) * 0.5f * ret * d;
        }
    }
}
