/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER engine. Audio at 44.1 kHz, control (envelopes, LFOs, the mod matrix, filter coefficients) every CTRL
 * frames. Each voice: OSC A (+ OSC B's interaction) -> SHAPE -> FILTER -> AMP. Each track: its voices summed -> FX
 * -> PAULA (8-bit, its own rate, 6-bit volume) or a plain pan -> the mix -> LED / A500 filters -> drive -> MASTER.
 * Floats only, no double, fastmath only (fm1-base's rules). */
#include <stdint.h>
#include "fastmath.h"
#include "plat.h"
#include "engine.h"
#include "nodes.h"
#include "bus.h"
#ifdef PLAT_HOST                         /* a profile of the render, for the simulator only */
double eng_pt[4];                        /* x86 cycles (rdtsc): voices, tracks+mix, bus, all */
uint32_t eng_pc[2];                      /* render_block calls, of them short (< 64) */
static double pnow(void) { return ENG_CYC(); }
#define PT(v) double v = pnow()
#define PADD(i, a, b) (eng_pt[i] += (b) - (a))
#else
#define PT(v)
#define PADD(i, a, b)
#endif

#define SR 44100.0f
#define ISR (1.0f / 44100.0f)
#define CTRL 32u
#define COMBN 1024u

patch_t eng_patch[NTRACK];
global_t eng_global;

static float comb_buf[ENG_VOICES][COMBN] PLAT_POOL;
static nstate_t nst[ENG_VOICES] PLAT_POOL;                        /* each voice's PATCH graph */
static int16_t ndl[ENG_VOICES][2][NODE_DELAY] PLAT_POOL;          /* and its two DELAY lines */
/* EXPERIMENTAL (patch_t.rsv != 0): each key plays its own variant of the PATCH, made at the key's note-on from the
 * key and the seed (so the same key is the same sound again): values moved, some objects swapped for another of the
 * same inlets, a cable moved. Applied over the live graph each block (the knobs and bends still turn it) */
typedef struct {
    uint8_t on, type[NNODE], src[NNODE][3];
    int8_t dv[NNODE][3];
} vx_t;
static vx_t vx[ENG_VOICES] PLAT_POOL;

static uint32_t vx_h;
static uint32_t vx_rnd(void)
{
    vx_h ^= vx_h << 13;
    vx_h ^= vx_h >> 17;
    vx_h ^= vx_h << 5;
    return vx_h;
}

static int vx_same(int a, int b)         /* the same inlets: one may stand in for the other */
{
    return NODE_KIND[a][0] == NODE_KIND[b][0] && NODE_KIND[a][1] == NODE_KIND[b][1] && NODE_KIND[a][2] == NODE_KIND[b][2];
}

static void vx_make(vx_t *x, const patch_t *p, int note);
uint32_t eng_vx_sig(const patch_t *p, int note)   /* (the tests) a key's variant, summed */
{
    static vx_t t;
    uint32_t h = 2166136261u, i;
    const uint8_t *b = (const uint8_t *)&t;
    vx_make(&t, p, note);
    for (i = 0; i < sizeof t; i++)
        h = (h ^ b[i]) * 16777619u;
    return h;
}

static void vx_make(vx_t *x, const patch_t *p, int note)
{
    int j, k;
    vx_h = ((uint32_t)p->rsv * 0x9E3779B1u) ^ ((uint32_t)(note + 7) * 0x85EBCA6Bu) ^ 0x5BD1E995u;
    if (!vx_h)
        vx_h = 1u;
    vx_rnd();
    vx_rnd();
    x->on = 1;
    for (j = 0; j < NNODE; j++) {
        const node_t *n = &p->node[j];
        x->type[j] = n->type;
        for (k = 0; k < 3; k++) {
            x->src[j][k] = n->src[k];
            x->dv[j][k] = 0;
        }
        if (!n->type || n->type >= NNT || n->type == NT_OUT || node_locked(p, j))
            continue;
        for (k = 0; k < 3; k++)
            if (NODE_KIND[n->type][k]) {
                int r = NODE_KIND[n->type][k] == IK_HZ ? 14 : 40;
                x->dv[j][k] = (int8_t)((int)(vx_rnd() % (uint32_t)(2 * r + 1)) - r);
            }
        if (vx_rnd() % 100u < 25u && !node_smp(n->type)) {   /* another object of the same inlets, no dearer (the
                                                              * CPU: a key must not cost more than the sound) */
            int t, cnt = 0, pick, most = NODE_COST[n->type] + 4;
            for (t = 1; t < NNT; t++)
                cnt += t != n->type && t != NT_OUT && !node_smp(t) && vx_same(t, n->type) && NODE_COST[t] <= most;
            if (cnt) {
                pick = (int)(vx_rnd() % (uint32_t)cnt);
                for (t = 1; t < NNT; t++)
                    if (t != n->type && t != NT_OUT && !node_smp(t) && vx_same(t, n->type) && NODE_COST[t] <= most &&
                        pick-- == 0) {
                        x->type[j] = (uint8_t)t;
                        break;
                    }
            }
        }
        if (vx_rnd() % 100u < 15u) {     /* a cable moved: from another live box */
            int i = (int)(vx_rnd() % NNODE);
            k = (int)(vx_rnd() % 3u);
            if (i != j && NODE_KIND[n->type][k] && NODE_KIND[n->type][k] != IK_HZ && p->node[i].type &&
                p->node[i].type < NNT && p->node[i].type != NT_OUT)
                x->src[j][k] = (uint8_t)(SRC_NODE0 + i);
        }
    }
}
static int16_t scope_buf[ENG_SCOPE];
static volatile uint32_t scope_w;

/* ------------------------------------------------------------------ helpers --- */
static uint32_t rng = 0x1234567u;
static inline uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
static inline float frand(void) { return (float)(int32_t)rnd() * (1.0f / 2147483648.0f); }   /* -1..1 */
static inline float frand01(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }      /* 0..1 */
/* a voice's own noise (a voice may run on the second core: the shared generator is the first core's) */
static inline float vrand(uint32_t *r)
{
    uint32_t x = *r;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *r = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}
static inline float vrand01(uint32_t *r) { return vrand(r) * 0.5f + 0.5f; }
static inline float k01(uint8_t k) { return (float)k * (1.0f / 127.0f); }
static inline float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
static inline float wrap1(float p) { return p - fm_floorf(p); }
static inline float note_inc(float note) { return 440.0f * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)) * ISR; }
static inline float env_time(float p) { return 0.0005f * fm_exp2f(p * 14.0f); }   /* 0.5 ms .. 8 s */
static inline float polyblep(float t, float dt)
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

/* ------------------------------------------------------------------- voices --- */
enum { E_IDLE, E_A, E_D, E_S, E_R };
typedef struct {
    int8_t track;
    uint8_t gate;
    int16_t note;
    uint32_t age;
    float vel, press, rnd;
    float pitch, target;                 /* MIDI notes (glide moves pitch to target) */
    float drift;
    /* oscillators */
    float pa, pa2, pb, fb, chaos, cy, nlp, nsh, nb, nblp;
    uint16_t lfsr;
    float bprev;
    /* shape */
    float sh_hold, sh_ph, sh_lp;
    /* filter */
    float ic1, ic2, ic3, ic4, cdamp;
    uint32_t cw;
    /* envelopes */
    uint8_t s1, s2;
    float e1, e2, e1pos, punch, amp_last;
    uint32_t vr;                         /* its noise */
} voice_t;

typedef struct {
    float lph[2], lval[2], lhold[2], ldrunk[2], ldv[2];
    float since_note;                    /* seconds since the last note on (LFO fade) */
    int last_voice;
    int stack[8], nstack;                /* held notes, for MONO */
    /* fx */
    uint32_t fw;
    float fx_lp, fx_ph, fx_hold, fx_hph, wow_ph;
    uint32_t st_len, st_cnt, st_start;
    float st_pos;
    uint8_t st_on;
    /* paula */
    float pa_ph, pa_hold;
    float dj_a, dj_b;                    /* DJ's filter: two one-poles */
    float meter;
    uint32_t hits;                       /* note ons (the mascots jump) */
    float dc_x, dc_y;
    uint32_t quiet;                      /* samples of silence in and out: past a second, skipped */
    float ap[4], ap_y, mod_ph;           /* PHASER's stages, CHORUS's and PHASER's sweep */
    float pulse;                         /* VIDEO: 1 (the velocity) at a note on, falling: USB channels 7..10 */
} track_t;

static voice_t vo[ENG_VOICES];
volatile float eng_send_scale[NTRACK] = {1.0f, 1.0f, 1.0f, 1.0f};
volatile float eng_dj_filt[NTRACK];
static volatile int vcap = ENG_VOICES;   /* voices allowed now (the app lowers it when the load is high) */
static track_t tr[NTRACK];
static uint32_t age_clock;
static float led_l[4], led_r[4], a5_l, a5_r;

/* main loop -> render: one producer, one consumer */
typedef struct { uint8_t kind, track, note, val; } ev_t;
enum { EV_NOTE, EV_PRESS, EV_ALLOFF };
static ev_t evq[64];
static volatile uint32_t evq_w, evq_r;
static void q_push(uint8_t kind, int track, int note, int val)
{
    uint32_t w = evq_w;
    if (((w + 1u) & 63u) == evq_r)
        return;                          /* full: dropped */
    evq[w].kind = kind;
    evq[w].track = (uint8_t)track;
    evq[w].note = (uint8_t)note;
    evq[w].val = (uint8_t)val;
    evq_w = (w + 1u) & 63u;
}
void eng_q_note(int track, int note, int vel) { q_push(EV_NOTE, track, note, vel); }
void eng_q_press(int track, int note, int press) { q_push(EV_PRESS, track, note, press); }
void eng_q_all_off(void) { q_push(EV_ALLOFF, 0, 0, 0); }

