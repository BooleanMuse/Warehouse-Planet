/* SPDX-License-Identifier: MPL-2.0
 * Warehouser Companion: the firmware's sound (the app/dsp sources, built beside this) and its generator (app/gen.h, here),
 * with the few platform calls they make answered here: the data area is a RAM copy (the user's samples), one core,
 * no USB stems. */
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <stdatomic.h>
#include "plat.h"
#include "fastmath.h"
#include "dsp/engine.h"
#include "dsp/nodes.h"
#include "dsp/smp.h"
#include "gen.h"
#include "core.h"

/* ---------------------------------------------------------- the platform --- */
#define FLASH_LO 0x97000u
#define FLASH_HI 0xFC000u
static uint8_t flash[FLASH_HI - FLASH_LO];

const uint8_t *plat_data(uint32_t off) { return off >= FLASH_LO && off < FLASH_HI ? flash + (off - FLASH_LO) : 0; }
int plat_data_erase(uint32_t off)
{
    if (off < FLASH_LO || off + 0x1000u > FLASH_HI)
        return -1;
    memset(flash + (off & ~0xFFFu) - FLASH_LO, 0xFF, 0x1000u);
    return 0;
}
int plat_data_write(uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    if (off < FLASH_LO || off + n > FLASH_HI)
        return -1;
    for (i = 0; i < n; i++)
        flash[off - FLASH_LO + i] &= ((const uint8_t *)src)[i];
    return 0;
}
uint32_t plat_ms(void) { return (uint32_t)((uint64_t)clock() * 1000u / CLOCKS_PER_SEC); }
int16_t *plat_usb_ch(uint32_t off, uint32_t *run) { (void)off; *run = 0; return 0; }
int plat_cpu2_set(int on) { (void)on; return -1; }
int plat_cpu2_on(void) { return 0; }
int plat_cpu2_run(void (*fn)(uint32_t), uint32_t arg) { (void)fn; (void)arg; return 0; }
int plat_cpu2_wait(void) { return 0; }

static atomic_flag lk = ATOMIC_FLAG_INIT;
static void lock(void) { while (atomic_flag_test_and_set_explicit(&lk, memory_order_acquire)) { } }
static void unlock(void) { atomic_flag_clear_explicit(&lk, memory_order_release); }

/* ---------------------------------------------------------- the generator --- */
void core_dice(sound_t *s, int role, uint32_t seed) { gen_sound(s, role % NROLE, seed | 1u); }
void core_mutate(sound_t *s, int amount, uint32_t seed)
{
    g_rng = seed | 1u;
    gen_mutate(s, amount);
}
int core_level(sound_t *s) { return g_level(&s->p, s->role % NROLE); }
void core_style(int style) { g_style = (uint8_t)((unsigned)style % NSTYLE); }
void core_recipes(const recipes_t *r)
{
    if (r)
        g_rcps = *r;
    else
        memset(&g_rcps, 0, sizeof g_rcps);
}
void core_name(char *d, int role, uint32_t seed)
{
    g_rng = seed | 1u;
    g_name(d, role % NROLE);
}
void core_name_mut(char *d, int letters, uint32_t seed)
{
    g_rng = seed | 1u;
    g_name_mut(d, letters);
}

/* ------------------------------------------------------------- the player --- */
typedef struct {
    life_t l, own;                       /* l: played (a pattern drawn anew each time round from own) */
    uint32_t seed;
    int note;                            /* sounding, -1 none */
    int32_t off_in;
    uint8_t slid, pos, on;
} prun_t;
static prun_t run[NTRACK];
static int playing, key, mode = 3, tempo = 60;
static float six_left;
static uint32_t six_n, prng = 0x1234567u;
static float six_len(void) { return 44100.0f * 60.0f / (float)(60 + tempo) / 4.0f; }
static uint32_t pr_u(void)
{
    prng ^= prng << 13;
    prng ^= prng >> 17;
    prng ^= prng << 5;
    return prng;
}

void core_track(int t, const sound_t *s, int level, int pan)
{
    patch_t p;
    if (t < 0 || t >= NTRACK)
        return;
    bend_apply(s, &p);
    p.level = (uint8_t)g_clamp((int)((float)p.level * (float)level * 0.01f), 0, 127);
    p.pan = (uint8_t)pan;
    lock();
    eng_patch[t] = p;
    run[t].l = run[t].own = s->life;
    run[t].seed = s->seed;
    run[t].on = 1;
    unlock();
}
void core_global(const global_t *g)
{
    lock();
    eng_global = *g;
    unlock();
}
void core_note(int t, int note, int vel)
{
    lock();
    if (vel)
        eng_note_on(t, note, vel);
    else
        eng_note_off(t, note);
    unlock();
}
static void all_off(void)
{
    int t;
    eng_all_off();
    for (t = 0; t < NTRACK; t++)
        run[t].note = -1, run[t].slid = 0;
}
void core_all_off(void)
{
    lock();
    all_off();
    unlock();
}
void core_play(int on)
{
    lock();
    all_off();
    playing = on;
    six_left = 0.0f;
    six_n = 0;
    unlock();
}
void core_harmony(int k, int m, int tp)
{
    lock();
    key = k % 12;
    mode = m % NMODE;
    tempo = tp;
    eng_global.tempo = (uint8_t)tp;
    unlock();
}
int core_playing(void) { return playing; }
int core_pos(int t) { return t >= 0 && t < NTRACK ? run[t].pos : 0; }