static void voice_start(voice_t *v, int track, int note, int vel, int legato)
{
    const patch_t *p = &eng_patch[track];
    v->track = (int8_t)track;
    v->note = (int16_t)note;
    v->gate = 1;
    v->vel = (float)vel * (1.0f / 127.0f);
    tr[track].pulse = fm_maxf(tr[track].pulse, 0.25f + 0.75f * v->vel);
    v->target = (float)note;
    v->age = ++age_clock;
    if (!p->glide || !legato)
        v->pitch = (float)note;
    if (legato)                          /* MONO, a key still held: glide there, no new attack */
        return;
    v->press = 0.0f;
    v->rnd = frand();
    v->pa = v->pa2 = v->pb = 0.0f;
    v->fb = v->bprev = 0.0f;
    v->chaos = 0.5f + 0.1f * frand();
    v->vr = rnd() | 1u;
    vx[v - vo].on = 0;
    if (p->slot[SL_OSCA].type == OA_PATCH) {
        if (p->rsv)
            vx_make(&vx[v - vo], p, note);
        nodes_reset(&nst[v - vo], rnd());
        __builtin_memset(ndl[v - vo], 0, sizeof ndl[0]);
    }
    v->nb = 1.0f;
    v->lfsr = 0x7FFFu;
    v->s1 = E_A;
    v->s2 = E_A;
    v->e1pos = 0.0f;
    v->punch = 1.0f;
    if (p->slot[SL_FILT].type == FI_COMB) {
        __builtin_memset(comb_buf[v - vo], 0, sizeof comb_buf[0]);
        v->cdamp = 0.0f;
    }
    tr[track].last_voice = (int)(v - vo);
    tr[track].hits++;
    tr[track].since_note = 0.0f;
    if (p->lfo[0].retrig > 63u)
        tr[track].lph[0] = 0.0f;
    if (p->lfo[1].retrig > 63u)
        tr[track].lph[1] = 0.0f;
}

void eng_note_on(int track, int note, int vel)
{
    int i, best = -1;
    track_t *t;
    if (track < 0 || track >= NTRACK)
        return;
    if (vel <= 0) {
        eng_note_off(track, note);
        return;
    }
    t = &tr[track];
    if (eng_patch[track].mono) {
        int k;
        for (k = 0; k < t->nstack; k++)  /* a note held twice: once */
            if (t->stack[k] == note)
                break;
        if (k == t->nstack && t->nstack < 8)
            t->stack[t->nstack++] = note;
        for (i = 0; i < ENG_VOICES; i++)
            if (vo[i].track == track && vo[i].s1 != E_IDLE) {
                voice_start(&vo[i], track, note, vel, vo[i].gate);
                return;
            }
    }
    for (i = 0; i < ENG_VOICES && best < 0; i++)   /* the same note on the same track: retrigger it */
        if (vo[i].track == track && vo[i].note == note && vo[i].s1 != E_IDLE)
            best = i;
    {                                    /* the load's limits: voices in all (eng_voice_cap), three a track */
        int busy = 0, mine = 0;
        for (i = 0; i < ENG_VOICES; i++)
            if (vo[i].s1 != E_IDLE) {
                busy++;
                mine += vo[i].track == track;
            }
        if (best < 0 && mine >= ENG_VOICES / 2) {   /* the track's own oldest, released first */
            uint32_t oldest = 0xFFFFFFFFu;
            int pass;
            for (pass = 0; pass < 2 && best < 0; pass++)
                for (i = 0; i < ENG_VOICES; i++)
                    if (vo[i].track == track && vo[i].s1 != E_IDLE && (pass || !vo[i].gate) && vo[i].age < oldest) {
                        oldest = vo[i].age;
                        best = i;
                    }
        }
        for (i = 0; i < ENG_VOICES && best < 0 && busy < vcap; i++)
            if (vo[i].s1 == E_IDLE)
                best = i;
    }
    if (best < 0) {                      /* steal the oldest, released first */
        uint32_t oldest = 0xFFFFFFFFu;
        for (i = 0; i < ENG_VOICES; i++)
            if (!vo[i].gate && vo[i].age < oldest) {
                oldest = vo[i].age;
                best = i;
            }
        for (i = 0; i < ENG_VOICES && best < 0; i++)
            if (vo[i].age < oldest) {
                oldest = vo[i].age;
                best = i;
            }
        if (best < 0)
            best = 0;
    }
    voice_start(&vo[best], track, note, vel, 0);
}

static int stem_stride, usb_stems = 1, usb_pulses;
static uint32_t stem_off;
void eng_usb_parts(int stems, int pulses)
{
    usb_stems = stems;
    usb_pulses = pulses && PLAT_USB_CH >= 8;
}
void eng_render_begin(int stride)
{
    stem_stride = stride;
    stem_off = 0;
}
void eng_voice_cap(int n) { vcap = n < 2 ? 2 : n > ENG_VOICES ? ENG_VOICES : n; }
int eng_voice_cap_now(void) { return vcap; }

void eng_note_off(int track, int note)
{
    int i;
    track_t *t;
    if (track < 0 || track >= NTRACK)
        return;
    t = &tr[track];
    if (eng_patch[track].mono) {
        int k, j = 0;
        for (k = 0; k < t->nstack; k++)
            if (t->stack[k] != note)
                t->stack[j++] = t->stack[k];
        t->nstack = j;
        for (i = 0; i < ENG_VOICES; i++)
            if (vo[i].track == track && vo[i].gate) {
                if (j > 0) {             /* back to the last note still held */
                    vo[i].target = (float)t->stack[j - 1];
                    vo[i].note = (int16_t)t->stack[j - 1];
                    if (!eng_patch[track].glide)
                        vo[i].pitch = vo[i].target;
                } else {
                    vo[i].gate = 0;
                }
            }
        return;
    }
    for (i = 0; i < ENG_VOICES; i++)
        if (vo[i].track == track && vo[i].note == note && vo[i].gate)
            vo[i].gate = 0;
}

void eng_all_off(void)
{
    int i;
    for (i = 0; i < ENG_VOICES; i++) {
        vo[i].gate = 0;
        vo[i].s1 = E_IDLE;
        vo[i].s2 = E_IDLE;
        vo[i].e1 = vo[i].e2 = vo[i].amp_last = 0.0f;
    }
    for (i = 0; i < NTRACK; i++)
        tr[i].nstack = 0;
}

static void press(int track, int note, int p)
{
    int i;
    for (i = 0; i < ENG_VOICES; i++)
        if (vo[i].track == track && vo[i].note == note && vo[i].gate)
            vo[i].press = (float)p * (1.0f / 127.0f);
}

/* --------------------------------------------------------------- envelopes --- */
static void env_adsr(uint8_t *st, float *e, uint8_t gate, float a, float d, float s, float r, float dt)
{
    if (!gate && *st != E_IDLE && *st != E_R)
        *st = E_R;
    switch (*st) {
    case E_A:
        *e += dt / env_time(a);
        if (*e >= 1.0f) {
            *e = 1.0f;
            *st = E_D;
        }
        break;
    case E_D:
        *e = s + (*e - s) * fm_expf(-dt * 5.0f / env_time(d));
        if (fm_fabsf(*e - s) < 0.001f)
            *st = E_S;
        break;
    case E_S:
        *e = s;
        break;
    case E_R:
        *e *= fm_expf(-dt * 5.0f / env_time(r));
        if (*e < 0.0002f) {
            *e = 0.0f;
            *st = E_IDLE;
        }
        break;
    default:
        *e = 0.0f;
    }
}

/* ---------------------------------------------------------------- the LFOs --- */
static void lfo_step(track_t *t, const patch_t *p, float dt)
{
    int i;
    for (i = 0; i < 2; i++) {
        const lfo_t *l = &p->lfo[i];
        uint8_t shape = LFO_SHP(l->shape);
        float hz = l->shape & LFO_SYNC   /* on the tempo: a length of the beat (60 + tempo BPM) */
                       ? (float)(60u + eng_global.tempo) * (1.0f / 60.0f) / LFO_DIV_BEATS[lfo_div(l->rate)]
                       : 0.02f * fm_exp2f(k01(l->rate) * 11.0f);
        float ph = t->lph[i] + hz * dt, v, fade;
        int wrapped = ph >= 1.0f;
        ph = wrap1(ph);
        t->lph[i] = ph;
        if (wrapped) {
            t->lhold[i] = frand();
            t->ldrunk[i] = fm_clampf(t->ldrunk[i] + 0.5f * frand(), -1.0f, 1.0f);
        }
        if (shape == LS_DRUNK) {     /* a walk: eases toward a new random point each cycle */
            t->ldv[i] += (t->ldrunk[i] - t->ldv[i]) * fm_minf(1.0f, hz * dt * 4.0f);
            v = t->ldv[i];
        } else {
            switch (shape) {
            case LS_TRI: v = 1.0f - 4.0f * fm_fabsf(ph - 0.5f); break;
            case LS_SAW: v = 1.0f - 2.0f * ph; break;
            case LS_SQUARE: v = ph < 0.5f ? 1.0f : -1.0f; break;
            case LS_SH: v = t->lhold[i]; break;
            default: v = fm_sin_turns(ph); break;
            }
        }
        fade = l->fade ? clamp01(t->since_note / env_time(k01(l->fade))) : 1.0f;
        t->lval[i] = v * fade;
    }
    t->since_note += dt;
}

/* ------------------------------------------------------------ mod sources --- */
static void sources(const voice_t *v, const float *lval, float *s)
{
    s[MS_OFF] = 0.0f;
    s[MS_ENV1] = v->e1;
    s[MS_ENV2] = v->e2;
    s[MS_LFO1] = lval[0];
    s[MS_LFO2] = lval[1];
    s[MS_VEL] = v->vel;
    s[MS_KEY] = ((float)v->note - 60.0f) * (1.0f / 48.0f);
    s[MS_PRESS] = v->press;
    s[MS_RAND] = v->rnd;
    {                                    /* NEAR: the louder of the tracks beside it */
        int t = v->track & 3;
        float a = t > 0 ? tr[t - 1].meter : 0.0f, b = t < NTRACK - 1 ? tr[t + 1].meter : 0.0f;
        s[MS_NEAR] = fm_clampf(a > b ? a : b, 0.0f, 1.0f);
    }
}

/* the patch's knobs plus the matrix: pv[slot][knob] 0..1; pitch in semitones, level x */
static void modulate(const patch_t *p, const float *src, float pv[NSLOT][NKNOB], float *pitch, float *level, float *pan)
{
    int s, k, m;
    for (s = 0; s < NSLOT; s++)
        for (k = 0; k < NKNOB; k++)
            pv[s][k] = k01(p->slot[s].k[k]);
    *pitch = 0.0f;
    *level = 1.0f;
    *pan = k01(p->pan);
    for (m = 0; m < NMOD; m++) {
        const mod_t *md = &p->mod[m];
        float a;
        if (!md->src || !md->dest || md->src >= NMS || md->dest >= NMD)
            continue;
        a = (float)md->amt * (1.0f / 64.0f) * src[md->src];
        if (md->dest == MD_PITCH)
            *pitch += a * 48.0f;
        else if (md->dest == MD_LEVEL)
            *level += a;
        else if (md->dest == MD_PAN)
            *pan += a * 0.5f;
        else {
            int d = md->dest - MD_SLOT0;
            pv[d / NKNOB][d % NKNOB] += a;
        }
    }
    for (s = 0; s < NSLOT; s++)
        for (k = 0; k < NKNOB; k++)
            pv[s][k] = clamp01(pv[s][k]);
    if (*level < 0.0f)
        *level = 0.0f;
    *pan = clamp01(*pan);
}

/* ------------------------------------------------------------------ a voice --- */
static const float FM_RATIO[16] = {0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f,
                                   5.0f, 6.0f, 7.0f, 9.0f, 1.414f, 2.718f, 3.1416f, 11.3f};
static const float VOWEL[5][2] = {{730.0f, 1090.0f}, {530.0f, 1840.0f}, {270.0f, 2290.0f}, {570.0f, 840.0f},
                                  {300.0f, 870.0f}};