static void step(int t)                  /* app.c run_step, without LIFE, VARY, chords, ratchets (patterns: as there) */
{
    prun_t *r = &run[t];
    life_t *l = &r->l;
    int div = l->div ? l->div : 1, steps = l->steps ? l->steps : 16, i, note, vel, slid = r->slid;
    if (!r->on || six_n % (uint32_t)div)
        return;
    i = (int)((six_n / (uint32_t)div) % (uint32_t)steps);
    r->pos = (uint8_t)i;
    if (i == 0 && (r->own.flags & LF_PAT))
        pat_pass(l, &r->own, six_n / (uint32_t)(div * steps), r->seed);
    if (!(l->trig >> i & 1u) || pr_u() % 128u > l->prob)
        return;
    vel = (l->acc >> i & 1u) ? 122 : 88;
    note = (l->flags & LF_TONAL) ? l->root + key + deg_semi(mode, l->note[i]) : l->root + l->note[i];
    if (l->up >> i & 1u)
        note += 12;
    note = g_clamp(note, 0, 127);
    if (slid && r->note >= 0) {          /* a slide: the new note before the old one goes (legato, glide) */
        eng_note_on(t, note, vel);
        if (r->note != note)
            eng_note_off(t, r->note);
    } else {
        if (r->note >= 0)
            eng_note_off(t, r->note);
        eng_note_on(t, note, vel);
    }
    r->note = note;
    r->slid = (uint8_t)(l->slide >> i & 1u);
    r->off_in = (int32_t)(six_len() * (float)div * (float)(l->len ? l->len : 8) / 16.0f);
    if (r->slid)
        r->off_in = (int32_t)(six_len() * (float)div * 4.0f / 3.0f);
}

void core_render(float *lr, int frames)
{
    static int32_t buf[2 * 256];
    int t, i;
    lock();
    while (frames > 0) {
        int n = frames > 256 ? 256 : frames;
        if (playing) {
            if (six_left <= 0.0f) {
                for (t = 0; t < NTRACK; t++)
                    step(t);
                six_n++;
                six_left += six_len();
            }
            if ((float)n > six_left)
                n = (int)six_left + 1;
            for (t = 0; t < NTRACK; t++)
                if (run[t].note >= 0 && run[t].off_in < n)
                    n = run[t].off_in > 0 ? run[t].off_in : 1;
        }
        eng_render(buf, (uint32_t)n, 1.0f);
        for (i = 0; i < 2 * n; i++)
            lr[i] = (float)buf[i] * (1.0f / 8388608.0f);
        lr += 2 * n;
        frames -= n;
        if (playing) {
            six_left -= (float)n;
            for (t = 0; t < NTRACK; t++)
                if (run[t].note >= 0 && (run[t].off_in -= n) <= 0) {
                    eng_note_off(t, run[t].note);
                    run[t].note = -1;
                }
        }
    }
    unlock();
}
uint32_t core_meter(int t) { return eng_meter(t); }
uint32_t core_probe(int t, int node, float *dst, uint32_t n)
{
    uint32_t k;
    lock();
    k = eng_node_probe(t, node, dst, n);
    unlock();
    return k;
}
uint32_t core_scope(int16_t *dst, uint32_t n) { return eng_scope(dst, n); }

/* --------------------------------------------------------------- samples --- */
void core_sample(int slot, const uint8_t *file, uint32_t n)
{
    uint32_t a = SMP_SLOT0 + (uint32_t)slot * SMP_SLOT_BYTES, k;
    if (slot < 0 || slot >= SMP_USER)
        return;
    lock();
    for (k = 0; k < SMP_SLOT_BYTES; k += 0x1000u)
        plat_data_erase(a + k);
    if (file && n <= SMP_SLOT_BYTES)
        plat_data_write(a, file, n);
    smp_user_scan(slot);
    unlock();
}
int core_sample_n(void) { return SMP_MAX; }
const char *core_sample_name(int i)
{
    static char nm[11];
    if (i < 0 || i >= SMP_MAX || !smp_tab[i].len)
        return "";
    memcpy(nm, smp_tab[i].name, 10);
    nm[10] = 0;
    return nm;
}
int core_sample_kind(int i) { return i >= 0 && i < SMP_MAX ? smp_tab[i].kind : 0; }

void core_init(void)
{
    int t;
    memset(flash, 0xFF, sizeof flash);
    eng_init();
    smp_init();
    memset(&eng_global, 0, sizeof eng_global);
    eng_global.rate = 127;
    eng_global.stereo = 80;
    eng_global.drive = 30;
    eng_global.tempo = 60;
    eng_global.echo_div = 4;
    eng_global.echo_fb = 70;
    eng_global.echo_tone = 60;
    eng_global.echo_wow = 40;
    eng_global.sp_size = 100;
    eng_global.sp_decay = 80;
    eng_global.sp_tone = 50;
    eng_global.ret = 80;
    eng_global.duck = 40;
    for (t = 0; t < NTRACK; t++) {
        static const uint8_t E[NROLE] = {0, 50, 45, 30, 40}, S[NROLE] = {12, 35, 50, 95, 20};
        eng_global.send_echo[t] = E[t];
        eng_global.send_space[t] = S[t];
        run[t].note = -1;
    }
}

void core_bend_roll(sound_t *s, int knob, uint32_t seed)
{
    g_rng = seed | 1u;
    bend_roll(s, knob);
}