typedef struct { float a1, a2, a3, k; } svf_t;
static inline void svf_set(svf_t *f, float hz, float res)
{
    float g = fm_tanf(3.14159265f * fm_clampf(hz, 16.0f, 18500.0f) * ISR);
    f->k = 2.0f - 1.96f * res;
    f->a1 = 1.0f / (1.0f + g * (g + f->k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}

static void voice_run(voice_t *v, float *out, uint32_t n, const float *lval)
{
    const patch_t *p = &eng_patch[v->track];
    const float dt = (float)n * ISR;
    float src[NMS], pv[NSLOT][NKNOB], pmod, lvl, pan;
    float note, inc, incA, incA2 = 0.0f, incB = 0.0f, amp0, amp1, damp, gain;
    uint32_t i;
    uint8_t ta = p->slot[SL_OSCA].type, tb = p->slot[SL_OSCB].type, ts = p->slot[SL_SHAPE].type,
            tf = p->slot[SL_FILT].type;
    svf_t f1 = {0.0f, 0.0f, 0.0f, 2.0f}, f2 = {0.0f, 0.0f, 0.0f, 2.0f};
    float comb_d = 1.0f, comb_fb = 0.0f, nbk = 0.0f, ncol, sh_inc = 1.0f, sh_q = 0.0f, lpc = 1.0f, lad_g = 0.0f, lad_k = 0.0f;
    float pbuf[CTRL];

    /* envelopes */
    {
        const slot_t *am = &p->slot[SL_AMP];
        if (am->type == AM_PERC) {
            float ta_ = env_time(k01(am->k[0])), td = env_time(k01(am->k[1]));
            if (v->s1 == E_A) {
                v->e1 += dt / ta_;
                if (v->e1 >= 1.0f) {
                    v->e1 = 1.0f;
                    v->s1 = E_D;
                    v->e1pos = 0.0f;
                }
            } else if (v->s1 != E_IDLE) {
                float c = k01(am->k[2]);
                v->e1pos += dt / td;
                if (v->e1pos >= 1.0f) {   /* one shot: a release does not cut it */
                    v->e1 = 0.0f;
                    v->s1 = E_IDLE;
                } else {
                    v->e1 = fm_powf(1.0f - v->e1pos, 1.0f + c * 4.0f);
                }
            }
            v->punch *= fm_expf(-dt * 180.0f);
        } else {
            env_adsr(&v->s1, &v->e1, v->gate, k01(am->k[0]), k01(am->k[1]), k01(am->k[2]), k01(am->k[3]), dt);
            v->punch = 0.0f;
        }
        env_adsr(&v->s2, &v->e2, v->gate, k01(p->env2.a), k01(p->env2.d), k01(p->env2.s), k01(p->env2.r), dt);
    }
    sources(v, lval, src);
    modulate(p, src, pv, &pmod, &lvl, &pan);
    (void)pan;

    /* pitch: glide, drift */
    if (p->glide) {
        float g = fm_expf(-dt / (0.002f + k01(p->glide) * k01(p->glide) * 1.5f));
        v->pitch = v->target + (v->pitch - v->target) * g;
    } else {
        v->pitch = v->target;
    }
    v->drift = v->drift * 0.995f + 0.03f * vrand(&v->vr);
    note = v->pitch + pmod;

    /* OSC A */
    switch (ta) {
    case OA_VA:
        incA = note_inc(note + (pv[SL_OSCA][0] - 0.5f) * 48.0f + v->drift * pv[SL_OSCA][3] * 0.6f);
        incA2 = incA * (1.0f + pv[SL_OSCA][1] * 0.03f);
        break;
    case OA_FM:
        incA = note_inc(note + (pv[SL_OSCA][0] - 0.5f) * 48.0f);
        incA2 = incA * FM_RATIO[(int)(pv[SL_OSCA][1] * 15.99f)];
        break;
    case OA_CHAOS:
        incA = note_inc(note + (pv[SL_OSCA][0] - 0.5f) * 48.0f) * 8.0f;
        break;
    default:
        incA = note_inc(note + (pv[SL_OSCA][0] - 0.5f) * 48.0f);
        break;
    }
    inc = note_inc(note);
    if (ta == OA_PATCH) {                /* the graph, a block at once; its four macros are OSC A's knobs */
        nctl_t c;
        c.note_hz = inc * SR;
        c.gate = (float)v->gate;
        c.vel = v->vel;
        c.press = v->press;
        c.rnd = v->rnd;
        c.m[0] = pv[SL_OSCA][0];
        c.m[1] = pv[SL_OSCA][1];
        c.m[2] = pv[SL_OSCA][2];
        c.m[3] = pv[SL_OSCA][3];
        c.lfo1 = lval[0];
        c.lfo2 = lval[1];
        c.env1 = v->e1;
        c.env2 = v->e2;
        c.in = 0;
        c.tape = 0;
        if (vx[v - vo].on && p->rsv) {   /* EXPERIMENTAL: this key's variant over the live graph */
            node_t g[NNODE];
            const vx_t *x = &vx[v - vo];
            int j, k;
            for (j = 0; j < NNODE; j++) {
                g[j] = p->node[j];
                if (!g[j].type || g[j].type != p->node[j].type || x->type[j] == 0)
                    continue;
                g[j].type = x->type[j];
                for (k = 0; k < 3; k++) {
                    int w = (int)g[j].val[k] + x->dv[j][k];
                    g[j].val[k] = (uint8_t)(w < 0 ? 0 : w > 127 ? 127 : w);
                    if (x->src[j][k] != p->node[j].src[k] && x->src[j][k] >= SRC_NODE0 && x->src[j][k] < SRC_NODE0 + NNODE)
                        g[j].src[k] = x->src[j][k];
                }
            }
            nodes_run(g, &c, &nst[v - vo], ndl[v - vo][0], ndl[v - vo][1], pbuf, n);
        } else
            nodes_run(p->node, &c, &nst[v - vo], ndl[v - vo][0], ndl[v - vo][1], pbuf, n);
    }
    /* OSC B */
    switch (tb) {
    case OB_SUB: incB = inc * (pv[SL_OSCB][0] < 0.5f ? 0.5f : 0.25f); break;
    case OB_MIX:
    case OB_PM:
        incB = note_inc(note + (pv[SL_OSCB][0] - 0.5f) * 48.0f + (pv[SL_OSCB][1] - 0.5f));
        break;
    case OB_RING:
        incB = pv[SL_OSCB][3] > 0.5f ? 20.0f * fm_exp2f(pv[SL_OSCB][0] * 10.0f) * ISR
                                     : note_inc(note + (pv[SL_OSCB][0] - 0.5f) * 48.0f + (pv[SL_OSCB][1] - 0.5f));
        break;
    case OB_SYNC:
        incB = inc;
        incA = note_inc(note + pv[SL_OSCB][0] * 48.0f + (pv[SL_OSCB][1] - 0.5f));
        break;
    case OB_NOISE:
        nbk = fm_expf(-1.0f / (SR * env_time(pv[SL_OSCB][2])));
        if (pv[SL_OSCB][2] > 0.99f)
            nbk = 1.0f;
        break;
    default: break;
    }
    {                                    /* noise colour: one pole, dark .. white */
        float c = ta == OA_NOISE ? pv[SL_OSCA][1] : pv[SL_OSCB][0];
        ncol = 0.02f + 0.98f * c * c;
    }

    /* SHAPE */
    if (ts == SH_CRUSH) {
        sh_inc = fm_exp2f(-pv[SL_SHAPE][1] * 7.0f);
        sh_q = fm_exp2f(15.0f - pv[SL_SHAPE][0] * 13.5f);
    } else if (ts == SH_DRIVE) {
        float hz = 400.0f * fm_exp2f(pv[SL_SHAPE][2] * 5.5f);
        lpc = 1.0f - fm_expf(-6.2831853f * hz * ISR);
    }

    /* FILTER */
    {
        float cut = pv[SL_FILT][0] + (pv[SL_FILT][2] - 0.5f) * 2.0f * v->e2 +
                    pv[SL_FILT][3] * (note - 60.0f) * (1.0f / 120.0f);
        float res = pv[SL_FILT][1];
        if (tf == FI_FORMANT) {
            float vw = clamp01(pv[SL_FILT][0] + (pv[SL_FILT][2] - 0.5f) * 2.0f * v->e2) * 3.999f;
            int vi = (int)vw;
            float fr = vw - (float)vi, sh = fm_exp2f((pv[SL_FILT][3] - 0.5f) * 2.0f);
            svf_set(&f1, (VOWEL[vi][0] + (VOWEL[vi + 1][0] - VOWEL[vi][0]) * fr) * sh, 0.6f + res * 0.38f);
            svf_set(&f2, (VOWEL[vi][1] + (VOWEL[vi + 1][1] - VOWEL[vi][1]) * fr) * sh, 0.6f + res * 0.38f);
        } else if (tf == FI_COMB) {
            float fixed = 40.0f * fm_exp2f(clamp01(cut) * 7.0f), tracked = note_inc(note) * SR;
            float hz = fm_exp2f(fm_log2f(fixed) + (fm_log2f(tracked) - fm_log2f(fixed)) * pv[SL_FILT][3]);
            comb_d = fm_clampf(SR / hz, 2.0f, (float)(COMBN - 2u));
            comb_fb = (res - 0.5f) * 2.0f * 0.985f;
        } else if (tf == FI_ACID) {     /* the ladder: four one-poles, the last fed back (4.1: it sings) */
            float hz = fm_minf(20.0f * fm_exp2f(clamp01(cut) * 10.0f), 11000.0f);
            lad_g = 1.0f - fm_expf(-6.2831853f * hz * ISR);
            lad_k = res * 4.1f;
        } else if (tf != FI_OFF) {
            svf_set(&f1, 20.0f * fm_exp2f(clamp01(cut) * 10.0f), res);
        }
    }

    /* AMP */
    damp = 1.0f - 0.6f * (1.0f - v->vel);
    gain = damp * lvl * 0.75f;
    amp0 = v->amp_last;
    amp1 = v->e1 * (1.0f + pv[SL_AMP][3] * 2.5f * v->punch * (p->slot[SL_AMP].type == AM_PERC));
    v->amp_last = amp1;

    for (i = 0; i < n; i++) {
        float x = 0.0f, b = 0.0f, pm = 0.0f, y, ramp = amp0 + (amp1 - amp0) * ((float)i / (float)n);
        int sync = 0;
        /* OSC B first: it may move A */
        switch (tb) {
        case OB_SUB:
        case OB_MIX:
        case OB_RING:
        case OB_PM:
        case OB_SYNC:
            v->pb += incB;
            if (v->pb >= 1.0f) {
                v->pb -= 1.0f;
                sync = 1;
            }
            break;
        default: break;
        }
        if (tb == OB_PM) {
            b = fm_sin_turns(v->pb + pv[SL_OSCB][3] * 0.5f * v->bprev);
            v->bprev = b;
            pm = b * pv[SL_OSCB][2] * 1.5f;
        }
        if (tb == OB_SYNC && sync)
            v->pa = v->pb * (incA / incB);
        /* OSC A */
        switch (ta) {
        case OA_VA: {
            float ph, s1, w, pw;
            v->pa += incA;
            if (v->pa >= 1.0f)
                v->pa -= 1.0f;
            ph = pm != 0.0f ? wrap1(v->pa + pm) : v->pa;
            s1 = 2.0f * ph - 1.0f - polyblep(ph, incA);
            w = pv[SL_OSCA][2];
            if (w > 0.02f) {
                float sq, ph2;
                pw = w < 0.5f ? 0.5f : 0.5f + (w - 0.5f) * 0.9f;
                ph2 = wrap1(ph - pw + 1.0f);
                sq = (ph < pw ? 1.0f : -1.0f) + polyblep(ph, incA) - polyblep(ph2, incA);
                s1 = w < 0.5f ? s1 + (sq - s1) * (w * 2.0f) : sq;
            }
            if (pv[SL_OSCA][1] > 0.01f) {
                float d = pv[SL_OSCA][1];
                v->pa2 += incA2;
                if (v->pa2 >= 1.0f)
                    v->pa2 -= 1.0f;
                s1 = (s1 + d * (2.0f * v->pa2 - 1.0f - polyblep(v->pa2, incA2))) / (1.0f + d * 0.7f);
            }
            x = s1;
            break;
        }
        case OA_FM: {
            float m;
            v->pa += incA;
            v->pa2 += incA2;
            if (v->pa >= 1.0f)
                v->pa -= 1.0f;
            if (v->pa2 >= 1.0f)
                v->pa2 -= fm_floorf(v->pa2);
            m = fm_sin_turns(v->pa2 + pv[SL_OSCA][3] * 0.35f * v->fb);
            v->fb = m;
            x = fm_sin_turns(v->pa + pm + m * pv[SL_OSCA][2] * pv[SL_OSCA][2] * 1.6f);
            break;
        }
        case OA_FOLD: {
            float s1, ph;
            v->pa += incA;
            if (v->pa >= 1.0f)
                v->pa -= 1.0f;
            ph = v->pa + pm;
            s1 = fm_sin_turns(ph) + pv[SL_OSCA][3] * 0.6f * fm_sin_turns(ph + ph);
            x = fm_sin_turns((s1 * (1.0f + pv[SL_OSCA][1] * 11.0f) + (pv[SL_OSCA][2] - 0.5f) * 2.0f) * 0.25f);
            break;
        }
        case OA_NOISE: {
            float w = vrand(&v->vr);
            v->nlp += (w - v->nlp) * ncol;
            v->pa += incA * 4.0f;
            if (v->pa >= 1.0f) {
                v->pa -= fm_floorf(v->pa);
                if (pv[SL_OSCA][3] > 0.5f) {   /* METAL: the short (93-step) LFSR, tonal */
                    uint16_t bit = (uint16_t)((v->lfsr ^ (v->lfsr >> 1)) & 1u);
                    v->lfsr = (uint16_t)((v->lfsr >> 1) | (bit << 14));
                    v->lfsr = (uint16_t)((v->lfsr & ~(1u << 6)) | (bit << 6));
                    v->nsh = (v->lfsr & 1u) ? 0.8f : -0.8f;
                } else {
                    v->nsh = vrand(&v->vr);
                }
            }
            x = v->nlp + (v->nsh - v->nlp) * pv[SL_OSCA][2];
            break;
        }
        case OA_CHAOS: {
            v->pa += incA;
            if (v->pa >= 1.0f) {
                float r = 3.4f + 0.6f * pv[SL_OSCA][1];
                v->pa -= fm_floorf(v->pa);
                v->chaos = r * v->chaos * (1.0f - v->chaos);
                if (vrand01(&v->vr) < pv[SL_OSCA][3] * 0.03f || v->chaos <= 0.0f || v->chaos >= 1.0f)
                    v->chaos = 0.05f + 0.9f * vrand01(&v->vr);
            }
            v->cy += (2.0f * v->chaos - 1.0f - v->cy) * (1.0f - 0.97f * pv[SL_OSCA][2]);
            x = v->cy;
            break;
        }
        case OA_PATCH:
            x = pbuf[i];
            break;
        default: x = 0.0f; break;
        }
        /* OSC B's sound */
        switch (tb) {
        case OB_SUB: {
            float s = fm_sin_turns(v->pb), q = v->pb < 0.5f ? 1.0f : -1.0f;
            x += (s + (q - s) * pv[SL_OSCB][1]) * pv[SL_OSCB][2];
            break;
        }
        case OB_MIX: {
            float s = 2.0f * v->pb - 1.0f - polyblep(v->pb, incB);
            if (pv[SL_OSCB][3] > 0.05f)
                s = s + ((v->pb < 0.5f ? 1.0f : -1.0f) - s) * pv[SL_OSCB][3];
            x += s * pv[SL_OSCB][2];
            break;
        }
        case OB_RING:
            x *= 1.0f - pv[SL_OSCB][2] + pv[SL_OSCB][2] * fm_sin_turns(v->pb);
            break;
        case OB_NOISE: {
            float w = vrand(&v->vr);
            v->nblp += (w - v->nblp) * ncol;
            x += v->nblp * v->nb * pv[SL_OSCB][1] * 1.5f;
            v->nb *= nbk;
            break;
        }
        default: break;
        }
        /* SHAPE */
        y = x;
        switch (ts) {
        case SH_DRIVE: {
            float g = 1.0f + pv[SL_SHAPE][0] * 20.0f, bias = (pv[SL_SHAPE][1] - 0.5f);
            y = fm_tanhf(x * g + bias) - fm_tanhf(bias);
            v->sh_lp += (y - v->sh_lp) * lpc;
            y = v->sh_lp;
            break;
        }
        case SH_FOLD:
            y = fm_sin_turns((x * (1.0f + pv[SL_SHAPE][0] * 8.0f) + (pv[SL_SHAPE][1] - 0.5f) * 2.0f) * 0.25f);
            break;
        case SH_CRUSH:
            v->sh_ph += sh_inc;
            if (v->sh_ph >= 1.0f) {
                v->sh_ph -= fm_floorf(v->sh_ph);
                v->sh_hold = (float)(int32_t)(x * sh_q) / sh_q;
            }
            y = v->sh_hold;
            break;
        case SH_RECT:
            y = x + ((fm_fabsf(x) * 2.0f - 0.63f) - x) * pv[SL_SHAPE][0];
            y += (pv[SL_SHAPE][1] - 0.5f) * y * y;
            break;
        case SH_WRAP: {
            float z = x * (1.0f + pv[SL_SHAPE][0] * 7.0f) + (pv[SL_SHAPE][1] - 0.5f) * 2.0f;
            y = z - 2.0f * fm_floorf((z + 1.0f) * 0.5f);
            break;
        }
        default: break;
        }
        if (ts != SH_OFF)
            x = x + (y - x) * pv[SL_SHAPE][3];
        /* FILTER */
        switch (tf) {
        case FI_LP:
        case FI_BP:
        case FI_HP:
        case FI_NOTCH: {
            float v3 = x - v->ic2, v1 = f1.a1 * v->ic1 + f1.a2 * v3, v2 = v->ic2 + f1.a2 * v->ic1 + f1.a3 * v3;
            v->ic1 = 2.0f * v1 - v->ic1;
            v->ic2 = 2.0f * v2 - v->ic2;
            x = tf == FI_LP ? v2 : tf == FI_BP ? v1 : tf == FI_HP ? x - f1.k * v1 - v2 : x - f1.k * v1;
            break;
        }
        case FI_ACID: {                  /* the input and the loop saturate softly: it squelches, never explodes */
            float u = fm_clampf(x * 1.4f - lad_k * v->ic4, -3.0f, 3.0f);
            u = u * (27.0f + u * u) / (27.0f + 9.0f * u * u);
            v->ic1 += lad_g * (u - v->ic1);
            v->ic2 += lad_g * (v->ic1 - v->ic2);
            v->ic3 += lad_g * (v->ic2 - v->ic3);
            v->ic4 += lad_g * (v->ic3 - v->ic4);
            x = v->ic4 * (1.0f + lad_k * 0.45f);   /* the bass the resonance takes, given back */
            break;
        }
        case FI_FORMANT: {
            float v3 = x - v->ic2, v1 = f1.a1 * v->ic1 + f1.a2 * v3, v2 = v->ic2 + f1.a2 * v->ic1 + f1.a3 * v3;
            float w3 = x - v->ic4, w1 = f2.a1 * v->ic3 + f2.a2 * w3, w2 = v->ic4 + f2.a2 * v->ic3 + f2.a3 * w3;
            v->ic1 = 2.0f * v1 - v->ic1;
            v->ic2 = 2.0f * v2 - v->ic2;
            v->ic3 = 2.0f * w1 - v->ic3;
            v->ic4 = 2.0f * w2 - v->ic4;
            x = (v1 + 0.7f * w1) * 2.0f;
            break;
        }
        case FI_COMB: {
            float *cb = comb_buf[v - vo], rp = (float)v->cw - comb_d, fr, d;
            uint32_t r0;
            if (rp < 0.0f)
                rp += (float)COMBN;
            r0 = (uint32_t)rp;
            fr = rp - (float)r0;
            d = cb[r0 & (COMBN - 1u)] + (cb[(r0 + 1u) & (COMBN - 1u)] - cb[r0 & (COMBN - 1u)]) * fr;
            v->cdamp += (d - v->cdamp) * 0.6f;
            y = x + comb_fb * v->cdamp;
            cb[v->cw] = fm_flush(fm_clampf(y, -4.0f, 4.0f));
            v->cw = (v->cw + 1u) & (COMBN - 1u);
            x = y * 0.5f;
            break;
        }
        default: break;
        }
        out[i] += x * ramp * gain;
    }
    v->ic1 = fm_flush(v->ic1);
    v->ic2 = fm_flush(v->ic2);
    v->ic3 = fm_flush(v->ic3);
    v->ic4 = fm_flush(v->ic4);
    if (v->s1 == E_IDLE && v->amp_last == 0.0f)
        v->gate = 0;
}

/* ------------------------------------------------------------ FX circuits --- */
/* Each channel's effect is a circuit (patch.h chfx_t, docs/FX_CIRCUITS.md): the four tracks' inserts and the
 * MASTER's. They run a block of CTRL frames at a time, on this core, with the mix. */
chfx_t eng_fx[NCHFX];
static nstate_t fxst[NCHFX] PLAT_POOL;
static int16_t fx_tape[NCHFX][NODE_TAPE] PLAT_POOL;
static volatile uint8_t fx_new[NCHFX];  /* the app put a new circuit there: start it from silence */
static float fx_env[NCHFX], fx_beat;
static uint32_t fx_mquiet;              /* the MASTER's circuit: frames of silence in and out (2 s: it rests) */
static uint32_t fx_rng = 0x1234567u;
static uint8_t fx_was[NTRACK];          /* the track ran its circuit (1) or its sound's own FX (0) last block */

void eng_fx_new(int i)
{
    if (i >= 0 && i < NCHFX)
        fx_new[i] = 1;
}

static int fx_heard(int i)
{
    int j;
    if (!eng_fx[i].on)
        return 0;
    for (j = 0; j < NNODE; j++)
        if (eng_fx[i].node[j].type && eng_fx[i].node[j].type < NNT)
            return 1;
    return 0;
}

/* buf (m <= CTRL frames) through channel i's circuit; push: what the sound adds to its four knobs (the track's
 * FX knobs bent and modulated), lfo: the sound's LFOs */
static void fx_run(int i, float *buf, uint32_t m, const float *push, float lfo1, float lfo2)
{
    float in[CTRL], out[CTRL], lvl = 0.0f;
    nctl_t c;
    uint32_t k;
    if (fx_new[i]) {
        fx_new[i] = 0;
        nodes_reset(&fxst[i], eng_fx[i].seed ^ 0x5EEDu * (uint32_t)(i + 1));
        __builtin_memset(fx_tape[i], 0, sizeof fx_tape[i]);
    }
    if (!fx_heard(i))
        return;
    for (k = 0; k < m; k++) {
        in[k] = buf[k];
        lvl += fm_fabsf(buf[k]);
    }
    fx_env[i] += (lvl / (float)m * 1.6f - fx_env[i]) * 0.08f;
    fx_rng ^= fx_rng << 13;
    fx_rng ^= fx_rng >> 17;
    fx_rng ^= fx_rng << 5;
    c.note_hz = (float)(60u + eng_global.tempo) * (1.0f / 60.0f);   /* r note: the beat */
    c.gate = fx_beat < 0.5f ? 1.0f : 0.0f;                           /* r gate: the beat's first half */
    c.vel = 1.0f;
    c.press = 0.0f;
    c.rnd = (float)(fx_rng >> 8) * (1.0f / 16777216.0f);
    for (k = 0; k < NKNOB; k++)
        c.m[k] = fm_clampf(k01(eng_fx[i].k[k]) + (push ? push[k] : 0.0f), 0.0f, 1.0f);
    c.lfo1 = lfo1;
    c.lfo2 = lfo2;
    c.env1 = fm_minf(fx_env[i], 1.0f);
    c.env2 = c.env1;
    c.in = in;
    c.tape = fx_tape[i];
    nodes_run(eng_fx[i].node, &c, &fxst[i], 0, 0, out, m);
    for (k = 0; k < m; k++)
        buf[k] = out[k];
}

/* ------------------------------------------------------------- the sound's own FX --- */
/* Each track's sound carries a light FX of its own (patch slot FX: ECHO, COMB, DECIM, STUTTER, RING, CODEC,
 * CHORUS, PHASER), as in 0.1. It runs whenever the track's circuit is off, which it is unless the player turns it
 * on (0.2.3: the circuits cost too much to run on every channel). */
/* CODEC: a lossy codec gone wrong, of our own. The track cut in frames (32, 64 or 128); each frame taken apart in
 * a Haar transform (halves and differences, level by level), its fine detail thrown away first as RATE falls (the
 * metallic smear of a starved bitrate), the rest quantized, and put back together. LOSS: frames lost, as packets
 * are, and covered as a cheap decoder would: the last frame again, the last frame backwards, silence, or its average
 * held. The rate wanders by itself a little (the codec adapting). A frame late (1.5 ms at 64). */
#define CDC_MAX 128
/* its five frames live in the track's tape (fx_tape: the circuit's, unused while the sound's own FX runs) */
#define CDC_F(ti, k) ((float *)(void *)fx_tape[ti] + (k) * CDC_MAX)
#define cdc_in(ti) CDC_F(ti, 0)
#define cdc_out(ti) CDC_F(ti, 1)
#define cdc_prev(ti) CDC_F(ti, 2)
static uint32_t cdc_pos[NTRACK], cdc_n[NTRACK] = {64, 64, 64, 64};
static float cdc_drift[NTRACK];
static void cdc_frame(int ti, float rate, float loss)
{
    float *x = CDC_F(ti, 3), *tmp = CDC_F(ti, 4);
    uint32_t N = cdc_n[ti], len, k, lvl;
    float T;
    cdc_drift[ti] = fm_clampf(cdc_drift[ti] + (frand01() - 0.5f) * 0.12f, -0.3f, 0.3f);
    rate = fm_clampf(rate + cdc_drift[ti] * 0.5f, 0.0f, 1.0f);
    if (frand01() < loss * loss) {       /* a frame lost: covered */
        uint32_t how = (uint32_t)(frand01() * 4.0f);
        float m = 0.0f;
        for (k = 0; k < N; k++)
            m += cdc_prev(ti)[k];
        m /= (float)N;
        for (k = 0; k < N; k++)
            cdc_out(ti)[k] = how == 0 ? cdc_prev(ti)[k] : how == 1 ? cdc_prev(ti)[N - 1u - k] : how == 2 ? 0.0f : m;
        return;
    }
    for (k = 0; k < N; k++)
        x[k] = cdc_in(ti)[k];
    for (len = N; len > 1u; len >>= 1) { /* taken apart */
        uint32_t h = len >> 1;
        for (k = 0; k < h; k++) {
            tmp[k] = (x[2u * k] + x[2u * k + 1u]) * 0.5f;
            tmp[h + k] = (x[2u * k] - x[2u * k + 1u]) * 0.5f;
        }
        for (k = 0; k < len; k++)
            x[k] = tmp[k];
    }
    T = (1.0f - rate) * (1.0f - rate) * 0.5f;
    for (len = N, lvl = 0; len > 1u; len >>= 1, lvl++) {   /* the finest detail first, kept least */
        uint32_t h = len >> 1;
        float thr = T * fm_exp2f(-(float)lvl * 0.7f), step = thr * 0.8f + 0.004f;
        for (k = h; k < len; k++) {
            float c = x[k];
            x[k] = fm_fabsf(c) < thr ? 0.0f : (float)(int32_t)(c / step + (c < 0.0f ? -0.5f : 0.5f)) * step;
        }
    }
    for (len = 2; len <= N; len <<= 1) { /* and put back */
        uint32_t h = len >> 1;
        for (k = 0; k < h; k++) {
            tmp[2u * k] = x[k] + x[h + k];
            tmp[2u * k + 1u] = x[k] - x[h + k];
        }
        for (k = 0; k < len; k++)
            x[k] = tmp[k];
    }
    for (k = 0; k < N; k++) {
        cdc_out(ti)[k] = x[k];
        cdc_prev(ti)[k] = x[k];
    }
}

static void track_fx(int ti, float *buf, uint32_t n, const float *pv)
{
    track_t *t = &tr[ti];
    int16_t *fb = fx_tape[ti];           /* (the circuit's tape: the same 6144 samples the echo had) */
    uint8_t type = eng_patch[ti].slot[SL_FX].type;
    uint32_t i;
    float mix = pv[3];
    switch (type) {
    case FX_ECHO: {
        float d = 64.0f + pv[0] * pv[0] * (float)(NODE_TAPE - 600u), fbk = pv[1] * 0.92f, wow = pv[2] * 180.0f;
        for (i = 0; i < n; i++) {
            float rp, fr, e;
            uint32_t r0;
            t->wow_ph = wrap1(t->wow_ph + 0.7f * ISR);
            rp = (float)t->fw - d - wow * (1.0f + fm_sin_turns(t->wow_ph));
            while (rp < 0.0f)
                rp += (float)NODE_TAPE;
            r0 = (uint32_t)rp;
            fr = rp - (float)r0;
            e = ((float)fb[r0 & (NODE_TAPE - 1u)] + ((float)fb[(r0 + 1u) & (NODE_TAPE - 1u)] - (float)fb[r0 & (NODE_TAPE - 1u)]) * fr) * (1.0f / 12000.0f);
            t->fx_lp += (e - t->fx_lp) * 0.45f;
            fb[t->fw & (NODE_TAPE - 1u)] = (int16_t)(fm_clampf(buf[i] + t->fx_lp * fbk, -2.7f, 2.7f) * 12000.0f);
            t->fw++;
            buf[i] += t->fx_lp * mix;
        }
        break;
    }
    case FX_COMB: {
        float d = SR / (40.0f * fm_exp2f(pv[0] * 7.0f)), fbk = pv[1] * 0.96f, damp = 1.0f - pv[2] * 0.9f;
        for (i = 0; i < n; i++) {
            float rp = (float)t->fw - d, e;
            uint32_t r0;
            if (rp < 0.0f)
                rp += (float)NODE_TAPE;
            r0 = (uint32_t)rp;
            e = (float)fb[r0 & (NODE_TAPE - 1u)] * (1.0f / 12000.0f);
            t->fx_lp += (e - t->fx_lp) * damp;
            fb[t->fw & (NODE_TAPE - 1u)] = (int16_t)(fm_clampf(buf[i] + t->fx_lp * fbk, -2.7f, 2.7f) * 12000.0f);
            t->fw++;
            buf[i] += t->fx_lp * mix;
        }
        break;
    }
    case FX_DECIM: {
        float inc = fm_exp2f(-pv[0] * 7.0f), q = fm_exp2f(15.0f - pv[1] * 13.5f);
        for (i = 0; i < n; i++) {
            t->fx_ph += inc;
            if (t->fx_ph >= 1.0f) {
                t->fx_ph -= fm_floorf(t->fx_ph);
                t->fx_hold = (float)(int32_t)(buf[i] * q) / q;
            }
            buf[i] += (t->fx_hold - buf[i]) * mix;
        }
        break;
    }
    case FX_STUTTER: {
        uint32_t len = (uint32_t)(441.0f * fm_exp2f(pv[0] * 4.0f));   /* 10 ms .. 160 ms */
        float speed = fm_exp2f((pv[2] - 0.5f) * 2.0f);
        for (i = 0; i < n; i++) {
            float x = buf[i];
            fb[t->fw & (NODE_TAPE - 1u)] = (int16_t)(fm_clampf(x, -2.7f, 2.7f) * 12000.0f);
            t->fw++;
            if (t->st_cnt == 0u) {        /* a slice boundary: repeat the last slice, or not */
                t->st_len = len;
                t->st_cnt = len;
                if (frand01() < pv[1]) {
                    if (!t->st_on) {
                        t->st_start = t->fw - len;
                        t->st_pos = 0.0f;
                    }
                    t->st_on = 1;
                } else {
                    t->st_on = 0;
                }
            }
            t->st_cnt--;
            if (t->st_on) {
                uint32_t k = (uint32_t)t->st_pos;
                float r = (float)fb[(t->st_start + k) & (NODE_TAPE - 1u)] * (1.0f / 12000.0f);
                t->st_pos += speed;
                if (t->st_pos >= (float)t->st_len)
                    t->st_pos -= (float)t->st_len;
                buf[i] = x + (r - x) * mix;
            }
        }
        break;
    }
    case FX_CODEC:
        for (i = 0; i < n; i++) {
            uint32_t p = cdc_pos[ti];
            float y = cdc_out(ti)[p];
            cdc_in(ti)[p] = buf[i];
            if (++p >= cdc_n[ti]) {      /* a whole frame: through the codec */
                cdc_frame(ti, pv[0], pv[1]);
                cdc_n[ti] = pv[2] < 0.33f ? 32u : pv[2] < 0.66f ? 64u : 128u;
                p = 0;
            }
            cdc_pos[ti] = p;
            buf[i] += (y - buf[i]) * mix;
        }
        break;
    case FX_CHORUS: {                    /* two taps swaying around 5..20 ms, a little fed back */
        float rate = 0.08f + pv[0] * pv[0] * 5.0f, depth = pv[1] * 300.0f, fbk = pv[2] * 0.6f;
        for (i = 0; i < n; i++) {
            float y = 0.0f;
            int k;
            t->mod_ph = wrap1(t->mod_ph + rate * ISR);
            for (k = 0; k < 2; k++) {
                float rp = (float)t->fw - 300.0f - depth * (1.0f + fm_sin_turns(t->mod_ph + 0.5f * (float)k)), fr;
                uint32_t r0;
                if (rp < 0.0f)
                    rp += (float)NODE_TAPE;
                r0 = (uint32_t)rp;
                fr = rp - (float)r0;
                y += ((float)fb[r0 & (NODE_TAPE - 1u)] + ((float)fb[(r0 + 1u) & (NODE_TAPE - 1u)] - (float)fb[r0 & (NODE_TAPE - 1u)]) * fr) *
                     (1.0f / 12000.0f);
            }
            y *= 0.5f;
            fb[t->fw & (NODE_TAPE - 1u)] = (int16_t)(fm_clampf(buf[i] + y * fbk, -2.7f, 2.7f) * 12000.0f);
            t->fw++;
            buf[i] += (y - buf[i]) * mix * 0.5f;
        }
        break;
    }
    case FX_PHASER: {                    /* four all-passes swept 200 Hz .. 4 kHz: the notches move */
        float rate = 0.05f + pv[0] * pv[0] * 4.0f, depth = pv[1], fbk = pv[2] * 0.85f, a, w;
        int k;
        t->mod_ph = wrap1(t->mod_ph + rate * (float)n * ISR);
        w = 3.14159265f * 200.0f * fm_exp2f(depth * 4.3f * 0.5f * (1.0f + fm_sin_turns(t->mod_ph))) * ISR;
        a = (w - 1.0f) / (w + 1.0f);     /* tan(w) ~ w down here */
        for (i = 0; i < n; i++) {
            float x = buf[i] + t->ap_y * fbk, y = x;
            for (k = 0; k < 4; k++) {    /* y = -a x + (x1 + a y1), folded in one state */
                float v = y - a * t->ap[k];
                float out = a * v + t->ap[k];
                t->ap[k] = v;
                y = out;
            }
            t->ap_y = fm_flush(y);
            buf[i] += (y - buf[i]) * mix * 0.5f;
        }
        for (k = 0; k < 4; k++)
            t->ap[k] = fm_flush(t->ap[k]);
        break;
    }
    case FX_RING: {
        float inc = 20.0f * fm_exp2f(pv[0] * 10.0f) * ISR;
        for (i = 0; i < n; i++) {
            t->fx_ph = wrap1(t->fx_ph + inc);
            buf[i] += (buf[i] * fm_sin_turns(t->fx_ph) - buf[i]) * mix;
        }
        break;
    }
    default: break;
    }
}

/* ------------------------------------------------------------------- render --- */
static void biquad_lp(float *c, float hz)   /* Butterworth: b0 b1 b2 a1 a2 (b1 = 2 b0, b2 = b0) */
{
    float w = fm_tanf(3.14159265f * hz * ISR), n = 1.0f / (1.0f + 1.41421356f * w + w * w);
    c[0] = w * w * n;
    c[1] = 2.0f * (w * w - 1.0f) * n;
    c[2] = (1.0f - 1.41421356f * w + w * w) * n;
}
static float led_c[3], a5_c;

void eng_init(void)
{
    __builtin_memset(vo, 0, sizeof vo);
    __builtin_memset(tr, 0, sizeof tr);
    biquad_lp(led_c, 3275.0f);
    a5_c = 1.0f - fm_expf(-6.2831853f * 4900.0f * ISR);
    bus_init();
    nodes_init();
}

int eng_active(void)
{
    int i, n = 0;
    for (i = 0; i < ENG_VOICES; i++)
        n += vo[i].s1 != E_IDLE;
    return n;
}
uint32_t eng_meter(int track) { return (uint32_t)(fm_clampf(tr[track & 3].meter, 0.0f, 1.0f) * 1000.0f); }
float eng_lfo(int track, int i) { return tr[track & 3].lval[i & 1]; }
uint32_t eng_hits(int track) { return tr[track & 3].hits; }

uint32_t eng_scope(int16_t *dst, uint32_t n)
{
    uint32_t w = scope_w, start = (w - n - 200u) & (ENG_SCOPE - 1u), k, i;
    for (k = 0; k < 200u; k++) {          /* a rising zero crossing, so the wave stands still */
        uint32_t a = (start + k) & (ENG_SCOPE - 1u), b = (a + 1u) & (ENG_SCOPE - 1u);
        if (scope_buf[a] < 0 && scope_buf[b] >= 0) {
            start = b;
            break;
        }
    }
    for (i = 0; i < n; i++)
        dst[i] = scope_buf[(start + i) & (ENG_SCOPE - 1u)];
    return n;
}

static void events(void)
{
    while (evq_r != evq_w) {
        ev_t e = evq[evq_r];
        evq_r = (evq_r + 1u) & 63u;
        if (e.kind == EV_NOTE) {
            if (e.val)
                eng_note_on(e.track, e.note, e.val);
            else
                eng_note_off(e.track, e.note);
        } else if (e.kind == EV_PRESS) {
            press(e.track, e.note, e.val);
        } else {
            eng_all_off();
        }
    }
}

/* the voices for the whole block, each core into its own buffers; LFOs are stepped first, a value a block of CTRL */
#define MAXB 256u
#define MAXC (MAXB / CTRL)
static float vb[2][NTRACK][MAXB];
static float lv[MAXC][NTRACK][2];
static uint32_t job_n, job_mask[2];
static int two_cores;

static void voices_job(uint32_t core)
{
    uint32_t vi, done, c;
    __builtin_memset(vb[core], 0, sizeof vb[0]);
    for (vi = 0; vi < ENG_VOICES; vi++) {
        voice_t *v = &vo[vi];
        if (!(job_mask[core] >> vi & 1u))
            continue;
        for (done = 0, c = 0; done < job_n; done += CTRL, c++) {
            uint32_t m = job_n - done < CTRL ? job_n - done : CTRL;
            voice_run(v, vb[core][v->track] + done, m, lv[c][v->track]);
        }
    }
}

void eng_two_cores(int on) { two_cores = on; }

static void render_block(int32_t *lr, uint32_t n, float gain);
void eng_render(int32_t *lr, uint32_t n, float gain)
{
    while (n) {
        uint32_t m = n < MAXB ? n : MAXB;
        render_block(lr, m, gain);
        lr += 2u * m;
        n -= m;
    }
}

static void render_block(int32_t *lr, uint32_t n, float gain)
{
    static float tb[NTRACK][CTRL];
    const global_t *g = &eng_global;
    uint32_t done = 0, c, k = 0;
    float out_gain = gain * 8300000.0f;
    int on2, vi, ti;
    PT(p0);
#ifdef PLAT_HOST
    eng_pc[0]++;
    eng_pc[1] += n < 64u;
#endif
    events();
    /* the LFOs for each block of CTRL, before the voices read them */
    for (done = 0, c = 0; done < n; done += CTRL, c++)
        for (ti = 0; ti < NTRACK; ti++) {
            uint32_t m = n - done < CTRL ? n - done : CTRL;
            lfo_step(&tr[ti], &eng_patch[ti], (float)m * ISR);
            lv[c][ti][0] = tr[ti].lval[0];
            lv[c][ti][1] = tr[ti].lval[1];
        }
    /* the sounding voices, dealt to the two cores in turn */
    job_n = n;
    job_mask[0] = job_mask[1] = 0;
    {                                    /* by what each costs (its track's graph, NODE_COST, over the chain's own):
                                          * the dearest first, each to the core with less so far; the second core on
                                          * a tie (the first has the mix too) */
        int tc[NTRACK], vc[ENG_VOICES], ord[ENG_VOICES], nv = 0, load[2] = {0, 0}, a, b;
        for (a = 0; a < NCHFX; a++)      /* the FX circuits run here, with the mix */
            if (fx_heard(a))
                load[0] += graph_cost(eng_fx[a].node) + 20;
        for (ti = 0; ti < NTRACK; ti++)
            tc[ti] = 60 + (eng_patch[ti].slot[SL_OSCA].type == OA_PATCH ? graph_cost(eng_patch[ti].node) : 0);
        for (vi = 0; vi < ENG_VOICES; vi++)
            if (vo[vi].s1 != E_IDLE || vo[vi].amp_last > 0.0f) {
                vc[vi] = tc[vo[vi].track & (NTRACK - 1)];
                for (a = nv++; a > 0 && vc[ord[a - 1]] < vc[vi]; a--)
                    ord[a] = ord[a - 1];
                ord[a] = vi;
            }
        for (a = 0; a < nv; a++) {
            b = load[1] <= load[0];
            load[b] += vc[ord[a]];
            job_mask[b] |= 1u << ord[a];
            k++;
        }
    }
    if (!two_cores) {
        job_mask[0] |= job_mask[1];
        job_mask[1] = 0;
    }
    on2 = job_mask[1] && plat_cpu2_on() && plat_cpu2_run(voices_job, 1u);
    voices_job(0);
    if (job_mask[1] && (!on2 || plat_cpu2_wait() != 0))
        voices_job(1);                   /* it did not take it, or dropped it: here */
    if (!job_mask[1])
        __builtin_memset(vb[1], 0, sizeof vb[1]);
    PT(p1);
    PADD(0, p0, p1);
    done = 0;
    while (done < n) {
        uint32_t m = n - done < CTRL ? n - done : CTRL, i;
        float prate = 3500.0f * fm_exp2f(k01(g->rate) * 3.04f) * ISR;   /* 3.5 .. 28.9 kHz */
        float stereo = k01(g->stereo), drive = 1.0f + k01(g->drive) * 5.0f;
        float tl[NTRACK], trr[NTRACK], tlev[NTRACK];
        float bl[CTRL], br[CTRL], bes[CTRL], bss[CTRL], bkey[CTRL];
        c = done / CTRL;
        for (ti = 0; ti < NTRACK; ti++)
            for (i = 0; i < m; i++)
                tb[ti][i] = vb[0][ti][done + i] + vb[1][ti][done + i];
        for (ti = 0; ti < NTRACK; ti++) {
            const patch_t *p = &eng_patch[ti];
            track_t *t = &tr[ti];
            float src[NMS], pv[NSLOT][NKNOB], pm, lvl, pan, level, peak = 0.0f, in_abs = 0.0f;
            for (i = 0; i < m; i++)
                in_abs += fm_fabsf(tb[ti][i]);
            if (in_abs < 1e-7f && t->quiet > 44100u) {   /* nothing in, its tail long gone: it costs nothing */
                tlev[ti] = tl[ti] = trr[ti] = 0.0f;
                t->meter *= 0.93f;
                continue;
            }
            sources(&vo[t->last_voice], lv[c][ti], src);
            modulate(p, src, pv, &pm, &lvl, &pan);
            {                            /* the channel's circuit: the sound's FX knobs push its knobs */
                float push[NKNOB];
                for (i = 0; i < NKNOB; i++)
                    push[i] = pv[SL_FX][i] - k01(p->slot[SL_FX].k[i]);
                if (fx_heard(ti) != fx_was[ti]) {   /* circuit <-> the sound's own FX: the shared tape cleared */
                    fx_was[ti] = (uint8_t)fx_heard(ti);
                    __builtin_memset(fx_tape[ti], 0, sizeof fx_tape[ti]);
                    t->fx_lp = t->fx_hold = t->ap_y = 0.0f;
                    t->st_on = 0;
                    t->st_cnt = 0;
                    for (i = 0; i < 4; i++)
                        t->ap[i] = 0.0f;
                    cdc_pos[ti] = 0;
                    fx_new[ti] = 1;
                }
                if (fx_was[ti])
                    fx_run(ti, tb[ti], m, push, t->lval[0], t->lval[1]);
                else
                    track_fx(ti, tb[ti], m, pv[SL_FX]);
            }
            level = k01(p->level);
            level = level * level * lvl;
            tlev[ti] = level;
            if (g->paula) {               /* 6-bit volume, Amiga sides: 1 and 4 left, 2 and 3 right */
                float side = (ti == 0 || ti == 3) ? 1.0f : -1.0f;
                level = (float)(int32_t)(level * 64.0f) * (1.0f / 64.0f);
                tl[ti] = level * (1.0f + side * stereo) * 0.72f;
                trr[ti] = level * (1.0f - side * stereo) * 0.72f;
            } else {
                tl[ti] = level * fm_cosf(pan * 1.5707963f) * 1.41f;
                trr[ti] = level * fm_sinf(pan * 1.5707963f) * 1.41f;
            }
            {                            /* DJ: the deck's filter, 12 dB, a low pass to the left, a high pass right */
                float f = eng_dj_filt[ti];
                if (f < -0.02f || f > 0.02f || t->dj_a != 0.0f) {
                    float c = f < 0.0f ? fm_exp2f(f * 7.0f) * 0.9f : 0.002f + f * f * 0.5f;
                    for (i = 0; i < m; i++) {
                        float x = tb[ti][i];
                        t->dj_a = fm_flush(t->dj_a + (x - t->dj_a) * c);
                        t->dj_b = fm_flush(t->dj_b + (t->dj_a - t->dj_b) * c);
                        if (f < -0.02f)
                            tb[ti][i] = t->dj_b;
                        else if (f > 0.02f)
                            tb[ti][i] = x - t->dj_b;
                    }
                    if (f >= -0.02f && f <= 0.02f)
                        t->dj_a = t->dj_b = 0.0f;
                }
            }
            for (i = 0; i < m; i++) {
                float x = tb[ti][i], y;
                y = x - t->dc_x + 0.9985f * t->dc_y;   /* DC out */
                t->dc_x = x;
                t->dc_y = fm_flush(y);
                x = y;
                if (g->paula) {           /* the channel's own rate, 8 bits */
                    t->pa_ph += prate;
                    if (t->pa_ph >= 1.0f) {
                        t->pa_ph -= fm_floorf(t->pa_ph);
                        t->pa_hold = (float)(int32_t)(fm_clampf(x, -1.0f, 0.992f) * 128.0f) * (1.0f / 128.0f);
                    }
                    x = t->pa_hold;
                }
                tb[ti][i] = x;
                if (fm_fabsf(x * level) > peak)
                    peak = fm_fabsf(x * level);
            }
            t->meter = peak > t->meter ? peak : t->meter * 0.93f;
            if (peak < 1e-5f && in_abs < 1e-7f)
                t->quiet += m;
            else
                t->quiet = 0;
        }
        {                                /* the dry mix, and what goes to the SPACE bus */
            float se[NTRACK], ss[NTRACK];
            for (ti = 0; ti < NTRACK; ti++) {
                se[ti] = tlev[ti] * k01(g->send_echo[ti]) * eng_send_scale[ti];
                ss[ti] = tlev[ti] * fm_minf(k01(g->send_space[ti]) * eng_send_scale[ti], 1.2f);
            }
            for (i = 0; i < m; i++) {
                float l = 0.0f, r = 0.0f, e = 0.0f, sp = 0.0f;
                for (ti = 0; ti < NTRACK; ti++) {
                    float x = tb[ti][i];
                    l += x * tl[ti];
                    r += x * trr[ti];
                    e += x * se[ti];
                    sp += x * ss[ti];
                }
                bl[i] = l;
                br[i] = r;
                bes[i] = e;
                bss[i] = sp;
                bkey[i] = tb[0][i] * tlev[0];
            }
            if (stem_stride) {           /* the stems: each track as it goes into the mix */
                float sg = out_gain * (1.0f / 256.0f);
                uint32_t i0 = 0;
                while (i0 < m) {
                    uint32_t run = 0, j;
                    int16_t *p = plat_usb_ch(stem_off + done + i0, &run);
                    if (!p || !run)
                        break;
                    if (run > m - i0)
                        run = m - i0;
                    for (j = 0; j < run; j++, p += stem_stride)
                        for (ti = 0; ti < NTRACK; ti++) {
                            float x = usb_stems ? tb[ti][i0 + j] * sg : 0.0f;
                            if (usb_pulses) {    /* VIDEO: the stems mono (3..6), the hits as pulses (7..10) */
                                p[ti] = (int16_t)fm_clampf(x * 0.5f * (tl[ti] + trr[ti]), -32767.0f, 32767.0f);
                                p[4 + ti] = (int16_t)(tr[ti].pulse * 29000.0f);   /* (under full scale) */
                                tr[ti].pulse = fm_flush(tr[ti].pulse * 0.99981f);   /* ~0.12 s to a third */
                                continue;
                            }
                            p[2 * ti] = (int16_t)fm_clampf(x * tl[ti], -32767.0f, 32767.0f);
                            p[2 * ti + 1] = (int16_t)fm_clampf(x * trr[ti], -32767.0f, 32767.0f);
                        }
                    i0 += run;
                }
            }
            if (!stem_stride || !usb_pulses)   /* nobody reads them: they fall all the same */
                for (ti = 0; ti < NTRACK; ti++)
                    tr[ti].pulse = fm_flush(tr[ti].pulse * fm_expf(-(float)m * (1.0f / 5292.0f)));
            {
                PT(b0);
                bus_run(bes, bss, bkey, bl, br, m);
                PT(b1);
                PADD(2, b0, b1);
            }
            if (fx_heard(FX_MASTER)) {   /* the MASTER's circuit, on the middle; the sides kept */
                float mid[CTRL], wet[CTRL], a = 0.0f;
                for (i = 0; i < m; i++) {
                    wet[i] = mid[i] = 0.5f * (bl[i] + br[i]);
                    a += fm_fabsf(bl[i]) + fm_fabsf(br[i]);
                }
                fx_mquiet = a < 1e-6f ? fx_mquiet + m : 0u;
                if (fx_mquiet > 88200u)  /* silence in for 2 s, and none of its own tail coming out: it rests */
                    fx_mquiet = 88201u;
                else {
                    fx_run(FX_MASTER, wet, m, 0, 0.0f, 0.0f);
                    for (i = 0; i < m; i++)
                        if (fm_fabsf(wet[i]) > 1e-5f)
                            fx_mquiet = 0u;   /* (its tail still sounding: on) */
                }
                for (i = 0; i < m; i++) {
                    bl[i] += wet[i] - mid[i];
                    br[i] += wet[i] - mid[i];
                }
            } else
                fx_run(FX_MASTER, bl, 0, 0, 0.0f, 0.0f);
            fx_beat += (float)m * ISR * (float)(60u + g->tempo) * (1.0f / 60.0f);
            fx_beat -= fm_floorf(fx_beat);
        }
        for (i = 0; i < m; i++) {
            float l = bl[i], r = br[i];
            if (g->paula && g->a500) {    /* the A500's fixed RC filter */
                a5_l += (l - a5_l) * a5_c;
                a5_r += (r - a5_r) * a5_c;
                l = a5_l;
                r = a5_r;
            }
            if (g->paula && g->led) {     /* the LED filter: 2-pole Butterworth at 3.3 kHz */
                float yl = led_c[0] * (l + 2.0f * led_l[0] + led_l[1]) - led_c[1] * led_l[2] - led_c[2] * led_l[3];
                float yr = led_c[0] * (r + 2.0f * led_r[0] + led_r[1]) - led_c[1] * led_r[2] - led_c[2] * led_r[3];
                led_l[1] = led_l[0];
                led_l[0] = l;
                led_l[3] = led_l[2];
                led_l[2] = fm_flush(yl);
                led_r[1] = led_r[0];
                led_r[0] = r;
                led_r[3] = led_r[2];
                led_r[2] = fm_flush(yr);
                l = yl;
                r = yr;
            }
            if (bus_dj_on())            /* DJ mode: the master kept for the scratch, or scratched */
                bus_dj_sample(&l, &r);
            l = fm_tanhf(l * drive) * 0.9f;
            r = fm_tanhf(r * drive) * 0.9f;
            scope_buf[scope_w] = (int16_t)((l + r) * 16000.0f);
            scope_w = (scope_w + 1u) & (ENG_SCOPE - 1u);
            lr[2 * (done + i)] = (int32_t)(l * out_gain);
            lr[2 * (done + i) + 1] = (int32_t)(r * out_gain);
        }
        done += m;
    }
    stem_off += n;
#ifdef PLAT_HOST
    {
        PT(p9);
        PADD(3, p0, p9);
        PADD(1, p1, p9);
    }
#endif
}

uint32_t eng_fx_probe(int ch, int node, float *dst, uint32_t n)
{
    uint32_t i;
    if (n > NODE_BLOCK)
        n = NODE_BLOCK;
    for (i = 0; i < n; i++)
        dst[i] = ch >= 0 && ch < NCHFX && node >= 0 && node < NNODE ? fxst[ch].out[node][i] : 0.0f;
    return n;
}

uint32_t eng_node_probe(int track, int node, float *dst, uint32_t n)
{
    const voice_t *v = &vo[tr[track].last_voice];
    uint32_t i;
    if (n > NODE_BLOCK)
        n = NODE_BLOCK;
    for (i = 0; i < n; i++)
        dst[i] = v->track == track && node >= 0 && node < NNODE ? nst[v - vo].out[node][i] : 0.0f;
    return n;
}
