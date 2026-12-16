/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: a toy for inventing sounds. No presets: at every power-on each track gets a new circuit, made by
 * gen.h for the track's ROLE (BEAT, GLITCH, LEAD, DRONE). PRESET throws the dice (a new circuit) and back (the one
 * before); ALGO mutates it and back; K1..K4 bend it, each wired to hidden points of the circuit. A sound worth
 * keeping goes to the BANK (SAVE). The keys play it, their pressure presses on it.
 * Pages (buttons): EDIT the circuit, HOME the mix (and each track's role), GLO the global page (PAULA), SAVE the
 * bank. SEL steps the track, OCT-/OCT+ the octave, PLAY plays a test note.
 * Part of the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "dsp/engine.h"
#include "dsp/nodes.h"
#include "dsp/bus.h"
#include "dsp/smp.h"
#include "ui_defs.h"
#include "gen.h"
#include "fxgen.h"
#include "sprite.h"
#include "mascot.h"
#define CR_POOL PLAT_POOL
#include "creature.h"

/* a sound's creature (20 x 20, at a scale) and its graffiti tag, in place of its name (creature.h) */
static cr_img_t cr_img PLAT_POOL;
static void creature_draw(const char *name, int32_t x, int32_t y, int32_t sc, int level)
{
    int i, j;
    cr_make(&cr_img, cr_seed(name, 12), plat_ms(), level);
    for (j = 0; j < CR_H; j++)
        for (i = 0; i < CR_W; i++) {
            const uint8_t *c = cr_img.rgb[cr_img.px[j][i]];
            if (cr_img.px[j][i])
                cv_rect(x + i * sc, y + j * sc, sc, sc, RGB(c[0], c[1], c[2]));
        }
}
static void tag_draw(const char *name, int32_t x, int32_t y, int w, int h)
{
    int i, j;
    uint16_t pal[6];
    tag_make(cr_seed(name, 12), w, h);
    for (i = 0; i < 6; i++)
        pal[i] = RGB(tag_rgb[i][0], tag_rgb[i][1], tag_rgb[i][2]);
    for (j = 0; j < tag_h; j++)
        for (i = 0; i < tag_w; i++)
            if (tag_px[j][i])
                cv_pset(x + i, y + j, pal[tag_px[j][i]]);
}

/* ----------------------------------------------------------------- project --- */
/* the settings that outlive a power-off; the sounds do not (the bank keeps those asked for) */
#define PROJ_MAGIC 0x38485257u           /* "WRH8": the FX circuits */
#define PROJ_MAGIC7 0x37485257u          /* "WRH7": as before them (its settings kept, the circuits rolled) */
typedef struct {
    uint32_t magic;
    global_t g;
    int8_t octave;
    uint8_t track, role[NTRACK], level[NTRACK], pan[NTRACK], smp_ring, style;   /* RESAMPLE's next slot; STYLE (ST_*) */
    uint8_t life[NTRACK], vary[NTRACK];  /* PLAY: how busy each track's life is; how much it drifts */
    uint8_t key, mode, chords, prog;     /* HARMONY: the song's key (C..B), mode, bars a chord (0 none), progression */
    uint8_t clock_in, clock_out, notes_out, stems;   /* SYNC: follow a MIDI clock; send one; send the notes; USB stems */
    uint8_t video, vchan, vcc, vusb;     /* VIDEO: hits and pulses to MIDI for a video synth; its channel; levels as
                                          * CCs; pulses on USB audio 7..10 (the stems mono on 3..6) */
    uint32_t boots;                      /* every power-on a new seed */
    chfx_t fx[NCHFX];                    /* the channels' FX circuits: tracks 1..4, MASTER */
} project_t;
static project_t proj;

/* the bank: 32 sounds, 8 to a store object */
#define BANK_PER 8
#define BANK_N (BANK_PER * NBANKOBJ)
#define BANK_MAGIC 0x344B4257u           /* "WBK4" (24 nodes) */
typedef struct {
    uint32_t magic, used;
    sound_t s[BANK_PER];
} bankobj_t;
static bankobj_t bank_buf;
static char bank_name[BANK_N][12];
static uint8_t bank_role[BANK_N];
static uint32_t bank_used;               /* a bit per slot */

enum { PG_CIRCUIT, PG_MIX, PG_GLO, PG_BANK, PG_EVOLVE, PG_SPACE, PG_SONG, PG_SONGS, PG_DJ, PG_PATCH, PG_LFO, NPG };
static const char *const PAGE_NAME[NPG] = {"CIRCUIT", "MIX", "GLOBAL", "BANK", "EVOLVE", "SPACE", "SONG", "SONGS", "DJ",
                                           "PATCH", "LFO"};

#define HIST 8
static sound_t snd[NTRACK];              /* each track's sound, unbent */
static sound_t hist[NTRACK][HIST] PLAT_POOL;   /* the ones before: PRESET or ALGO back */
static uint8_t hist_n[NTRACK], hist_top[NTRACK];
static uint32_t dice_n[NTRACK];
static life_t run_next[NTRACK];          /* a new sound's life, for the render to take at its next turn */
static volatile uint8_t run_new[NTRACK];
static volatile float song_life[NTRACK] = {1.0f, 1.0f, 1.0f, 1.0f};   /* SONG: the render's LIFE scale */
static float song_gain[NTRACK] = {1.0f, 1.0f, 1.0f, 1.0f};           /* and each track's level's */
static float dj_gain[NTRACK] = {1.0f, 1.0f, 1.0f, 1.0f};               /* DJ: the dip on a swap (dj.h) */

/* EVOLVE: four children of the sound, the one in focus heard (and bent) as the track's sound */
#define NCHILD 4
static struct {
    sound_t parent, child[NCHILD];
    uint8_t focus, spread, track;        /* spread 1..4: how far the children stray */
    uint16_t gen;                        /* generations chosen */
    uint8_t open;                        /* children out: leaving the page keeps the one heard */
} evo;

static struct {
    uint8_t page, track, glorow, bslot, sprow;
    uint8_t lforow;                      /* LFO: LFO 1, LFO 2, GRAIN (lfopage.h) */
    uint8_t roll, bpm_follow;            /* GLOBAL STYLE: ROLL ALL (a button on a knob), the tempo follows the style */
    uint8_t home_arm;                    /* HOME pressed on MIX: SC on / off at its release (unless a key came first) */
    int8_t octave;
    uint8_t dirty, redraw;
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    uint8_t prs[NKEYS];
    int16_t held_note[NKEYS];
    int8_t held_track[NKEYS];
    int8_t knob_lit;                     /* the knob turned last (lit a moment) */
    uint32_t knob_at;
    uint32_t frame;
    uint8_t test;                        /* LOAD TEST (GLOBAL, second row): every voice kept busy */
    uint32_t test_at;
    uint32_t cpu, cpu_peak, cpu_peak_at; /* the render's load, % of its budget, and the peak of the last 3 s */
    uint8_t cores;                       /* 1 or 2 */
    uint32_t settings_at;                /* settings changed: saved a moment later */
} ui;

/* the desktop palette (amiga.h): the deep blue of a 90s home-computer screen, windows a lighter blue, white words,
 * the orange of its pointer; one loud colour per track */
#define C_BG RGB(0, 26, 70)
#define C_PANEL RGB(0, 66, 140)
#define C_TXT RGB(255, 255, 255)
#define C_MUTE RGB(168, 190, 220)
#define C_FAINT RGB(32, 92, 168)
#define C_PAULA RGB(255, 136, 0)
static const uint16_t TRACK_C[NTRACK] = {RGB(120, 255, 80), RGB(255, 70, 170), RGB(255, 228, 40), RGB(70, 215, 255)};
#define TC (TRACK_C[ui.track])
static const uint16_t ROLE_C[NROLE] = {RGB(120, 255, 80), RGB(255, 70, 170), RGB(255, 228, 40), RGB(70, 215, 255),
                                       RGB(255, 140, 30), RGB(255, 80, 60), RGB(255, 170, 220), RGB(180, 140, 255),
                                       RGB(200, 255, 210), RGB(255, 255, 255), RGB(100, 255, 190),
                                       RGB(150, 210, 90), RGB(200, 120, 255), RGB(255, 120, 120), RGB(150, 120, 200),
                                       RGB(255, 90, 220), RGB(90, 255, 255), RGB(230, 170, 90), RGB(255, 200, 150)};
#include "amiga.h"
#define FONT_B FONT_WB                   /* the bold words in the desktop's own letters */

/* the sound heard: the circuit bent by its knobs, the mix kept */
static void sound_apply(int t)
{
    patch_t p;
    bend_apply(&snd[t], &p);
    p.level = (uint8_t)g_clamp((int)((float)p.level * (float)proj.level[t] * song_gain[t] * dj_gain[t] *
                                                 ((masc_asleep >> t & 1u) ? 0.0f : 0.01f)),
                               0, 127);
    p.pan = proj.pan[t];
    eng_patch[t] = p;
    if (__builtin_memcmp(&run_next[t], &snd[t].life, sizeof run_next[t])) {
        run_next[t] = snd[t].life;
        run_new[t] = 1;
    }
}

static void hist_push(int t)
{
    hist_top[t] = (uint8_t)((hist_top[t] + 1u) % HIST);
    hist[t][hist_top[t]] = snd[t];
    if (hist_n[t] < HIST)
        hist_n[t]++;
}
static int hist_pop(int t)
{
    if (!hist_n[t])
        return -1;
    snd[t] = hist[t][hist_top[t]];
    hist_top[t] = (uint8_t)((hist_top[t] + HIST - 1u) % HIST);
    hist_n[t]--;
    return 0;
}

static uint32_t seed_for(int t)
{
    uint32_t x = proj.boots * 0x9E3779B1u ^ (uint32_t)t * 0x85EBCA77u ^ ++dice_n[t] * 0xC2B2AE3Du ^ plat_ms();
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    return x ^ (x >> 12);
}

static void gran_ask(int t);
static uint8_t app_booted;               /* (the power-on's rolls write no flash: neighbours.h) */
/* the FX circuits' history: DICE and MUTATE on the FX page, back as on the sounds */
#define FX_HIST 3
static chfx_t fx_hist[NCHFX][FX_HIST];
static uint8_t fx_hist_n[NCHFX];
static void fx_hist_push(int ch)
{
    int k;
    for (k = FX_HIST - 1; k > 0; k--)
        fx_hist[ch][k] = fx_hist[ch][k - 1];
    fx_hist[ch][0] = eng_fx[ch];
    if (fx_hist_n[ch] < FX_HIST)
        fx_hist_n[ch]++;
}
static int fx_hist_pop(int ch)
{
    int k;
    if (!fx_hist_n[ch])
        return -1;
    {
        uint8_t on = eng_fx[ch].on;      /* (back to the circuit before, on or off as now) */
        eng_fx[ch] = fx_hist[ch][0];
        eng_fx[ch].on = on;
    }
    for (k = 0; k < FX_HIST - 1; k++)
        fx_hist[ch][k] = fx_hist[ch][k + 1];
    fx_hist_n[ch]--;
    eng_fx_new(ch);
    return 0;
}
static uint32_t fx_seed;
/* channel ch's circuit may be of SC's kind: its track in one of SC's groups, or a Pd group that lets SC's FX in
 * (recipe_t.scfx); the MASTER: the usual kind */
static int fx_sc_ok(int ch)
{
    int r;
    if (ch < 0 || ch >= NTRACK)
        return 0;
    r = proj.role[ch];
    return role_sc_own(r) || (g_rcps.magic == RCP_MAGIC && g_rcps.r[r].scfx);
}
static void fx_dice(int ch)
{
    fx_seed = fx_seed * 1664525u + 1013904223u + plat_ms();
    fx_hist_push(ch);
    {
        uint8_t on = eng_fx[ch].on;      /* (a new circuit, on or off as the one before) */
        fx_roll(&eng_fx[ch], ch, proj.style % NSTYLE, fx_seed, fx_sc_ok(ch));
        eng_fx[ch].on = on;
    }
    eng_fx_new(ch);
}
/* how many circuits play (each one costs: the sound's own light FX run where they don't) */
static int fx_circuits_on(void)
{
    int c, n = 0;
    for (c = 0; c < NCHFX; c++)
        n += eng_fx[c].on != 0;
    return n;
}
/* FX again on a circuit row: the channel's circuit on (if the CPU has room) or off (its sound's own FX again) */
static void fx_circuit_toggle(int ch)
{
    chfx_t *f = &eng_fx[ch];
    if (!f->on && (ui.cpu_peak >= 70u || fx_circuits_on() >= 2)) {
        app_say("FX CIRCUIT", ui.cpu_peak >= 70u ? "NO ROOM: CPU" : "TWO AT MOST");
        return;
    }
    f->on = !f->on;
    f->rsv = FXC_MARK;
    eng_fx_new(ch);
    app_say(f->name, f->on ? "CIRCUIT ON" : ch == FX_MASTER ? "CIRCUIT OFF" : "SOUND'S OWN FX");
}
/* a track's circuit of SC's kind where its group keeps to the usual ones (a group changed, SC's FX let out): one of
 * the usual kind instead */
static void fx_fit(int t)
{
    if (t >= 0 && t < NTRACK && !fx_sc_ok(t) && fx_is_sc(eng_fx[t].fam))
        fx_dice(t);
}
/* the FX page's channel: INSERT the track's, MASTER FX the master's */
static int fx_ch(void) { return ui.sprow == 4 ? FX_MASTER : ui.track; }

static void dice(int t)
{
    g_style = (uint8_t)(proj.style % NSTYLE);
    gen_sound(&snd[t], proj.role[t], seed_for(t));
    sound_apply(t);
    gran_ask(t);                         /* GRANULAR: its neighbour's grains, in a moment (neighbours.h) */
}


/* what a role sends to the SPACE bus, to start with */
static void role_sends(global_t *g, int t, int role)
{
    static const uint8_t E[NROLE] = {0, 50, 45, 30, 40, 40, 45, 55, 12, 55, 50, 40, 45, 45, 50, 45, 35, 40, 50},
                         S[NROLE] = {12, 35, 50, 95, 20, 45, 55, 60, 18, 70, 50, 80, 70, 55, 95, 45, 40, 60, 75};
    g->send_echo[t] = E[role % NROLE];
    g->send_space[t] = S[role % NROLE];
}

static void project_defaults(void)
{
    static const uint8_t ROLE0[NTRACK] = {R_BEAT, R_GLITCH, R_LEAD, R_DRONE};
    int t;
    __builtin_memset(&proj, 0, sizeof proj);
    proj.magic = PROJ_MAGIC;
    proj.g.rate = 127;
    proj.g.stereo = 80;
    proj.g.drive = 30;
    proj.g.tempo = 60;
    proj.g.echo_div = 4;
    proj.g.echo_fb = 70;
    proj.g.echo_tone = 60;
    proj.g.echo_wow = 40;
    proj.g.sp_size = 100;
    proj.g.sp_decay = 80;
    proj.g.sp_tone = 50;
    proj.g.ret = 80;
    proj.g.duck = 40;
    proj.mode = 3;
    proj.chords = 3;
    proj.clock_in = 127;
    proj.clock_out = 127;
    proj.stems = 127;
    proj.vchan = 15;                     /* VIDEO on channel 16, off until asked for */
    proj.vcc = 127;
    proj.vusb = 127;
    for (t = 0; t < NTRACK; t++) {
        proj.role[t] = ROLE0[t];
        proj.level[t] = 100;
        proj.pan[t] = (uint8_t)(t & 1 ? 76 : 52);
        proj.life[t] = 64;
        role_sends(&proj.g, t, ROLE0[t]);
        proj.vary[t] = 24;
    }
    for (t = 0; t < NCHFX; t++)
        fx_roll(&proj.fx[t], t, ST_EXPERIMENTAL, 0x51F15EEDu + (uint32_t)t * 7919u, fx_sc_ok(t));
}

static int project_save(void)
{
    proj.magic = PROJ_MAGIC;
    proj.g = eng_global;
    proj.octave = ui.octave;
    proj.track = ui.track;
    __builtin_memcpy(proj.fx, eng_fx, sizeof proj.fx);
    return plat_store_save(OBJ_PROJECT, &proj, sizeof proj);
}

static void project_load(void)
{
    int n = plat_store_load(OBJ_PROJECT, &proj, sizeof proj), t;
    if (n == (int)__builtin_offsetof(project_t, fx) && proj.magic == PROJ_MAGIC7) {   /* before the circuits */
        proj.magic = PROJ_MAGIC;
        for (t = 0; t < NCHFX; t++)
            fx_roll(&proj.fx[t], t, proj.style % NSTYLE, proj.boots * 31u + (uint32_t)t * 7919u + 1u, fx_sc_ok(t));
    } else if (n != (int)sizeof proj || proj.magic != PROJ_MAGIC)
        project_defaults();
    for (t = 0; t < NCHFX; t++) {
        if (proj.fx[t].rsv != FXC_MARK) {   /* (saved before 0.2.3, when every circuit played: off now) */
            proj.fx[t].on = 0;
            proj.fx[t].rsv = FXC_MARK;
        }
        if (!fx_ok(&proj.fx[t]) || (!fx_sc_ok(t) && fx_is_sc(proj.fx[t].fam)))   /* (a Pd group: the usual kind) */
            fx_roll(&proj.fx[t], t, proj.style % NSTYLE, (uint32_t)t * 7919u + 3u + proj.boots, fx_sc_ok(t));
        eng_fx[t] = proj.fx[t];
        eng_fx_new(t);
    }
    eng_global = proj.g;
    ui.octave = (int8_t)clamp(proj.octave, -2, 2);
    ui.track = (uint8_t)(proj.track % NTRACK);
}

/* the bank's names, read once (a slot's sound is read when it is loaded) */
static void bank_scan(void)
{
    int o, i;
    bank_used = 0;
    for (o = 0; o < NBANKOBJ; o++) {
        if (plat_store_load(OBJ_BANK0 + o, &bank_buf, sizeof bank_buf) != (int)sizeof bank_buf ||
            bank_buf.magic != BANK_MAGIC)
            continue;
        for (i = 0; i < BANK_PER; i++)
            if (bank_buf.used >> i & 1u) {
                int k = o * BANK_PER + i;
                __builtin_memcpy(bank_name[k], bank_buf.s[i].p.name, 12);
                bank_name[k][11] = 0;
                bank_role[k] = (uint8_t)(bank_buf.s[i].role % NROLE);
                bank_used |= 1u << k;
            }
    }
}
static int bank_read(int o)
{
    if (plat_store_load(OBJ_BANK0 + o, &bank_buf, sizeof bank_buf) != (int)sizeof bank_buf ||
        bank_buf.magic != BANK_MAGIC) {
        __builtin_memset(&bank_buf, 0, sizeof bank_buf);
        bank_buf.magic = BANK_MAGIC;
        return -1;
    }
    return 0;
}
static int bank_store(int k, const sound_t *s)
{
    int o = k / BANK_PER, i = k % BANK_PER;
    bank_read(o);
    bank_buf.s[i] = *s;
    bank_buf.used |= 1u << i;
    if (plat_store_save(OBJ_BANK0 + o, &bank_buf, sizeof bank_buf) != 0)
        return -1;
    __builtin_memcpy(bank_name[k], s->p.name, 12);
    bank_role[k] = (uint8_t)(s->role % NROLE);
    bank_used |= 1u << k;
    return 0;
}
static int bank_load(int k, sound_t *s)
{
    int o = k / BANK_PER, i = k % BANK_PER;
    if (!(bank_used >> k & 1u) || bank_read(o) != 0 || !(bank_buf.used >> i & 1u))
        return -1;
    *s = bank_buf.s[i];
    s->p.name[11] = 0;
    return 0;
}

static void song_load(void);
static void rcp_load(void);
void app_init(void)
{
    int t;
    eng_init();
    smp_init();
    project_load();
    proj.boots++;                        /* a new power-on: new sounds */
    project_save();
    rcp_load();                          /* the dice's recipes, from the companion */
    for (t = 0; t < NTRACK; t++)
        dice(t);
    app_booted = 1;
    bank_scan();
    song_load();
    ui.cores = 1;
    if (plat_cpu2_set(1) == 0) {         /* the second core: half the voices (fm1.toml cpu2) */
        ui.cores = 2;
        eng_two_cores(1);
    }
}

/* ------------------------------------------------------------------ audio --- */
/* ------------------------------------------------------------------ audio --- */
/* ------------------------------------------------------------------- life --- */
/* PLAY: every track plays its sound's life by itself, all on one clock of 16ths. Runs in the render: the block is
 * cut at each 16th and at each note's end, so the steps land on the sample. LIFE (MIX) thins or crowds a track's
 * steps, VARY lets its pattern drift a little each time it comes round (a copy: the sound keeps its own). */
typedef struct {
    life_t l;                            /* the life played (VARY changes this copy) */
    int16_t note;                        /* sounding, or -1 */
    int32_t off_in;                      /* samples to its end */
    uint8_t rat_left, rat_vel;           /* a stutter: hits still to come */
    int16_t rat_note;
    int32_t rat_in, rat_gap;
    uint8_t pos;                         /* the step shown */
    uint8_t slid;                        /* the note sounding slides into the next */
    uint16_t skip;                       /* steps played live (REC) this time round: not again */
} run_t;
static run_t run[NTRACK];

static volatile uint8_t running, run_stop;
static float six_left;                   /* samples to the next 16th */
static uint32_t six_n;                   /* 16ths since PLAY */
static uint32_t run_pos;                 /* samples since PLAY */
static volatile uint8_t run_start;       /* PLAY asked: the render starts the clock (and lets go of the old notes) */

/* SYNC. Out: six MIDI clocks a 16th, Start and Stop (GLOBAL SYNC CLOCK OUT). In (EXT CLOCK): while an outside clock
 * ticks, it leads: every sixth tick is a 16th, its Start / Continue / Stop are PLAY's; its tempo, measured, sets the
 * notes' lengths. A tick is placed by when it landed (plat_midi_in_t24), not by when the render read it. */
static float tick_left;                  /* samples to the next clock out */
static uint8_t tick_n = 6;               /* clocks out in this 16th */
static volatile uint8_t ext_on;          /* an outside clock leads */
static int32_t ext_tick = -1;            /* its ticks since its Start */
static uint32_t ext_last, ext_seen;      /* the render's time of its last tick */
static float ext_spt;                    /* samples a tick: over the last 24 (a beat) */
static uint32_t ext_ring[25];
static uint8_t ext_rn;
static uint8_t ext_due;                  /* a 16th it asked for */
static uint32_t frames_total;            /* the render's own clock, in samples */
static void midi_rt(uint32_t b) { plat_midi_send(0x0Fu | b << 8, TO_USB); }
static int clock_out_now(void) { return proj.clock_out > 63u && !ext_on; }
static uint32_t seq_rng = 0x2545F491u;
static uint32_t seq_u(void)
{
    seq_rng ^= seq_rng << 13;
    seq_rng ^= seq_rng >> 17;
    seq_rng ^= seq_rng << 5;
    return seq_rng;
}
static int seq_p(uint32_t of127) { return (seq_u() >> 25) < of127; }   /* a chance in 128 */
static float six_len(void)
{
    if (ext_on && ext_spt > 1.0f)
        return ext_spt * 6.0f;
    return 44100.0f * 60.0f / ((60.0f + (float)eng_global.tempo) * 4.0f);
}
static void seq_midi(int t, int note, int vel)   /* NOTES OUT: what the tracks play, on channels 1..4 */
{
    if (proj.notes_out <= 63u)
        return;
    if (vel > 0)
        plat_midi_send(0x09u | (0x90u | (uint32_t)t) << 8 | (uint32_t)note << 16 | (uint32_t)vel << 24, TO_USB);
    else
        plat_midi_send(0x08u | (0x80u | (uint32_t)t) << 8 | (uint32_t)note << 16, TO_USB);
}
/* VIDEO: for a video synth (or VJ software) on the computer, on one MIDI channel of its own (USB):
 *   notes 36..39   each track's hits (C1, C#1, D1, D#1), the velocity the hit's, held as the track's note is
 *   note 48 / 49   a pulse on every beat / on every bar's first (a 16th long), while PLAY runs
 *   program change the song's scene (0 INTRO, 1 RISE, 2 PEAK, 3 BREAK) as it changes
 *   CC 20..23, 24  each track's level, and the mix's, some 30 times a second as they move
 *   USB PULSE      the hits as pulses on USB audio 7..10 (the stems then mono, on 3..6)
 * The clock (GLOBAL SYNC) goes with it when CLOCK OUT is on. */
#define VID_NOTE 36
#define VID_BEAT 48
static uint8_t vid_held[NTRACK], vid_pulse;   /* a track's video note on; the beat / bar pulse on (bits) */
static int vid_on(void) { return proj.video > 63u; }
static uint8_t vid_seen;                 /* (the tests: what went out: 1 a hit, 2 a beat, 4 a bar, 8 a level, 16 a scene) */
static void vid_send(uint32_t st, uint32_t a, uint32_t b)
{
    vid_seen |= (uint8_t)((st & 0xF0u) == 0x90u ? (a == VID_BEAT ? 2u : a == VID_BEAT + 1u ? 4u : 1u)
                          : (st & 0xF0u) == 0xB0u ? 8u : (st & 0xF0u) == 0xC0u ? 16u : 0u);
    plat_midi_send((st >> 4) | st << 8 | a << 16 | b << 24, TO_USB);
}
static void vid_hit(int t, int vel)      /* the render or the main loop: a track's note on (vel 0: off) */
{
    uint32_t ch = proj.vchan & 15u;
    if (!vid_on() || t < 0 || t >= NTRACK)
        return;
    if (vid_held[t])
        vid_send(0x80u | ch, VID_NOTE + (uint32_t)t, 0);
    vid_held[t] = vel > 0;
    if (vel > 0)
        vid_send(0x90u | ch, VID_NOTE + (uint32_t)t, (uint32_t)(vel > 127 ? 127 : vel));
}
static void vid_six(uint32_t n)          /* the render, each 16th: the beat and bar pulses */
{
    uint32_t ch = proj.vchan & 15u;
    if (!vid_on())
        return;
    if (vid_pulse & 1u)
        vid_send(0x80u | ch, VID_BEAT, 0);
    if (vid_pulse & 2u)
        vid_send(0x80u | ch, VID_BEAT + 1u, 0);
    vid_pulse = 0;
    if (n % 16u == 0u) {
        vid_send(0x90u | ch, VID_BEAT + 1u, 127);
        vid_pulse |= 2u;
    }
    if (n % 4u == 0u) {
        vid_send(0x90u | ch, VID_BEAT, n % 16u == 0u ? 127 : 100);
        vid_pulse |= 1u;
    }
}
static void vid_stop(void)               /* PLAY off: nothing left hanging */
{
    int t;
    uint32_t ch = proj.vchan & 15u;
    for (t = 0; t < NTRACK; t++)
        if (vid_held[t]) {
            vid_send(0x80u | ch, VID_NOTE + (uint32_t)t, 0);
            vid_held[t] = 0;
        }
    if (vid_pulse & 1u)
        vid_send(0x80u | ch, VID_BEAT, 0);
    if (vid_pulse & 2u)
        vid_send(0x80u | ch, VID_BEAT + 1u, 0);
    vid_pulse = 0;
}
static void vid_scene(int sc)            /* the main loop: the song moved to a scene */
{
    if (vid_on())
        vid_send(0xC0u | (proj.vchan & 15u), (uint32_t)sc & 127u, 0);
}
static uint32_t vid_sent;                /* the main loop: the levels, each when it moved */
static void vid_levels(uint32_t now)
{
    static uint8_t last[NTRACK + 1];
    uint32_t sum = 0;
    int t;
    if (!vid_on() || proj.vcc <= 63u || now - vid_sent < 33u)
        return;
    vid_sent = now;
    for (t = 0; t <= NTRACK; t++) {
        uint32_t m = t < NTRACK ? eng_meter(t) : (sum > 1000u ? 1000u : sum), v = m * 127u / 1000u;
        if (t < NTRACK)
            sum += m;
        if (v != last[t] && (v + 1u < last[t] || v > last[t] + 1u || v == 0u || v == 127u)) {
            last[t] = (uint8_t)v;
            vid_send(0xB0u | (proj.vchan & 15u), 20u + (uint32_t)t, v);
        }
    }
}

static int chord_shift(void)             /* the chord of the moment, in degrees */
{
    if (!proj.chords)
        return 0;
    {
        uint32_t bars = 1u << (proj.chords - 1u), bar = six_n / 16u;
        return PROGS[proj.prog % NPROG][(bar / bars) % 4u];
    }
}

static void run_off(int t)
{
    if (run[t].note >= 0) {
        eng_note_off(t, run[t].note);
        seq_midi(t, run[t].note, 0);
        vid_hit(t, 0);
    }
    run[t].note = -1;
    run[t].rat_left = 0;
}
static void run_hit(int t, int note, int vel, int32_t len)
{
    run_off(t);
    note = clamp(note, 0, 127);
    eng_note_on(t, note, vel);
    seq_midi(t, note, vel);
    vid_hit(t, vel);
    run[t].note = (int16_t)note;
    run[t].off_in = len < 64 ? 64 : len;
}
/* a slide: the next note on before the last one off, so a MONO sound glides there without a new attack */
static void run_glide(int t, int note, int vel, int32_t len)
{
    int old = run[t].note;
    note = clamp(note, 0, 127);
    if (old != note) {
        eng_note_on(t, note, vel);
        seq_midi(t, note, vel);
        if (old >= 0) {
            eng_note_off(t, old);
            seq_midi(t, old, 0);
        }
    }
    run[t].note = (int16_t)note;
    run[t].off_in = len < 64 ? 64 : len;
}
static void run_step(int t)
{
    run_t *r = &run[t];
    life_t *l = &r->l;
    int div = l->div ? l->div : 1, steps = l->steps ? l->steps : 16, i, hit, vel, ghost = 0;
    int32_t step_len;
    uint32_t lv = (uint32_t)fm_minf((float)proj.life[t] * song_life[t], 127.0f);
    if (six_n % (uint32_t)div)
        return;
    i = (int)((six_n / (uint32_t)div) % (uint32_t)steps);
    r->pos = (uint8_t)i;
    if (i == 0 && run_new[t]) {          /* a new sound: its life, from the top */
        r->l = run_next[t];
        run_new[t] = 0;
    } else if (i == 0 && (snd[t].life.flags & LF_PAT)) {   /* a pattern: its random part drawn anew each time round */
        pat_pass(l, &snd[t].life, six_n / (uint32_t)(div * steps), snd[t].seed);
    } else if (i == 0 && seq_p(proj.vary[t])) {   /* VARY: a step flipped or a note moved */
        int k = (int)(seq_u() % (uint32_t)steps);
        if (seq_u() & 1u)
            l->trig ^= (uint16_t)(1u << k);
        else
            l->note[k] = (int8_t)clamp(l->note[k] + (int)(seq_u() % 15u) - 7, -24, 24);
    }
    if (r->skip >> i & 1u) {             /* played live just now */
        r->skip &= (uint16_t)~(1u << i);
        return;
    }
    if (!lv)
        return;
    hit = l->trig >> i & 1u;
    if (hit && ((lv < 64u && seq_p((64u - lv) * 2u)) || !seq_p(l->prob + 1u)))
        hit = 0;                         /* thinned, or unsure */
    if (!hit && lv > 64u && seq_p((lv - 64u) * 3u / 4u)) {
        hit = 1;                         /* crowded: a ghost on an empty step, a note borrowed */
        ghost = 1;
    }
    if (!hit)
        return;
    step_len = (int32_t)(six_len() * (float)div);
    vel = ghost ? 50 : (l->acc >> i & 1u) ? 122 : 88;
    {
        int deg = l->note[ghost ? (int)(seq_u() % (uint32_t)steps) : i], note;
        if (l->flags & LF_TONAL) {       /* a degree of the song's mode, moved by the chord of the moment */
            int sh = 0;
            if (proj.chords) {
                uint32_t bars = 1u << (proj.chords - 1u), bar = six_n / 16u;
                sh = PROGS[proj.prog % NPROG][(bar / bars) % 4u];
            }
            note = l->root + proj.key + deg_semi(proj.mode, deg + sh);
        } else {
            note = l->root + deg;
        }
        note += 12 * ui.octave + 12 * (int)(l->up >> i & 1u);
        {
            int slide = !ghost && (l->slide >> i & 1u);
            int32_t len = slide ? step_len + step_len / 3 : step_len * l->len / 16;   /* held into the next */
            if (r->slid && r->note >= 0)
                run_glide(t, note, vel, len);
            else
                run_hit(t, note, vel, len);
            r->slid = (uint8_t)slide;
        }
        if (l->ratchet && seq_p(l->ratchet) && div <= 2) {
            r->rat_left = (uint8_t)(1u + seq_u() % 3u);
            r->rat_gap = step_len / (r->rat_left + 1);
            r->rat_in = r->rat_gap;
            r->rat_note = (int16_t)note;
            r->rat_vel = (uint8_t)(vel * 3 / 4);
        }
    }
}
/* the render with the clock: cut at every event */
static void rec_drain(void);
static void life_render(int32_t *lr, uint32_t n, float gain)
{
    int t;
    if (run_stop) {
        for (t = 0; t < NTRACK; t++)
            run_off(t);
        vid_stop();
        run_stop = 0;
    }
    if (run_start && running) {          /* PLAY: from the top, the old notes let go */
        for (t = 0; t < NTRACK; t++) {
            run_off(t);
            run[t].l = snd[t].life;
            run[t].slid = 0;
            run[t].skip = 0;
            run_new[t] = 0;
        }
        six_n = 0;
        run_pos = 0;
        six_left = ext_on ? 1e9f : 1.0f; /* led from outside: its next sixth tick */
        tick_n = 6;
        run_start = 0;
    }
    if (running) {
        if (ext_on && ext_due) {
            ext_due = 0;
            six_left = 0.0f;
        }
        rec_drain();
    }
    if (!running) {
        eng_render(lr, n, gain);
        return;
    }
    while (n) {
        int32_t m = (int32_t)n, s16 = (int32_t)six_left;
        if (s16 < 1)
            s16 = 1;
        if (s16 < m)
            m = s16;
        for (t = 0; t < NTRACK; t++) {
            if (run[t].note >= 0 && run[t].off_in < m)
                m = run[t].off_in > 0 ? run[t].off_in : 1;
            if (run[t].rat_left && run[t].rat_in < m)
                m = run[t].rat_in > 0 ? run[t].rat_in : 1;
        }
        if (tick_n < 6u && clock_out_now()) {
            int32_t tk = (int32_t)tick_left;
            if (tk < 1)
                tk = 1;
            if (tk < m)
                m = tk;
        }
        {                                /* cut only on a grid of 64 (1.5 ms): fewer, longer blocks */
            int32_t ph = (int32_t)(run_pos & 63u), q = ((m + ph + 63) & ~63) - ph;
            m = q > (int32_t)n ? (int32_t)n : q;
        }
        eng_render(lr, (uint32_t)m, gain);
        run_pos += (uint32_t)m;
        lr += 2 * m;
        n -= (uint32_t)m;
        six_left -= (float)m;
        for (t = 0; t < NTRACK; t++) {
            run_t *r = &run[t];
            if (r->note >= 0 && (r->off_in -= m) <= 0) {
                eng_note_off(t, r->note);
                seq_midi(t, r->note, 0);
                r->note = -1;
            }
            if (r->rat_left && (r->rat_in -= m) <= 0) {
                run_hit(t, r->rat_note, r->rat_vel, r->rat_gap / 2);
                r->rat_left--;
                r->rat_in = r->rat_gap;
            }
        }
        tick_left -= (float)m;
        if (six_left < 0.5f) {
            six_left = ext_on ? 1e9f : six_left + six_len();
            for (t = 0; t < NTRACK; t++)
                run_step(t);
            vid_six(six_n);
            six_n++;
            if (clock_out_now()) {       /* the 16th's first clock, then five more */
                midi_rt(0xF8u);
                tick_n = 1;
                tick_left = six_len() * (1.0f / 6.0f);
            }
        } else if (tick_n < 6u && tick_left < 0.5f && clock_out_now()) {
            midi_rt(0xF8u);
            tick_n++;
            tick_left += six_len() * (1.0f / 6.0f);
        }
    }
}
static volatile uint8_t rec_on;
static struct { uint8_t on; uint32_t at, end; } take;   /* REC on SONG: 1 playing, 2 the tails */
static void life_play(int on)            /* main loop or render: the render does the rest (run_start) */
{
    if (on) {                            /* (running already: from the top again) */
        run_start = 1;
        running = 1;
        if (clock_out_now())
            midi_rt(0xFAu);
    } else if (running) {
        running = 0;
        run_stop = 1;
        rec_on = 0;
        if (clock_out_now())
            midi_rt(0xFCu);
    }
}

/* REC while PLAY: the keys (and MIDI in) written into the track's life, on the nearest step: the note (a degree
 * of the song's mode on a tonal life), the accent (a hard hit), a slide (a key played while another is held).
 * The live note is heard at once, so the step is not played again this time round (skip). The main loop queues
 * the keys; the render writes. */
static uint8_t rec_held[NTRACK];
static int8_t rec_last[NTRACK] = {-1, -1, -1, -1};
static struct { int8_t t; uint8_t note, vel; } recq[16];
static volatile uint8_t recq_w, recq_r;
static void rec_push(int t, int note, int vel)   /* main loop */
{
    uint8_t w = recq_w;
    if ((uint8_t)(w - recq_r) >= 16u)
        return;
    recq[w & 15u].t = (int8_t)t;
    recq[w & 15u].note = (uint8_t)note;
    recq[w & 15u].vel = (uint8_t)vel;
    recq_w = (uint8_t)(w + 1u);
}
static void rec_event(int t, int note, int vel)  /* render */
{
    run_t *r = &run[t];
    life_t *l = &r->l, *L = &snd[t].life;
    int div, steps, i, deg;
    uint32_t q;
    uint16_t bit;
    float pos;
    if (!vel) {
        if (rec_held[t])
            rec_held[t]--;
        return;
    }
    div = l->div ? l->div : 1;
    steps = l->steps ? l->steps : 16;
    if (ext_on)
        pos = (float)six_n - 1.0f + (float)(((ext_tick % 6) + 6) % 6) * (1.0f / 6.0f);
    else
        pos = (float)six_n - six_left / six_len();
    if (pos < 0.0f)
        pos = 0.0f;
    q = (uint32_t)(pos / (float)div + 0.5f);
    i = (int)(q % (uint32_t)steps);
    bit = (uint16_t)(1u << i);
    if (!six_n || q * (uint32_t)div > six_n - 1u)   /* still to come this time round: heard now, not again */
        r->skip |= bit;
    note -= 12 * ui.octave;
    if (l->flags & LF_TONAL) {           /* the nearest degree of the mode, under the chord of the moment */
        int s = note - (int)l->root - (int)proj.key, sh = chord_shift(), d, bd = 99;
        deg = 0;
        for (d = -16; d <= 24; d++) {
            int e = deg_semi(proj.mode, d + sh) - s;
            e = e < 0 ? -e : e;
            if (e < bd) {
                bd = e;
                deg = d;
            }
        }
    } else
        deg = clamp(note - (int)l->root, -24, 24);
    l->trig |= bit;
    L->trig |= bit;
    l->note[i] = L->note[i] = (int8_t)deg;
    l->up &= (uint16_t)~bit;
    L->up &= (uint16_t)~bit;
    l->slide &= (uint16_t)~bit;
    L->slide &= (uint16_t)~bit;
    if (vel >= 100) {
        l->acc |= bit;
        L->acc |= bit;
    } else {
        l->acc &= (uint16_t)~bit;
        L->acc &= (uint16_t)~bit;
    }
    if (rec_held[t] && rec_last[t] >= 0 && rec_last[t] != i) {   /* legato: the last one slides here */
        l->slide |= (uint16_t)(1u << rec_last[t]);
        L->slide |= (uint16_t)(1u << rec_last[t]);
    }
    rec_held[t]++;
    rec_last[t] = (int8_t)i;
}
static void rec_drain(void)
{
    while (recq_r != recq_w) {
        uint8_t k = recq_r & 15u;
        if (rec_on)
            rec_event(recq[k].t, recq[k].note, recq[k].vel);
        recq_r = (uint8_t)(recq_r + 1u);
    }
}
static void rec_arm(int on)
{
    int t;
    rec_on = (uint8_t)on;
    for (t = 0; t < NTRACK; t++) {
        rec_held[t] = 0;
        rec_last[t] = -1;
    }
}

/* a clock tick from outside, AGO samples before this block */
static void ext_clock(uint32_t ago)
{
    uint32_t now = frames_total - ago;
    if (proj.clock_in <= 63u)
        return;
    if (ext_seen && now - ext_last < 22050u) {   /* a beat's ticks at once: the render's blocks average out */
        ext_ring[ext_rn % 25u] = now;
        if (ext_rn >= 24u)
            ext_spt = (float)(now - ext_ring[(ext_rn - 24u) % 25u]) * (1.0f / 24.0f);
        else if (ext_rn >= 1u)
            ext_spt = (float)(now - ext_ring[0]) / (float)ext_rn;
        ext_rn++;
    } else {
        ext_ring[0] = now;
        ext_rn = 1;
    }
    ext_last = now;
    ext_seen = 1;
    if (!ext_on) {                       /* it takes the lead: the next sixth tick is a 16th */
        ext_on = 1;
        ext_tick = 5;
        if (running)
            six_left = 1e9f;
    }
    ext_tick++;
    if (running && ext_tick % 6 == 0)
        ext_due = 1;
}

static void midi_in(void)                /* audio interrupt: channels 1..4 play tracks 1..4, others the track shown */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = pkt >> 24, ch = st & 15u;
        int t = ch < NTRACK ? (int)ch : ui.track;
        if (st == 0xF8u) {
            uint32_t us = (plat_ticks24() - plat_midi_in_t24()) / PLAT_TICKS_PER_US;
            ext_clock(us > 40000u ? 0u : us * 441u / 10000u);
            continue;
        }
        if (st == 0xFAu || st == 0xFBu || st == 0xFCu) {   /* Start, Continue, Stop: PLAY's */
            if (proj.clock_in <= 63u)
                continue;
            if (st == 0xFCu) {
                life_play(0);
                continue;
            }
            ext_on = 1;
            ext_last = frames_total;     /* fresh: not timed out before its first tick */
            if (st == 0xFAu) {
                ext_tick = -1;
                life_play(1);
            } else if (!running) {
                running = 1;
                six_left = 1e9f;
            }
            continue;
        }
        if ((st & 0xF0u) == 0x90u && d2) {
            eng_note_on(t, (int)d1, (int)d2);
            if (rec_on && running)
                rec_event(t, (int)d1, (int)d2);
        } else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u) {
            eng_note_off(t, (int)d1);
            if (rec_on && running)
                rec_event(t, (int)d1, 0);
        } else if ((st & 0xF0u) == 0xB0u && d1 == 123u)
            eng_all_off();
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    midi_in();
    if (ext_on && frames_total - ext_last > 22050u) {   /* the outside clock gone half a second: ours again */
        ext_on = 0;
        ext_seen = 0;
        if (running)
            six_left = six_len();
    }
    eng_usb_parts(proj.stems > 63u, proj.video > 63u && proj.vusb > 63u);
    eng_render_begin((proj.stems > 63u || (proj.video > 63u && proj.vusb > 63u)) && PLAT_USB_CH >= 8
                         ? PLAT_USB_CH_STRIDE : 0);   /* (plat_usb_ch: 0 while nobody records) */
    life_render(lr, n, (float)master_q12 * (1.0f / 4096.0f));
    frames_total += n;
}

void app_panic(void) { eng_all_off(); }

/* ------------------------------------------------------------------- text --- */
static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

/* v with `dec` decimals (0..2) */
static void fixed_text(char *b, float v, int dec)
{
    int32_t sc = dec == 2 ? 100 : dec == 1 ? 10 : 1, x = (int32_t)(v * (float)sc + (v < 0.0f ? -0.5f : 0.5f));
    char t[12];
    if (x < 0) {
        *b++ = '-';
        x = -x;
    }
    int_text(x / sc, b);
    if (dec) {
        int32_t f = x % sc;
        text_cat(b, ".");
        if (dec == 2 && f < 10)
            text_cat(b, "0");
        int_text(f, t);
        text_cat(b, t);
    }
}

static void signed_text(int32_t v, char *b)
{
    if (v > 0)
        *b++ = '+';
    int_text(v, b);
}

static void fmt_val(char *b, uint8_t fmt, uint8_t v)
{
    float f = (float)v * (1.0f / 127.0f);
    b[0] = 0;
    switch (fmt) {
    case F_NUM: int_text(v, b); break;
    case F_CHAN: text_cat(b, "CH "), int_text((int32_t)(v & 15u) + 1, b + 3); break;
    case F_PCT:
        int_text((int32_t)v * 100 / 127, b);
        text_cat(b, "%");
        break;
    case F_BI: signed_text((int32_t)v - 64, b); break;
    case F_SEMI:
        signed_text((int32_t)fm_floorf(f * 48.0f - 24.0f + 0.5f), b);
        text_cat(b, " st");
        break;
    case F_SEMI48:
        signed_text((int32_t)fm_floorf(f * 48.0f + 0.5f), b);
        text_cat(b, " st");
        break;
    case F_RATIO:
        text_cat(b, "x");
        text_cat(b, FM_RATIO_TXT[(int)(f * 15.99f)]);
        break;
    case F_SW: text_cat(b, v > 63u ? "ON" : "OFF"); break;
    case F_OCT: text_cat(b, v < 64u ? "-1 OCT" : "-2 OCT"); break;
    case F_TIME: {
        float s = 0.0005f * fm_exp2f(f * 14.0f);
        if (s < 1.0f) {
            int_text((int32_t)(s * 1000.0f + 0.5f), b);
            text_cat(b, "ms");
        } else {
            char t[8];
            int32_t ds = (int32_t)(s * 10.0f + 0.5f);
            int_text(ds / 10, b);
            text_cat(b, ".");
            int_text(ds % 10, t);
            text_cat(b, t);
            text_cat(b, "s");
        }
        break;
    }
    case F_VOWEL: {
        static const char *const V[5] = {"A", "E", "I", "O", "U"};
        text_cat(b, V[(int)(f * 4.0f + 0.5f)]);
        break;
    }
    case F_HZ: {
        int32_t hz = (int32_t)(20.0f * fm_exp2f(f * 10.0f));
        if (hz < 1000) {
            int_text(hz, b);
            text_cat(b, "Hz");
        } else {
            char t[8];
            int_text(hz / 1000, b);
            text_cat(b, ".");
            int_text((hz % 1000) / 100, t);
            text_cat(b, t);
            text_cat(b, "k");
        }
        break;
    }
    case F_SHAPE: text_cat(b, LFO_SHAPE[v % NLS]); break;
    case F_NHZ: {
        float hz = 0.5f * fm_exp2f(f * 15.29f);
        if (hz < 10.0f) {
            fixed_text(b, hz, 1);
            text_cat(b, "Hz");
        } else if (hz < 1000.0f) {
            int_text((int32_t)(hz + 0.5f), b);
            text_cat(b, "Hz");
        } else {
            fixed_text(b, hz * 0.001f, 1);
            text_cat(b, "k");
        }
        break;
    }
    case F_DIV: text_cat(b, DIV_NAME[v & 7u]); break;
    case F_T60:
        fixed_text(b, 0.4f * fm_exp2f(f * 6.0f), 1);
        text_cat(b, "s");
        break;
    case F_KEY: text_cat(b, KEY_NAME[v % 12u]); break;
    case F_STYLE: text_cat(b, STYLE_SHORT[v % NSTYLE]); break;
    case F_MODE: text_cat(b, MODE_NAME[v % NMODE]); break;
    case F_CHORDS: text_cat(b, CHORDS_NAME[v % 5u]); break;
    case F_PROG: {                       /* the progression as degrees: 1-6-4-5 */
        int k;
        for (k = 0; k < 4; k++) {
            char n[4];
            int dg = PROGS[v % NPROG][k];
            dg = ((dg % 7) + 7) % 7 + 1;
            n[0] = (char)('0' + dg);
            n[1] = k < 3 ? '-' : 0;
            n[2] = 0;
            text_cat(b, n);
        }
        break;
    }
    case F_LEN: text_cat(b, LEN_NAME[v % 3u]); break;
    case F_TRANS:
        if (!v)
            text_cat(b, "CUT");
        else {
            int_text(v, b);
            text_cat(b, v == 1 ? " BAR" : " BARS");
        }
        break;
    case F_BPM:
        int_text(60 + (int32_t)v, b);
        text_cat(b, " BPM");
        break;
    case F_XR:
        text_cat(b, "x");
        fixed_text(b + 1, fm_exp2f(((float)v - 64.0f) * (8.0f / 127.0f)), 2);
        break;
    case F_GAIN:
        text_cat(b, "x");
        fixed_text(b + 1, (float)v * (1.0f / 64.0f), 2);
        break;
    case F_NMS: {
        float s = 0.0005f * fm_exp2f(f * 13.0f);
        if (s < 1.0f) {
            fixed_text(b, s * 1000.0f, s < 0.01f ? 1 : 0);
            text_cat(b, "ms");
        } else {
            fixed_text(b, s, 2);
            text_cat(b, "s");
        }
        break;
    }
    default: text_cat(b, "-"); break;
    }
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[52];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
    if (ann_on()) {                      /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

/* ------------------------------------------------------------------- draw --- */
#include "pdview.h"

static void text_c(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(cx - text_w(f, s) / 2, y, f, s, c);
}

/* a knob: a ring of dots, lit to its value (from the middle when bipolar), and a pointer */
/* ------------------------------------------------------- the knob beings --- */
/* Each of K1..K4 is a round rave mascot: a perfect circle, a thick outline, one flat bright colour and a simple face
 * (after the smileys, stars and creatures of rave flyers; these are its own). They are born from the sound like its
 * creature (creature.h: the same seed and colours), so a new sound brings four new ones:
 *   the look  filled (a dark line), a ring (a colour line round a dark face) or inverted (a dark face, colour marks)
 *   the eyes  tall ovals, dots, three (an alien), a wink, stars, big ones that look round, angry brows
 *   the mouth a smile, a grin that opens, fangs, an O
 *   on top    bunny ears, round ears with a star, devil ears, a halo, antennae, side ears, whiskers, a drip, tufts
 * Turning the knob turns the face's mood: from asleep to a smile to a wide grin with the tongue out (a centred knob
 * frowns below the middle, the brows go down), the colour moves to a second one, ears and antennae sway, the eyes
 * look where it points. Turned, it jumps and squints (> <); with nothing to turn it goes grey and sleeps. */
typedef struct {
    uint8_t c[4][3];                     /* the colour, the one it turns to, the accent, the tongue's */
    uint8_t style, eye, mouth, acc;
} kb_look_t;
static void kb_look(kb_look_t *k, int kind)
{
    cr_start(cr_seed(snd[ui.track].p.name, 12), 0x4B4E0Bu + (uint32_t)kind * 0x9E3779B9u);
    cr_colours(k->c, 0, 3);
    k->style = (uint8_t)(cr_n(10) < 6 ? 0 : cr_n(2) + 1);
    k->eye = (uint8_t)cr_n(7);
    k->mouth = (uint8_t)cr_n(4);
    k->acc = (uint8_t)cr_n(10);
    k->c[3][0] = 240, k->c[3][1] = 70, k->c[3][2] = 120;
}
static uint16_t kb_mix(const uint8_t *a, const uint8_t *b, float t)
{
    return RGB((int)((float)a[0] + (float)(b[0] - a[0]) * t), (int)((float)a[1] + (float)(b[1] - a[1]) * t),
               (int)((float)a[2] + (float)(b[2] - a[2]) * t));
}
static void kb_oval(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c)
{
    int32_t y;
    if (rx <= 0 && ry <= 0) {
        cv_pset(cx, cy, c);
        return;
    }
    for (y = -ry; y <= ry; y++) {
        float u = ry ? (float)y / ((float)ry + 0.5f) : 0.0f;
        int32_t w = (int32_t)(((float)rx + 0.5f) * fm_sqrtf(1.0f - u * u > 0.0f ? 1.0f - u * u : 0.0f));
        cv_rect(cx - w, cy + y, 2 * w + 1, 1, c);
    }
}
static void kb_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c) { kb_oval(cx, cy, r, r, c); }
static void kb_tri(int32_t ax, int32_t ay, int32_t h, int32_t half, uint16_t c)   /* a spike, its tip at (ax, ay) */
{
    int32_t i;
    for (i = 0; i < h; i++) {
        int32_t w = half * i / (h > 1 ? h - 1 : 1);
        cv_rect(ax - w, ay + i, 2 * w + 1, 1, c);
    }
}
static void kb_fat(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, uint16_t c)   /* a thick line */
{
    int i, n = 8;
    for (i = 0; i <= n; i++)
        kb_disc(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, w, c);
}
static void kb_star(int32_t cx, int32_t cy, int32_t r, float turn, uint16_t c)   /* five points */
{
    float vx[10], vy[10];
    int32_t x, y;
    int i, j;
    for (i = 0; i < 10; i++) {
        float rr = i & 1 ? (float)r * 0.45f : (float)r + 0.4f, t = turn + (float)i * 0.1f;
        vx[i] = rr * fm_sin_turns(t);
        vy[i] = -rr * fm_sin_turns(t + 0.25f);
    }
    for (y = -r - 1; y <= r + 1; y++)
        for (x = -r - 1; x <= r + 1; x++) {
            int in = 0;
            for (i = 0, j = 9; i < 10; j = i++)
                if ((vy[i] > (float)y) != (vy[j] > (float)y) &&
                    (float)x < (vx[j] - vx[i]) * ((float)y - vy[i]) / (vy[j] - vy[i]) + vx[i])
                    in = !in;
            if (in)
                cv_pset(cx + x, cy + y, c);
        }
}
/* a curve under (or over) the middle: a smile when dep > 0, a frown when below; th rows thick */
static void kb_arc(int32_t cx, int32_t my, int32_t w, float dep, int th, uint16_t c)
{
    int32_t x;
    for (x = -w; x <= w; x++) {
        float u = (float)x / (float)(w ? w : 1);
        int32_t y = my + (int32_t)(dep * (1.0f - u * u) + (dep >= 0.0f ? 0.5f : -0.5f));
        cv_rect(cx + x, y, 1, th, c);
    }
}
static void kb_being(int kind, int32_t cx, int32_t cy, int32_t r, uint8_t v, int bi, int on, int lit)
{
    static const uint8_t INK[3] = {16, 12, 30}, GREY[3] = {80, 86, 118}, GREY2[3] = {105, 110, 140};
    kb_look_t k;
    uint32_t now = plat_ms();
    float f = (float)v * (1.0f / 127.0f), a = -0.375f + 0.75f * f, mood = bi ? (f - 0.5f) * 2.0f : f,
          sway = (f - 0.5f) * 0.14f;
    int32_t i, big = r >= 8, ol = big ? 2 : 1, ex = r * 2 / 5 - (r >= 8 ? 0 : 1), ey, my, ew;
    int blink = on && !lit && ((now + (uint32_t)kind * 977u + cr_seed(snd[ui.track].p.name, 12) % 1000u) % 4200u) < 140u;
    uint16_t ink = RGB(INK[0], INK[1], INK[2]), white = RGB(255, 255, 255), fill, line, mark, acc, tongue;
    kb_look(&k, kind);
    if (!on)
        k.style = 0;
    {
        uint16_t col = on ? kb_mix(k.c[0], k.c[1], f * 0.8f) : kb_mix(GREY, GREY2, 0.0f);
        acc = on ? RGB(k.c[2][0], k.c[2][1], k.c[2][2]) : RGB(GREY2[0], GREY2[1], GREY2[2]);
        tongue = RGB(k.c[3][0], k.c[3][1], k.c[3][2]);
        fill = k.style == 0 ? col : ink;
        line = k.style == 0 ? ink : col;
        mark = k.style == 0 ? ink : col;
        if (k.style == 2)                /* inverted: a colour accent stands in for the eye white */
            acc = col;
    }
    if (lit)
        cy -= big ? 2 : 1;               /* turned: it jumps */
    ey = cy - r / 4;
    my = cy + r / 4 + (big ? 1 : 0);
    ew = big ? (r + 4) / 8 : 0;
    /* behind the head */
    if (big && on) {
        switch (k.acc) {
        case 1:                          /* bunny ears, tilting with the knob */
            for (i = -1; i <= 1; i += 2) {
                float t = (float)i * 0.06f + sway;
                int32_t bx = cx + i * r / 3, by = cy - r + 3,
                        tx = cx + i * r / 3 + (int32_t)((float)(r + 4) * fm_sin_turns(t)),
                        ty = cy - r + 3 - (int32_t)((float)(r + 4) * fm_sin_turns(t + 0.25f));
                kb_fat(bx, by, tx, ty, r / 4 + 1 + ol, line);
                kb_fat(bx, by, tx, ty, r / 4 + 1, fill);
                if (k.style == 0)
                    kb_fat(bx, by + 2, tx, ty + 2, r / 8, acc);
            }
            break;
        case 2:                          /* round ears, a star in each */
            for (i = -1; i <= 1; i += 2) {
                int32_t ox = cx + i * (r * 3 / 4), oy = cy - r * 3 / 4;
                kb_disc(ox, oy, r / 2 + ol, line);
                kb_disc(ox, oy, r / 2, fill);
                kb_star(ox, oy, r / 3, (float)i * 0.04f + sway, k.style == 0 ? ink : acc);
            }
            break;
        case 3:                          /* devil ears */
            for (i = -1; i <= 1; i += 2) {
                int32_t tx = cx + i * (r * 4 / 5), ty = cy - r - r / 3;
                kb_tri(tx, ty - ol, r * 2 / 3 + ol, r / 3 + ol, line);
                kb_tri(tx, ty + ol, r * 2 / 3 - ol, r / 3 - 1, fill);
            }
            break;
        case 5:                          /* antennae with balls, swaying */
            for (i = -1; i <= 1; i += 2) {
                float t = (float)i * 0.08f + sway;
                int32_t tx = cx + (int32_t)((float)(r + 5) * fm_sin_turns(t)),
                        ty = cy - (int32_t)((float)(r + 5) * fm_sin_turns(t + 0.25f));
                kb_fat(cx + i * r / 3, cy - r + 2, tx, ty, 0, line);
                kb_disc(tx, ty, 3, line);
                kb_disc(tx, ty, 2, k.style == 0 ? fill : acc);
            }
            break;
        case 6:                          /* side ears */
            for (i = -1; i <= 1; i += 2) {
                int32_t ox = cx + i * r, oy = cy - r / 6;
                kb_disc(ox, oy, r / 2 + ol, line);
                kb_disc(ox, oy, r / 2, fill);
                kb_disc(ox + i, oy, r / 4, k.style == 0 ? ink : acc);
            }
            break;
        case 9:                          /* tufts on top */
            for (i = -1; i <= 1; i++)
                kb_tri(cx + i * r / 3 + (int32_t)(sway * 20.0f), cy - r - 3 - (i == 0 ? 1 : 0), 5, 2, line);
            break;
        default:
            break;
        }
    }
    /* the head: a perfect circle, its line thick */
    kb_disc(cx, cy, r, line);
    kb_disc(cx, cy, r - ol, fill);
    if (k.style == 2 && big)             /* inverted: a thin colour ring inside the line */
        kb_disc(cx, cy, r - ol - 1, ink);
    /* the eyes */
    if (!on || blink) {
        for (i = -1; i <= 1; i += 2)
            cv_rect(cx + i * ex - ew - 1, ey + 1, 2 * ew + 3, big ? 2 : 1, mark);
    } else if (lit) {                    /* squinting: > < */
        for (i = -1; i <= 1; i += 2) {
            int32_t ox = cx + i * ex, s = big ? ew + 2 : 1;
            cv_line(ox + i * s, ey - s, ox - i * s, ey, mark);
            cv_line(ox - i * s, ey, ox + i * s, ey + s, mark);
            if (big) {
                cv_line(ox + i * s, ey - s + 1, ox - i * s + i, ey, mark);
                cv_line(ox - i * s + i, ey, ox + i * s, ey + s - 1, mark);
            }
        }
    } else {
        int32_t lx = (int32_t)(fm_sin_turns(a) * (big ? 1.6f : 0.6f) + (a >= 0 ? 0.5f : -0.5f)),
                ly = -(int32_t)(fm_sin_turns(a + 0.25f) * (big ? 1.2f : 0.0f));
        if (!big)
            k.eye = 1;
        switch (k.eye) {
        case 1:                          /* dots */
            for (i = -1; i <= 1; i += 2)
                kb_disc(cx + i * ex + lx, ey + ly, big ? ew + 1 : 0, mark);
            break;
        case 2:                          /* three, an alien */
            for (i = -1; i <= 1; i++)
                kb_oval(cx + i * (ex - 1) + lx, ey + ly - (i == 0 ? 2 : 0), ew - 1 > 0 ? ew - 1 : 1, ew + 1, mark);
            break;
        case 3:                          /* a wink: one oval, one shut */
            kb_oval(cx - ex + lx, ey + ly, ew, ew * 2 + 1, mark);
            kb_arc(cx + ex, ey + 1, ew + 1, -2.0f, 2, mark);
            break;
        case 4:                          /* stars */
            for (i = -1; i <= 1; i += 2)
                kb_star(cx + i * ex + lx, ey + ly, ew * 2 + 1, f * 0.2f, k.style == 0 ? ink : acc);
            break;
        case 5:                          /* big round ones that look about */
            for (i = -1; i <= 1; i += 2) {
                kb_disc(cx + i * ex, ey, ew * 2 + 1, k.style == 0 ? ink : mark);
                kb_disc(cx + i * ex, ey, ew * 2, k.style == 0 ? white : acc);
                kb_disc(cx + i * ex + lx, ey + ly, ew, ink);
            }
            break;
        case 6:                          /* dots under brows; the brows go down as the mood does */
            for (i = -1; i <= 1; i += 2) {
                int32_t tilt = (int32_t)(mood * 2.5f);
                kb_disc(cx + i * ex + lx, ey + 1 + ly, ew + 1, mark);
                kb_fat(cx + i * (ex - ew - 2), ey - ew - 3 + (mood < 0.5f ? 2 - tilt : 0), cx + i * (ex + ew + 2),
                       ey - ew - 4 - (mood < 0.5f ? 2 - tilt : 0) + (mood < 0.5f ? 4 : 0), 0, mark);
            }
            break;
        default:                         /* tall ovals */
            for (i = -1; i <= 1; i += 2)
                kb_oval(cx + i * ex + lx, ey + ly, ew, ew * 2 + 1, mark);
            break;
        }
    }
    /* the mouth: its mood is the knob */
    {
        int32_t w = big ? r / 2 + 1 : 2;
        float dep = (big ? (float)r * 0.34f : 1.4f) * (on ? (bi ? mood : 0.15f + 0.85f * mood) : 0.0f);
        int open = on && !bi && big && (k.mouth == 1 || k.mouth == 2) && mood > 0.45f;
        if (!on) {
            if (big)
                cv_text(cx + r - 1, cy - r - 6, &FONT_T, "Z", C_FAINT);
            cv_rect(cx - w / 2, my + 1, w + 1, big ? 2 : 1, mark);
        } else if (k.mouth == 3 && big && !bi) {   /* an O, wider with the value */
            int32_t o = 1 + (int32_t)(mood * (float)r * 0.28f);
            kb_oval(cx, my + 1, o, o + 1, mark);
            if (mood > 0.7f)
                kb_oval(cx, my + o + 2, o > 2 ? o - 1 : 1, 2, tongue);
        } else if (open) {               /* a grin that opens: flat on top, the smile below */
            int32_t x, depth = (int32_t)dep + 2;
            for (x = -w; x <= w; x++) {
                float u = (float)x / (float)w;
                int32_t h = (int32_t)((float)depth * (1.0f - u * u) + 0.5f);
                cv_rect(cx + x, my - 1, 1, h + 2, mark);
            }
            if (k.mouth == 2 && k.style == 0) {   /* fangs */
                for (i = -1; i <= 1; i += 2) {
                    int32_t fx = cx + i * (w / 2), h2 = depth * 2 / 3 + 1, j;
                    for (j = 0; j < h2; j++)
                        cv_rect(fx - (h2 - j) / 3, my - 1 + j, 2 * ((h2 - j) / 3) + 1, 1, white);
                }
            } else if (k.style == 0)
                cv_rect(cx - w + 2, my - 1, 2 * w - 3, 1, white);   /* teeth */
            if (mood > 0.75f)            /* the tongue out */
                kb_oval(cx + w / 3, my + depth + 1, w / 3 + 1, 2 + (int32_t)((mood - 0.75f) * 8.0f), tongue);
        } else {
            kb_arc(cx, my - (int32_t)(dep / 2), w, dep, big ? 2 : 1, mark);
            if (big && !bi && mood > 0.85f)   /* the tongue */
                kb_oval(cx + w / 3, my + (int32_t)(dep / 2) + 3, 2, 2, tongue);
        }
    }
    /* in front */
    if (big && on) {
        if (k.acc == 4) {                /* a halo, floating */
            int32_t hy = cy - r - 3 + (int32_t)((now / 300u) % 2u);
            kb_oval(cx, hy, r * 3 / 4 + 1, 3, k.style == 0 ? ink : acc);
            kb_oval(cx, hy, r * 3 / 4 - 1, 1, k.style == 0 ? RGB(k.c[0][0], k.c[0][1], k.c[0][2]) : ink);
        } else if (k.acc == 7) {         /* whiskers */
            for (i = -1; i <= 1; i += 2) {
                cv_line(cx + i * (r / 2), my - 1, cx + i * (r + 4), my - 4 + (int32_t)(sway * 20.0f), mark);
                cv_line(cx + i * (r / 2), my + 1, cx + i * (r + 4), my + 2 + (int32_t)(sway * 20.0f), mark);
            }
        } else if (k.acc == 8) {         /* an acid drip, longer with the value */
            int32_t dx = cx + r / 2, dl = 1 + (int32_t)(f * 4.0f);
            cv_rect(dx - 1, cy + r - 3, 3, dl + 2, line);
            cv_rect(dx, cy + r - 3, 1, dl + 1, fill);
            kb_disc(dx, cy + r + dl, 2, line);
            kb_disc(dx, cy + r + dl, 1, fill);
        }
    }
}
static void knob_draw(int32_t cx, int32_t cy, int32_t r, uint8_t v, int bi, uint16_t col, int on, int kind, int lit)
{
    kb_look_t k;
    uint16_t dot;
    int i;
    float f = (float)v * (1.0f / 127.0f);
    int lit_to = (int)(f * 24.0f + 0.5f);
    kb_look(&k, kind);
    dot = lit ? C_TXT : kb_mix(k.c[0], k.c[1], f * 0.8f);
    (void)col;
    for (i = 0; i <= 24; i++) {          /* the value, as dots round it, in the mascot's own colour */
        float a = -0.375f + 0.75f * (float)i / 24.0f;
        int32_t x = cx + (int32_t)((float)r * fm_sin_turns(a)), y = cy - (int32_t)((float)r * fm_sin_turns(a + 0.25f));
        int on_dot = bi ? ((i >= 12 && i <= lit_to) || (i <= 12 && i >= lit_to)) : i <= lit_to;
        cv_rect(x - 1, y - 1, 3, 3, !on ? C_FAINT : on_dot ? dot : C_FAINT);
    }
    kb_being(kind, cx, cy + 3, r - 5, v, bi, on, lit);
}

/* ---------------------------------------------------------------- battery --- */
/* plat_battery_raw: the ADC's counts on the battery's divider, a slow average. fm1-base's three bars change at
 * 531 / 561 / 591; between those and the ends, a lithium cell's curve (it holds long near the middle, falls fast at
 * the bottom) gives a percentage. It is an estimate until measured against a meter on an FM-1: calibrate BAT_PTS.
 * While 5 V is on the supply the reading is the charger's, not the cell's: then it says USB or CHARGING. */
static const int16_t BAT_RAW[5] = {511, 531, 561, 591, 621};
static const int8_t BAT_PCT[5] = {0, 15, 40, 75, 100};
static struct {
    float raw;                           /* smoothed again here */
    int8_t pct;                          /* -1 not read yet */
    int8_t supply;                       /* plat_battery_charging: 0 the cell, 1 USB (not charging), 2 charging */
    uint8_t warned;                      /* 15 % said, 5 % said */
    uint32_t at;
} bat = {0.0f, -1, -1, 0, 0};
static int bat_pct_of(float raw)
{
    int i;
    if (raw <= BAT_RAW[0])
        return 0;
    for (i = 1; i < 5; i++)
        if (raw <= BAT_RAW[i])
            return BAT_PCT[i - 1] + (int)((raw - BAT_RAW[i - 1]) * (float)(BAT_PCT[i] - BAT_PCT[i - 1]) /
                                          (float)(BAT_RAW[i] - BAT_RAW[i - 1]));
    return 100;
}
static void battery_watch(uint32_t now)
{
    int32_t r;
    int p, sup;
    if (now - bat.at < 1000u && bat.pct >= 0)
        return;
    bat.at = now;
    r = plat_battery_raw();
    sup = plat_battery_charging();
    if (sup < 0 && plat_battery() == 4)
        sup = 1;
    if (sup != bat.supply) {
        bat.supply = (int8_t)sup;
        ui.redraw = 1;
    }
    if (r <= 0)
        return;
    bat.raw = bat.raw > 0.0f ? bat.raw + ((float)r - bat.raw) * 0.2f : (float)r;
    p = bat_pct_of(bat.raw);
    if (p != bat.pct) {
        bat.pct = (int8_t)p;
        ui.redraw = 1;
    }
    if (sup <= 0) {                      /* on the cell: say it once when it gets low */
        if (p <= 5 && bat.warned < 2) {
            bat.warned = 2;
            app_say("BATTERY", "5% LEFT");
        } else if (p <= 15 && !bat.warned) {
            bat.warned = 1;
            app_say("BATTERY", "LOW 15%");
        }
    } else if (p > 30)
        bat.warned = 0;
}
static void bat_icon(int32_t x, int32_t y)   /* 17 x 9: a cell, filled as it is; a bolt on USB */
{
    int32_t w;
    uint16_t c;
    if (bat.pct < 0 && bat.supply < 0)
        return;
    c = bat.supply > 0 ? RGB(120, 255, 80) : bat.pct <= 15 ? C_PAULA : C_MUTE;
    cv_rect(x, y, 15, 9, c);
    cv_rect(x + 1, y + 1, 13, 7, C_PANEL);
    cv_rect(x + 15, y + 3, 2, 3, c);
    w = bat.pct < 0 ? 0 : (bat.pct * 11 + 50) / 100;
    if (w > 0)
        cv_rect(x + 2, y + 2, w, 5, c);
    if (bat.supply > 0) {                /* the bolt */
        cv_rect(x + 7, y + 1, 2, 3, C_TXT);
        cv_rect(x + 5, y + 4, 5, 1, C_TXT);
        cv_rect(x + 6, y + 5, 2, 3, C_TXT);
    }
}

static void song_status(char *s);
static void header(void)
{
    char t[24];
    int32_t x;
    uint32_t now = plat_ms();
    am_titlebar(0, 0, 240, 23);          /* the window's title bar (amiga.h) */
    am_gadget(2, 3, 19, 17);             /* the close gadget: the track */
    cv_rect(5, 6, 13, 11, TC);
    t[0] = (char)('1' + ui.track);
    t[1] = 0;
    text_c(12, 2, &FONT_B, t, C_WBK);
    if (now < ui.msg_until) {
        x = am_bar_text(28, 2, ui.msg[0], C_WBK);
        int same = ui.msg[1][0] != 0, i;
        for (i = 0; same && i < 11 && (ui.msg[1][i] || snd[ui.track].p.name[i]); i++)
            same = ui.msg[1][i] == snd[ui.track].p.name[i];
        if (same) {                      /* a sound: its creature, its tag */
            creature_draw(snd[ui.track].p.name, x + 4, 2, 1, (int)eng_meter(ui.track));
            if (x + 26 < 200)
                tag_draw(snd[ui.track].p.name, x + 26, 2, 214 - x - 26 > 72 ? 72 : 214 - x - 26, 20);
        } else
            am_bar_text(x + 8, 2, ui.msg[1], RGB(0, 40, 150));
        am_depth(220, 3);
        return;
    }
    creature_draw(snd[ui.track].p.name, 25, 2, 1, (int)eng_meter(ui.track));   /* the sound: its creature and its tag */
    tag_draw(snd[ui.track].p.name, 47, 2, 72, 20);
    am_depth(220, 3);
    if (ui.page == PG_SONG) {            /* where the form is */
        song_status(t);
        x = 214 - text_w(&FONT_XS, t);
        cv_rect(x - 3, 4, text_w(&FONT_XS, t) + 5, 15, C_WBG);
        cv_text(x, 5, &FONT_XS, t, C_WBK);
    } else {
        x = 214 - text_w(&FONT_WB, PAGE_NAME[ui.page]);
        am_bar_text(x, 2, PAGE_NAME[ui.page], C_WBK);
    }
    cv_rect(x - 28, 5, 21, 13, C_WBG);
    bat_icon(x - 24, 7);
    if (rec_on || take.on)               /* recording: a red dot */
        cv_rect(x - 34, 9, 7, 7, (ui.frame & 16u) ? C_PAULA : C_FAINT);
}

#include "song.h"
#include "resample.h"
#include "songbank.h"
#include "dj.h"
#include "companion.h"

/* HOME again on MIX: SuperCollider's boxes let into the track's group (a Pd group: BEAT, LEAD, ACID ...), or kept out;
 * SC's own groups always have them. Kept with the recipes (recipe_t.scon, recipes.wrcp: the app sees it too); the
 * track rolled at once to hear it */
static void sc_toggle(int t)
{
    int r = proj.role[t];
    if (role_sc_own(r)) {
        app_say(ROLE_NAME[r], "SC ALWAYS");
        return;
    }
    if (g_rcps.magic != RCP_MAGIC) {     /* (no recipes yet: a file of none, every one off) */
        __builtin_memset(&g_rcps, 0, sizeof g_rcps);
        g_rcps.magic = RCP_MAGIC;
        g_rcps.size = sizeof g_rcps;
    }
    {                                    /* PD ONLY -> SC FX -> SC SOUNDS -> SC SOUNDS+FX -> PD ONLY */
        static const uint8_t NEXT[4] = {2, 3, 1, 0};
        static const char *const SAY[4] = {"PD ONLY", "SC SOUNDS", "SC FX", "SC SOUNDS+FX"};
        recipe_t *rc = &g_rcps.r[r];
        int was = (rc->scon ? 1 : 0) | (rc->scfx ? 2 : 0), now = NEXT[was];
        rc->scon = (uint8_t)(now & 1);
        rc->scfx = (uint8_t)(now >> 1);
        rcp_save();
        if ((was ^ now) & 1) {           /* the sounds: rolled to hear it */
            hist_push(t);
            dice(t);
        }
        if ((was ^ now) & 2)             /* the FX: a circuit of the kind now let in (or out) */
            fx_dice(t);
        app_say(ROLE_NAME[r], SAY[now]);
    }
    ui.redraw = 1;
}
static void page_go(uint8_t pg);
static int32_t accel(int32_t e);
#include "patchedit.h"
#include "lfopage.h"
#include "neighbours.h"

/* a TAKE (REC on SONG): the song from its top, once through, for the computer to record over USB (the master and,
 * with STEMS, each track on channels 3..10); MIDI Start / Stop go out with it. Then a few seconds of tails. */
static void take_start(void)
{
    if (take.on) {                       /* again: stopped */
        take.on = 0;
        life_play(0);
        app_say("TAKE", "STOPPED");
        return;
    }
    song.on = 127;
    sg.playing = 0;
    sg.held = 0;
    life_play(1);
    take.on = 1;
    take.at = plat_ms();
    app_say("TAKE", "SONG FROM THE TOP");
}
static void take_tick(uint32_t now)
{
    if (take.on == 1 && (!running || (sg.playing && sg.loops >= 1u))) {   /* once through: let it ring */
        life_play(0);
        take.on = 2;
        take.end = now;
    } else if (take.on == 2 && now - take.end > 4000u) {
        char t[16];
        uint32_t s = (take.end - take.at) / 1000u;
        take.on = 0;
        int_text((int32_t)(s / 60u), t);
        text_cat(t, ":");
        if (s % 60u < 10u)
            text_cat(t, "0");
        {
            char n[8];
            int_text((int32_t)(s % 60u), n);
            text_cat(t, n);
        }
        app_say("TAKE DONE", t);
    }
}

/* ------------------------------------------------------------------ knobs --- */
typedef struct {
    uint8_t *v;
    knob_t def;
    uint8_t max;
} kref_t;

static kref_t knob_ref(int i)
{
    kref_t r = {0, {0, F_NONE}, 127};
    switch (ui.page) {
    case PG_MIX:
        r.def = HOME_K[i];
        r.v = i == 0 ? &proj.level[ui.track] : i == 1 ? &proj.pan[ui.track] : i == 2 ? &proj.life[ui.track]
                                                                                       : &proj.vary[ui.track];
        break;
    case PG_GLO: {
        global_t *g = &eng_global;
        r.def = GLO_K[ui.glorow][i];
        if (ui.glorow == 0)
            r.v = i == 0 ? &g->paula : i == 1 ? &g->rate : i == 2 ? &g->led : &g->stereo;
        else if (ui.glorow == 3)
            r.v = i == 0 ? &proj.clock_in : i == 1 ? &proj.clock_out : i == 2 ? &proj.notes_out : &proj.stems;
        else if (ui.glorow == 4) {
            r.v = i == 0 ? &proj.style : i == 1 ? &eng_global.tempo : i == 2 ? &ui.roll : &ui.bpm_follow;
            if (i == 0)
                r.max = NSTYLE - 1;
        }
        else if (ui.glorow == 5) {
            r.v = i == 0 ? &proj.video : i == 1 ? &proj.vchan : i == 2 ? &proj.vcc : &proj.vusb;
            if (i == 1)
                r.max = 15;
        } else if (ui.glorow == 2) {
            static const uint8_t MAX[NKNOB] = {11, NMODE - 1, 4, NPROG - 1};
            r.v = i == 0 ? &proj.key : i == 1 ? &proj.mode : i == 2 ? &proj.chords : &proj.prog;
            r.max = MAX[i];
        } else
            r.v = i == 0 ? &g->drive : i == 1 ? &g->a500 : i == 2 ? &eng_global.tempo : &ui.test;
        break;
    }
    case PG_SONG:
        r.def = SONG_K[i];
        r.v = i == 0 ? &song.len : i == 1 ? &song.trans : i == 2 ? &song.drift : &song.on;
        r.max = i == 0 ? 2 : i == 1 ? 4 : 127;
        break;
    case PG_DJ:
        r.def = DJ_K[i];
        r.v = i == 0 ? &dj.xf : i == 1 ? &dj.nudge : i == 2 ? &dj.filt_a : &dj.filt_b;
        r.max = 127;
        break;
    case PG_SPACE: {
        global_t *g = &eng_global;
        if (ui.sprow >= 3) {             /* a channel's FX circuit: its four knobs (r k1 .. r k4) */
            chfx_t *f = &eng_fx[fx_ch()];
            r.def.name = i == 3 ? "MIX" : FXF_K[f->fam % NFXF][i];
            r.def.fmt = F_PCT;
            r.v = &f->k[i];
            break;
        }
        r.def = SPACE_K[ui.sprow][i];
        if (ui.sprow == 0)
            r.v = i == 0 ? &g->send_echo[ui.track] : i == 1 ? &g->send_space[ui.track] : i == 2 ? &g->duck : &g->ret;
        else if (ui.sprow == 1) {
            r.v = i == 0 ? &g->echo_div : i == 1 ? &g->echo_fb : i == 2 ? &g->echo_tone : &g->echo_wow;
            if (i == 0)
                r.max = 7;
        } else
            r.v = i == 0 ? &g->sp_size : i == 1 ? &g->sp_decay : i == 2 ? &g->sp_tone : &g->sp_freeze;
        break;
    }
    default: break;
    }
    if (!r.def.name)
        r.v = 0;
    return r;
}

static int32_t accel(int32_t e)          /* a fast turn moves further */
{
    int32_t a = e < 0 ? -e : e;
    return a >= 3 ? e * 4 : a == 2 ? e * 2 : e;
}

static const char *knob_label(int t, int k)   /* a slot's knob by its own name (CUTOFF), a node by its */
{
    uint8_t g = snd[t].bend[k][0].tgt;
    if (g == BT_ENV2D)
        return "DECAY";
    if (g >= BT_SLOT0 && g < BT_N) {
        int sl = (g - BT_SLOT0) / 4, kk = (g - BT_SLOT0) % 4;
        const char *n = SLOT_T[sl][snd[t].p.slot[sl].type % SLOT_NT[sl]].k[kk].name;
        if (n)
            return sl == SL_SHAPE && kk == 3 ? "DRIVE" : n;
    }
    return bend_label(&snd[t], k, NODE_NAME, SLOT_NAME);
}

static void style_knob(int i);
static void knob_turn(int i, int32_t e)
{
    char t[24];
    if (ui.page == PG_PATCH) {           /* the box's inlets, its cable */
        pe_knob(i, e);
    } else if (ui.page == PG_LFO) {      /* the LFOs, the grains */
        lfo_knob(i, e);
    } else if (ui.page == PG_CIRCUIT || ui.page == PG_BANK || ui.page == PG_EVOLVE) {   /* a bend */
        sound_t *s = &snd[ui.track];
        s->knob[i] = (uint8_t)clamp((int32_t)s->knob[i] + accel(e), 0, 127);
        sound_apply(ui.track);
        signed_text((int32_t)s->knob[i] - 64, t);
        app_say(knob_label(ui.track, i), t);
    } else {
        kref_t r = knob_ref(i);
        int32_t v;
        if (!r.v)
            return;
        if (r.def.fmt == F_SW)
            v = e > 0 ? 127 : 0;
        else
            v = clamp((int32_t)*r.v + (r.max == 127u ? accel(e) : (e > 0 ? 1 : -1)), 0, r.max);
        *r.v = (uint8_t)v;
        fmt_val(t, r.def.fmt, (uint8_t)v);
        app_say(r.def.name, t);
        if (ui.page == PG_GLO && ui.glorow == 4)
            style_knob(i);
        sound_apply(ui.track);
        if (ui.page == PG_SONG)
            song_dirty();
        else
            ui.settings_at = plat_ms() | 1u;
    }
    ui.knob_lit = (int8_t)i;
    ui.knob_at = plat_ms();
    ui.redraw = 1;
}

/* GLOBAL STYLE: the style (and its tempo), ROLL ALL: the four tracks new in it */
static void style_knob(int i)
{
    int t;
    if (i == 0) {
        g_style = (uint8_t)(proj.style % NSTYLE);
        if (ui.bpm_follow > 63u && STYLE_BPM[g_style])
            eng_global.tempo = (uint8_t)(STYLE_BPM[g_style] - 60);
        app_say(STYLE_NAME[g_style], "ROLL ALL: K3");
    } else if (i == 2 && ui.roll) {
        for (t = 0; t < NTRACK; t++) {
            hist_push(t);
            dice(t);
        }
        for (t = 0; t < NCHFX; t++)      /* and the FX circuits, in the style */
            fx_dice(t);
        ui.roll = 0;
        app_say("ROLLED", STYLE_NAME[proj.style % NSTYLE]);
    }
}

static void say_sound(const char *what)
{
    char t[24];
    t[0] = 0;
    text_cat(t, snd[ui.track].p.name);
    app_say(what, t);
}

/* PRESET: forward the dice, back the sound before */
/* ---------------------------------------------------------------- evolve --- */
/* four children of the parent: the first close, the last far */
static void evo_breed(void)
{
    static const uint8_t AMT[NCHILD] = {1, 2, 3, 5};
    int i;
    for (i = 0; i < NCHILD; i++) {
        evo.child[i] = evo.parent;
        g_rng = seed_for(evo.track);
        gen_mutate(&evo.child[i], AMT[i] * evo.spread);
        evo.child[i].muts = evo.parent.muts;
        g_name_mut(evo.child[i].p.name, i < 2 ? 1 : 2);
        if (i == 3 && g_p(0.5f))          /* the wild one: a knob rewired too */
            bend_roll(&evo.child[i], g_r(NKNOB));
    }
    evo.focus = 0;
    snd[evo.track] = evo.child[0];
    sound_apply(evo.track);
}
static void evo_focus(int f)
{
    evo.child[evo.focus] = snd[evo.track];   /* keeps its bends */
    evo.focus = (uint8_t)clamp(f, 0, NCHILD - 1);
    snd[evo.track] = evo.child[evo.focus];
    sound_apply(evo.track);
}
static void evo_start(void)
{
    evo.track = ui.track;
    evo.parent = snd[ui.track];
    if (!evo.spread)
        evo.spread = 1;
    evo.gen = 0;
    evo.open = 1;
    evo_breed();
}
/* the child in focus becomes the sound (its parent goes to the history); with `again`, it has children of its own */
static void evo_choose(int again)
{
    sound_t kept = snd[evo.track];
    if (!evo.open)
        return;
    evo.open = (uint8_t)again;
    snd[evo.track] = evo.parent;
    hist_push(evo.track);
    snd[evo.track] = kept;
    snd[evo.track].muts = (uint8_t)(evo.parent.muts + 1u);
    sound_apply(evo.track);
    evo.gen++;
    if (again) {
        evo.parent = snd[evo.track];
        evo_breed();
    }
}

static void preset_turn(int32_t e)
{
    int t = ui.track;
    if (ui.page == PG_PATCH) {           /* the box's kind: its sample, its filter, its formula */
        pe_kind(e);
        ui.redraw = 1;
        return;
    }
    if (rec_on && running) {             /* recording: PRESET wipes the track's steps, to play them anew */
        life_t *l = &snd[t].life;
        l->trig = l->acc = l->slide = l->up = 0;
        run[t].l.trig = run[t].l.acc = run[t].l.slide = run[t].l.up = 0;
        app_say("REC", "STEPS CLEARED");
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_SPACE && ui.sprow >= 3) {   /* a new FX circuit for the channel; back: the one before */
        int ch = fx_ch();
        if (e > 0) {
            fx_dice(ch);
            app_say("FX DICE", eng_fx[ch].name);
        } else
            app_say("FX BACK", fx_hist_pop(ch) == 0 ? eng_fx[ch].name : "NOTHING BEFORE");
        ui.settings_at = plat_ms() | 1u;
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_LFO && e > 0) {    /* MOTION: new dice for the LFOs, the tone kept (back: as everywhere) */
        lfo_motion();
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_EVOLVE) {          /* four other children */
        evo_breed();
        app_say("EVOLVE", "4 NEW CHILDREN");
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_BANK) {
        ui.bslot = (uint8_t)clamp((int32_t)ui.bslot + e, 0, BANK_N - 1);
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_SONG) {            /* another form; back: the one before */
        song_new_form(e);
        ui.redraw = 1;
        return;
    }
    if (e > 0) {
        hist_push(t);
        dice(t);
        say_sound("DICE");
    } else if (hist_pop(t) == 0) {
        sound_apply(t);
        say_sound("BACK");
    } else {
        app_say("BACK", "NOTHING BEFORE");
    }
    ui.redraw = 1;
}

/* ALGO: forward a mutation (a faster turn mutates more), back the sound before; on MIX the track's role */
static void algo_turn(int32_t e)
{
    int t = ui.track;
    if (ui.page == PG_PATCH) {           /* the box becomes another object */
        pe_type(e);
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_LFO && e > 0) {    /* GRANULAR: resampled, then grains of it (back: as everywhere) */
        lfo_granular();
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_EVOLVE) {          /* how far they stray */
        char n[4];
        evo.spread = (uint8_t)clamp((int32_t)evo.spread + (e > 0 ? 1 : -1), 1, 4);
        evo_breed();
        n[0] = (char)('0' + evo.spread);
        n[1] = 0;
        app_say("STRAY", n);
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_SPACE) {           /* the channel's FX circuit mutated; back: as it was */
        int ch;
        if (ui.sprow < 3)
            ui.sprow = 3;
        ch = fx_ch();
        if (e > 0) {
            fx_hist_push(ch);
            fx_seed = fx_seed * 1664525u + 1013904223u + plat_ms();
            fx_mutate(&eng_fx[ch], e >= 3 ? 4 : e == 2 ? 2 : 1, fx_seed);
            app_say("FX MUTATE", eng_fx[ch].name);
        } else
            app_say(fx_hist_pop(ch) == 0 ? "FX BACK" : "BACK", fx_hist_n[ch] || 1 ? eng_fx[ch].name : "NOTHING BEFORE");
        ui.settings_at = plat_ms() | 1u;
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_SONG) {            /* the form changed a little; back: as it was */
        if (e > 0)
            song_mutate_form();
        else
            song_new_form(-1);
        ui.redraw = 1;
        return;
    }
    if (ui.page == PG_MIX) {
        proj.role[t] = (uint8_t)((proj.role[t] + (e > 0 ? 1 : NROLE - 1)) % NROLE);
        role_sends(&eng_global, t, proj.role[t]);
        hist_push(t);
        dice(t);
        fx_fit(t);
        app_say(ROLE_NAME[proj.role[t]], snd[t].p.name);
        ui.settings_at = plat_ms() | 1u;
    } else if (e > 0) {
        hist_push(t);
        g_rng = seed_for(t);
        gen_mutate(&snd[t], e >= 3 ? 4 : e == 2 ? 2 : 1);
        sound_apply(t);
        say_sound("MUTATE");
    } else if (hist_pop(t) == 0) {
        sound_apply(t);
        say_sound("BACK");
    } else {
        app_say("BACK", "NOTHING BEFORE");
    }
    ui.redraw = 1;
}

static void select_turn(int32_t e)
{
    switch (ui.page) {
    case PG_PATCH: pe_select(e); break;
    case PG_EVOLVE: {
        char n[4] = "C1";
        evo_focus((int)evo.focus + (e > 0 ? 1 : -1));
        n[1] = (char)('1' + evo.focus);
        app_say(n, snd[evo.track].p.name);
        break;
    }
    case PG_GLO:
        ui.glorow = (uint8_t)clamp((int32_t)ui.glorow + e, 0, NGLO - 1);
        app_say("GLOBAL", GLO_ROW[ui.glorow]);
        break;
    case PG_LFO:
        ui.lforow = (uint8_t)clamp((int32_t)ui.lforow + e, 0, 2);
        app_say("LFO", LFO_ROW[ui.lforow]);
        break;
    case PG_SPACE:
        ui.sprow = (uint8_t)clamp((int32_t)ui.sprow + e, 0, NSPROW - 1);
        if (ui.sprow >= 3)
            app_say(SPACE_ROW[ui.sprow], eng_fx[fx_ch()].name);
        else
            app_say("SPACE", SPACE_ROW[ui.sprow]);
        break;
    case PG_BANK: ui.bslot = (uint8_t)clamp((int32_t)ui.bslot + e, 0, BANK_N - 1); break;
    case PG_SONGS: sb_slot = (uint8_t)clamp((int32_t)sb_slot + e, 0, SB_N - 1); break;
    case PG_DJ:                          /* with REC held: the record under the hand */
        if (ui.btn & (1u << B_REC))
            bus_scratch_move(e * 160);
        else
            app_say("SCRATCH", "HOLD REC AND TURN");
        break;
    case PG_SONG:
        sg.cursor = (uint8_t)clamp((int32_t)sg.cursor + e, 0, NSCENE - 1);
        app_say(SCENE_NAME[sg.cursor], song.captured >> sg.cursor & 1u ? "CAPTURED" : "AUTO");
        break;
    default:
        ui.track = (uint8_t)clamp((int32_t)ui.track + e, 0, NTRACK - 1);
        say_sound(ROLE_NAME[proj.role[ui.track]]);
        break;
    }
    ui.redraw = 1;
}

/* ------------------------------------------------------------------ input --- */
static void page_go(uint8_t pg)
{
    if (ui.page == PG_EVOLVE && pg != PG_EVOLVE)
        evo_choose(0);
    if (ui.page == PG_DJ && pg != PG_DJ)
        dj_leave();
    else if (pg == PG_DJ && ui.page != PG_DJ)
        dj_enter();
    if (pg != ui.page)
        am_wipe = AM_WIPE;               /* the new page wiped in by a copper bar (amiga.h) */
    ui.page = pg;
    ui.redraw = 1;
}

static void bank_button(int save)
{
    char t[24];
    if (ui.page != PG_BANK) {
        page_go(PG_BANK);
        app_say("BANK", "SAVE HERE  EDIT LOAD");
        return;
    }
    if (save) {
        if (bank_store(ui.bslot, &snd[ui.track]) == 0) {
            t[0] = 0;
            int_text(ui.bslot + 1, t);
            text_cat(t, " ");
            text_cat(t, snd[ui.track].p.name);
            app_say("SAVED", t);
        } else {
            app_say("SAVE", "FAILED");
        }
    } else {
        sound_t s;
        if (bank_load(ui.bslot, &s) == 0) {
            hist_push(ui.track);
            snd[ui.track] = s;
            sound_apply(ui.track);
            say_sound("LOADED");
        }
        page_go(PG_CIRCUIT);
    }
    ui.redraw = 1;
}

static uint8_t hand_moved;              /* a knob turned (the intro goes on) */
static int32_t enc_read(int role)
{
    int32_t e = plat_enc(role);
    if (e)
        hand_moved = 1;
    return e;
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {        /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit) && (btn & (1u << B_HOME)) && !(k & 1u) && k < 2u * NTRACK) {
            track_sleep((int)(k / 2u));  /* HOME + the first four white keys (F G A B): that track sleeps / wakes */
            ui.home_arm = 0;
            ui.held_note[k] = -1;
        } else if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t v = touch_vel(k);
            int note = clamp(53 + (int32_t)k + 12 * ui.octave, 0, 127);
            ui.held_note[k] = (int16_t)note;
            ui.held_track[k] = (int8_t)ui.track;
            ui.prs[k] = 0;
            eng_q_note(ui.track, note, (int)(v ? v : 1u));
            vid_hit(ui.track, (int)(v ? v : 1u));
            if (rec_on && running)
                rec_push(ui.track, note, (int)(v ? v : 1u));
            plat_midi_send((0x09u | 0x90u << 8 | ui.track << 8) | (uint32_t)note << 16 | v << 24, TO_USB);
        } else if (!(keys & bit) && (ui.keys & bit) && ui.held_note[k] < 0) {
        } else if (!(keys & bit) && (ui.keys & bit)) {
            eng_q_note(ui.held_track[k], ui.held_note[k], 0);
            vid_hit(ui.held_track[k], 0);
            if (rec_on && running)
                rec_push(ui.held_track[k], ui.held_note[k], 0);
            plat_midi_send((0x08u | 0x80u << 8 | (uint32_t)ui.held_track[k] << 8) | (uint32_t)ui.held_note[k] << 16,
                           TO_USB);
        } else if ((keys & bit) && ui.held_note[k] >= 0 && touch_pressure(k) != ui.prs[k]) {
            ui.prs[k] = touch_pressure(k);
            eng_q_press(ui.held_track[k], ui.held_note[k], ui.prs[k]);
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if ((btn & bit) && !(ui.btn & bit)) {
            switch (k) {
            case B_EDIT:
                if (ui.page == PG_EVOLVE) {   /* keep the one heard, back to its circuit */
                    page_go(PG_CIRCUIT);
                    say_sound("CHOSEN");
                } else if (ui.page == PG_BANK)
                    bank_button(0);
                else if (ui.page == PG_SONG)
                    song_hold();
                else if (ui.page == PG_SONGS)
                    sb_button(0);
                else if (ui.page == PG_DJ) {
                    dj.sync = dj.sync > 63u ? 0 : 127;
                    app_say("SYNC", dj.sync ? "TEMPO FOLLOWS THE FADER" : "DECK A'S TEMPO");
                } else
                    page_go(PG_CIRCUIT);
                break;
            case B_HOME:                 /* MIX; again (let go): SC let into the track's group, or not */
                if (ui.page == PG_MIX)
                    ui.home_arm = 1;
                else
                    page_go(PG_MIX);
                break;
            case B_ENV:                  /* PATCH: the circuit by hand; again: the box held / free; on the FX page's
                                          * circuit rows: that FX circuit by hand */
                if (ui.page == PG_PATCH)
                    pe_hold();
                else if (ui.page == PG_SPACE && ui.sprow >= 3)
                    pe_enter_on(fx_ch());
                else
                    pe_enter();
                break;
            case B_FX:                   /* FX; again on a circuit row: that circuit on or off */
                if (ui.page == PG_SPACE && ui.sprow >= 3)
                    fx_circuit_toggle(fx_ch());
                else
                    page_go(PG_SPACE);
                break;
            case B_LFO:                  /* LFO: the motion and the grains; again: the row's LFO on the tempo or free */
                if (ui.page == PG_LFO)
                    lfo_sync_toggle();
                else {
                    page_go(PG_LFO);
                    app_say("LFO", "ALGO GRAIN PRESET MOVE");
                }
                break;
            case B_GLO: page_go(PG_GLO); break;
            case B_SAVE:
                if (ui.page == PG_SONG)
                    song_capture();
                else if (ui.page == PG_SONGS)
                    sb_button(1);
                else
                    bank_button(1);
                break;
            case B_REC: {                /* SONG: a take; PLAY: the keys recorded; DJ: the hand on the record; else RESAMPLE */
                char m[24];
                int slot;
                if (ui.page == PG_DJ) {
                    bus_scratch_hold(1);
                    break;
                }
                if (ui.page == PG_LFO) { /* RESAMPLE, playing or not */
                    lfo_resample();
                    break;
                }
                if (ui.page == PG_SONG || ui.page == PG_SONGS) {
                    take_start();
                    break;
                }
                if (running) {
                    rec_arm(!rec_on);
                    app_say(rec_on ? "REC" : "REC OFF", rec_on ? "PLAY  PRESET CLEARS" : "");
                    break;
                }
                slot = resample(ui.track);
                if (slot < 0)
                    app_say("RESAMPLE", "NOTHING HEARD");
                else {
                    m[0] = 'U';
                    m[1] = (char)('1' + slot);
                    m[2] = ' ';
                    m[3] = 0;
                    text_cat(m, smp_tab[SMP_USER0 + slot].name);
                    app_say("RESAMPLED", m);
                }
                break;
            }
            case B_SEQ:                  /* SONG; again: the SONG BANK; again: DJ */
                if (ui.page == PG_SONGS) {
                    page_go(PG_DJ);
                    app_say("DJ", "K1 FADE  REC+SEL");
                    break;
                }
                if (ui.page == PG_SONG) {
                    page_go(PG_SONGS);
                    app_say("SONGS", "SAVE KEEPS  EDIT LOADS");
                    break;
                }
                page_go(PG_SONG);
                app_say("SONG", "SAVE CAPTURES  EDIT HOLDS");
                break;
            case B_SEL:
                if (ui.page == PG_EVOLVE)
                    page_go(PG_CIRCUIT);
                ui.track = (uint8_t)((ui.track + 1u) % NTRACK);
                say_sound(ROLE_NAME[proj.role[ui.track]]);
                ui.redraw = 1;
                break;
            case B_OCTDN:
            case B_OCTUP: {
                char t[4];
                ui.octave = (int8_t)clamp(ui.octave + (k == B_OCTUP ? 1 : -1), -2, 2);
                signed_text(ui.octave, t);
                app_say("OCTAVE", t);
                ui.settings_at = plat_ms() | 1u;
                break;
            }
            case B_PLAY:                 /* every track's life, on or off */
                life_play(!running);
                if (take.on == 1)
                    take.on = 0;
                app_say(running ? "PLAY" : "STOP", running && ext_on ? "EXT CLOCK" : "");
                break;
            case B_ARP:                  /* EVOLVE: four children; again: keep the one heard, four of its own */
                if (ui.page != PG_EVOLVE || !evo.open) {
                    evo_start();
                    page_go(PG_EVOLVE);
                    app_say("EVOLVE", "SELECT  ARP: KEEP");
                } else {
                    evo_choose(1);
                    say_sound("NEXT GEN");
                }
                ui.redraw = 1;
                break;
            default: app_say("SOON", ""); break;
            }
        }
    }
    if ((e = enc_read(EN_SELECT)) != 0)
        select_turn(e);
    if ((e = enc_read(EN_ALGO)) != 0)
        algo_turn(e);
    if ((e = enc_read(EN_PRESET)) != 0)
        preset_turn(e);
    for (k = 0; k < NKNOB; k++)
        if ((e = enc_read(EN_K1 + (int)k)) != 0)
            knob_turn((int)k, e);
    if (ui.page == PG_DJ && !(btn & (1u << B_REC)))
        bus_scratch_hold(0);             /* the hand off the record: back to the beat */
    if (!(btn & (1u << B_HOME)) && (ui.btn & (1u << B_HOME)) && ui.home_arm) {
        ui.home_arm = 0;
        if (ui.page == PG_MIX)
            sc_toggle(ui.track);
    }
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    {
        static const uint8_t PAGE_BTN[NPG] = {B_EDIT, B_HOME, B_GLO, B_SAVE, B_ARP, B_FX, B_SEQ, B_SEQ, B_SEQ, B_ENV, B_LFO};
        uint32_t lit = btn | 1u << PAGE_BTN[ui.page] | (running ? 1u << B_PLAY : 0u);
        plat_glow(1);
        plat_leds(lit, keys);
    }
}

void app_input_only(void) { input(); }

/* the knobs on screen: a bend (the circuit), or the page's settings */
static void knobs(int32_t y)
{
    int i;
    uint32_t now = plat_ms();
    for (i = 0; i < NKNOB; i++) {
        int32_t cx = 30 + i * 60;
        char t[16];
        int lit = ui.knob_lit == i && now - ui.knob_at < 400u;
        if (ui.page == PG_CIRCUIT) {
            uint8_t v = snd[ui.track].knob[i];
            knob_draw(cx, y + 24, 20, v, 1, lit ? C_TXT : TC, 1, i, lit);
            text_c(cx, y + 48, &FONT_T, knob_label(ui.track, i), C_MUTE);
            signed_text((int32_t)v - 64, t);
            text_c(cx, y + 60, &FONT_XS, t, lit ? TC : C_TXT);
        } else {
            kref_t r = knob_ref(i);
            int on = r.v != 0;
            knob_draw(cx, y + 24, 20, on ? *r.v : 0, r.def.fmt == F_BI, lit ? C_TXT : TC, on, i, lit);
            text_c(cx, y + 48, &FONT_T, on ? r.def.name : "-", on ? C_MUTE : C_FAINT);
            if (on) {
                fmt_val(t, r.def.fmt, *r.v);
                text_c(cx, y + 60, &FONT_XS, t, lit ? TC : C_TXT);
            }
        }
    }
}

/* the four bends under the canvas: what each mostly moves, its value from the middle */
static void bends(int32_t y)
{
    int i;
    uint32_t now = plat_ms();
    cv_rect(0, y, 240, 14, C_BG);
    for (i = 0; i < NKNOB; i++) {
        int32_t x = i * 60, v = (int32_t)snd[ui.track].knob[i] - 64, w = v * 27 / 64;
        int lit = ui.knob_lit == i && now - ui.knob_at < 400u;
        kb_being(i, x + 7, y + 7, 5, snd[ui.track].knob[i], 1, 1, lit);   /* the knob's being, small */
        cv_text(x + 14, y, &FONT_T, knob_label(ui.track, i), lit ? C_TXT : C_MUTE);
        cv_rect(x + 2, y + 12, 56, 1, C_FAINT);
        cv_rect(w < 0 ? x + 30 + w : x + 30, y + 11, w < 0 ? -w : w + 1, 3, lit ? C_TXT : TC);
    }
}

/* the circuit, as Pd would write it: its boxes in order, the OUT last (phase 3B draws the cables) */
static void circuit(int32_t y)
{
    const sound_t *s = &snd[ui.track];
    int j, x = 4, row = 0;
    char t[24];
    cv_rect(0, y, 240, 38, C_PANEL);
    for (j = 0; j < NNODE; j++) {
        uint8_t ty = s->p.node[j].type;
        int32_t w;
        if (!ty || ty >= NNT)
            continue;
        t[0] = 0;
        text_cat(t, NODE_NAME[ty]);
        w = text_w(&FONT_T, t) + 6;
        if (x + w > 236) {
            x = 4;
            if (++row > 2)
                break;
        }
        cv_rect(x, y + 2 + row * 12, w, 11, ty == NT_OUT ? TC : C_BG);
        cv_text(x + 3, y + 2 + row * 12, &FONT_T, t, ty == NT_OUT ? C_BG : C_TXT);
        x += w + 3;
    }
    t[0] = 0;
    text_cat(t, ROLE_NAME[s->role % NROLE]);
    if (s->muts) {
        char n[8];
        text_cat(t, " M");
        int_text(s->muts, n);
        text_cat(t, n);
    }
    cv_text(236 - text_w(&FONT_T, t), y + 26, &FONT_T, t, ROLE_C[s->role % NROLE]);
}

static void mix_tracks(int32_t y)
{
    int t;
    for (t = 0; t < NTRACK; t++) {
        int32_t x = t * 60;
        int sel = t == ui.track;
        cv_rect(x + 1, y, 58, 36, sel ? TRACK_C[t] : C_PANEL);
        cv_text(x + 4, y + 1, &FONT_T, proj.role[t] == R_EXPER ? "EXPERIM." : ROLE_NAME[proj.role[t]],
                sel ? C_BG : ROLE_C[proj.role[t]]);
        creature_draw(snd[t].p.name, x + 2, y + 15, 1, (int)eng_meter(t));
        tag_draw(snd[t].p.name, x + 22, y + 19, 28, 15);
        if (role_sc_own(proj.role[t]) ||
            (g_rcps.magic == RCP_MAGIC && (g_rcps.r[proj.role[t]].scon || g_rcps.r[proj.role[t]].scfx))) {
            cv_rect(x + 37, y + 27, 12, 8, sel ? C_BG : C_PANEL);   /* SC: its group uses SuperCollider's boxes */
            cv_text(x + 38, y + 27, &FONT_T, "SC", ROLE_C[R_STOCH]);
        }
        cv_rect(x + 50, y + 4, 6, 28, sel ? C_BG : C_FAINT);
        {
            int32_t h = (int32_t)(proj.level[t] * 28u / 127u);
            cv_rect(x + 50, y + 32 - h, 6, h, sel ? C_TXT : TRACK_C[t]);
        }
    }
}

static void glo_info(int32_t y)
{
    cv_rect(0, y, 240, 34, C_PANEL);
    if (ui.glorow == 0) {
        cv_text(6, y + 2, &FONT_M, "PAULA", eng_global.paula ? C_PAULA : C_FAINT);
        cv_text(100, y + 4, &FONT_T, "4 CHANNELS  8-BIT", C_MUTE);
        cv_text(100, y + 17, &FONT_T, eng_global.paula ? "AMIGA MODE ON" : "SELECT: MASTER", eng_global.paula ? C_PAULA : C_MUTE);
    } else if (ui.glorow == 1) {
        char b[24];
        cv_text(6, y + 2, &FONT_M, "MASTER", TC);
        b[0] = 0;                        /* the battery, in words */
        text_cat(b, "BATTERY ");
        if (bat.supply == 2)
            text_cat(b, "CHARGING");
        else if (bat.supply == 1)
            text_cat(b, "USB");
        else if (bat.pct < 0)
            text_cat(b, "--");
        else {
            char n[8];
            int_text(bat.pct, n);
            text_cat(b, n);
            text_cat(b, "%");
        }
        cv_text(120, y + 4, &FONT_T, b, bat.supply <= 0 && bat.pct >= 0 && bat.pct <= 15 ? C_PAULA : C_TXT);
        cv_text(120, y + 17, &FONT_T, "SELECT: HARMONY", C_MUTE);
    } else if (ui.glorow == 3) {
        char t[24], n[8];
        cv_text(6, y + 2, &FONT_M, "SYNC", TC);
        t[0] = 0;
        text_cat(t, ext_on ? "CLOCK EXT " : "CLOCK INT ");
        int_text(ext_on && ext_spt > 1.0f ? (int32_t)(44100.0f * 60.0f / (ext_spt * 24.0f) + 0.5f)
                                           : 60 + (int32_t)eng_global.tempo, n);
        text_cat(t, n);
        text_cat(t, " BPM");
        cv_text(100, y + 4, &FONT_T, t, ext_on ? C_PAULA : C_TXT);
        cv_text(100, y + 17, &FONT_T, PLAT_USB_CH >= 8 ? "USB: MASTER + 4 STEMS" : "USB: MASTER", C_MUTE);
    } else if (ui.glorow == 5) {
        char t[28];
        cv_text(6, y + 2, &FONT_M, "VIDEO", vid_on() ? C_PAULA : TC);
        t[0] = 0;
        if (vid_on()) {
            text_cat(t, "MIDI ");
            fmt_val(t + 5, F_CHAN, proj.vchan);
            text_cat(t, "  HITS 36-39");
        } else
            text_cat(t, "OFF: K1 TURNS IT ON");
        cv_text(100, y + 4, &FONT_T, t, vid_on() ? C_TXT : C_MUTE);
        cv_text(100, y + 17, &FONT_T,
                !vid_on() ? "FOR A VIDEO SYNTH" : proj.vusb > 63u && PLAT_USB_CH >= 8 ? "BEAT 48 BAR 49  USB 7-10"
                                                                                        : "BEAT 48 BAR 49  CC 20-24",
                C_MUTE);
    } else if (ui.glorow == 4) {
        static const char *const WHAT[NSTYLE] = {"THE DICE AS BUILT", "KICKS STABS HATS", "HOOVERS BREAKS VOX",
                                                 "PIANOS HARD KICKS", "BREAKS REESE VOX", "STRUCK PLUCKED BOWED",
                                                 "CLOUDS SLOW BELLS"};
        cv_text(6, y + 2, &FONT_M, "STYLE", TC);
        cv_text(100, y + 4, &FONT_T, STYLE_NAME[proj.style % NSTYLE], C_TXT);
        cv_text(100, y + 17, &FONT_T, WHAT[proj.style % NSTYLE], C_MUTE);
    } else {
        char t[24];
        t[0] = 0;
        text_cat(t, KEY_NAME[proj.key % 12u]);
        text_cat(t, " ");
        text_cat(t, MODE_NAME[proj.mode % NMODE]);
        cv_text(6, y + 2, &FONT_M, "HARMONY", TC);
        cv_text(130, y + 4, &FONT_T, t, C_TXT);
        t[0] = 0;
        if (proj.chords)
            fmt_val(t, F_PROG, proj.prog);
        else
            text_cat(t, "ONE CHORD");
        cv_text(130, y + 17, &FONT_T, t, C_MUTE);
    }
}

/* SPACE: the four sends as bars, the echo and the cloud as they are set */
static void space_info(int32_t y)
{
    const global_t *g = &eng_global;
    int t;
    char s[24];
    cv_rect(0, y, 240, 36, C_PANEL);
    for (t = 0; t < NTRACK; t++) {
        int32_t x = 4 + t * 26;
        int32_t he = g->send_echo[t] * 26 / 127, hs = g->send_space[t] * 26 / 127;
        cv_rect(x, y + 4, 9, 26, C_BG);
        cv_rect(x + 11, y + 4, 9, 26, C_BG);
        cv_rect(x, y + 30 - he, 9, he, t == ui.track ? C_TXT : TRACK_C[t]);
        cv_rect(x + 11, y + 30 - hs, 9, hs, t == ui.track ? C_TXT : TRACK_C[t]);
    }
    s[0] = 0;
    text_cat(s, "ECHO ");
    text_cat(s, DIV_NAME[g->echo_div & 7u]);
    cv_text(112, y + 3, &FONT_T, s, ui.sprow == 1 ? TC : C_MUTE);
    s[0] = 0;
    text_cat(s, g->sp_freeze > 63u ? "CLOUD FROZEN" : "CLOUD ");
    if (g->sp_freeze <= 63u)
        fmt_val(s + 6, F_T60, g->sp_decay);
    cv_text(112, y + 15, &FONT_T, s, g->sp_freeze > 63u ? C_PAULA : ui.sprow == 2 ? TC : C_MUTE);
    cv_text(200, y + 3, &FONT_T, SPACE_ROW[ui.sprow], C_MUTE);
    s[0] = 0;
    text_cat(s, "FX ");                  /* the track's: its circuit if on, else its sound's own */
    text_cat(s, eng_fx[ui.track].on ? eng_fx[ui.track].name : FX_T[snd[ui.track].p.slot[SL_FX].type % NFX].name);
    cv_text(112, y + 25, &FONT_T, s, C_MUTE);
}

/* the FX page's circuit rows: the channel's circuit on its canvas, its four knobs under it */
static void fx_page(void)
{
    static patch_t fp;
    int ch = fx_ch(), i;
    uint32_t now = plat_ms();
    char t[24];
    const chfx_t *f = &eng_fx[ch];
    __builtin_memcpy(fp.node, f->node, sizeof fp.node);
    pd_fx = (int8_t)ch;
    pd_draw(ch < NTRACK ? ch : ui.track, &fp, TC);
    pd_fx = -1;
    t[0] = 0;
    text_cat(t, FX_CH_NAME(ch));
    text_cat(t, " ");
    text_cat(t, f->name);
    pd_text(236 - pd_tw(t), PD_H + 8, t, PD_GREY);   /* (bottom right: the boxes are centred) */
    if (!f->on)                          /* off: the sound's own FX plays; FX again turns this on */
        pd_text(4, PD_H + 8, "OFF (FX: ON)", C_PAULA);
    cv_rect(0, 130, 240, 14, C_BG);
    for (i = 0; i < NKNOB; i++) {
        int32_t x = i * 60, w = f->k[i] * 54 / 127;
        int lit = ui.knob_lit == i && now - ui.knob_at < 400u;
        cv_text(x + 3, 130, &FONT_T, i == 3 ? "MIX" : FXF_K[f->fam % NFXF][i], lit ? C_TXT : C_MUTE);
        cv_rect(x + 2, 142, 56, 1, C_FAINT);
        cv_rect(x + 2, 141, w + 1, 3, lit ? C_TXT : TC);
    }
}

/* the bank: 32 slots, four columns; SAVE keeps the track's sound in the one picked, EDIT brings it back */
static void bank_page(int32_t y)
{
    int k;
    for (k = 0; k < BANK_N; k++) {
        int32_t x = (k / 8) * 60, yy = y + (k % 8) * 13;
        int sel = k == ui.bslot, used = bank_used >> k & 1u;
        char t[16];
        if (sel)
            cv_rect(x + 1, yy - 1, 58, 13, TC);
        int_text(k + 1, t);
        cv_text(x + 3, yy, &FONT_T, t, sel ? C_BG : C_FAINT);
        if (used)
            tag_draw(bank_name[k], x + 16, yy - 1, 42, 13);
        else
            cv_text(x + 17, yy, &FONT_T, "-", sel ? C_BG : C_FAINT);
    }
    cv_text(4, y + 106, &FONT_T, "SAVE: KEEP HERE    EDIT: LOAD", C_MUTE);
}

/* the four children: each a strip of its circuit, a block per node: dark as the parent, the track's colour where
 * it changed (bright: a part or a cable, half: a value); the one heard framed */
static void evolve_page(int32_t y)
{
    int i, j;
    for (i = 0; i < NCHILD; i++) {
        const sound_t *c = i == evo.focus ? &snd[evo.track] : &evo.child[i];
        int32_t x = (i % 2) * 120, yy = y + (i / 2) * 51;
        int sel = i == evo.focus, changes = 0;
        char t[16];
        cv_rect(x + 1, yy, 118, 49, sel ? TC : C_PANEL);
        cv_rect(x + 3, yy + 2, 114, 45, C_BG);
        t[0] = 'C';
        t[1] = (char)('1' + i);
        t[2] = 0;
        cv_text(x + 6, yy + 3, &FONT_T, t, sel ? TC : C_FAINT);
        tag_draw(c->p.name, x + 20, yy + 2, 70, 17);
        creature_draw(c->p.name, x + 95, yy + 3, 1, sel ? (int)eng_meter(evo.track) : 0);
        for (j = 0; j < NNODE; j++) {    /* its DNA */
            const node_t *a = &c->p.node[j], *b = &evo.parent.p.node[j];
            int32_t bx = x + 6 + j * 3;
            uint16_t col;
            if (!a->type && !b->type) {
                cv_rect(bx, yy + 20, 2, 9, C_PANEL);
                continue;
            }
            if (a->type != b->type || __builtin_memcmp(a->src, b->src, 3)) {
                col = TC;
                changes += 2;
            } else if (__builtin_memcmp(a->val, b->val, 3)) {
                col = sel ? C_MUTE : C_FAINT;
                changes++;
                cv_rect(bx, yy + 20, 2, 9, C_FAINT);
                cv_rect(bx, yy + 25, 2, 4, TC);
                continue;
            } else {
                col = C_FAINT;
            }
            cv_rect(bx, yy + 20, 2, 9, col);
        }
        if (__builtin_memcmp(c->bend, evo.parent.bend, sizeof c->bend))
            cv_text(x + 6, yy + 32, &FONT_T, "KNOBS NEW", TC), changes++;
        else
            cv_text(x + 6, yy + 32, &FONT_T, i == 0 ? "CLOSE" : i == 3 ? "WILD" : "", C_FAINT);
        int_text(changes, t);
        cv_text(x + 114 - text_w(&FONT_T, t), yy + 32, &FONT_T, t, sel ? TC : C_FAINT);
    }
}

static void draw_top(void)
{
    cv_begin(240, 144, C_BG);
    header();
    switch (ui.page) {
    case PG_CIRCUIT:
        pd_draw(ui.track, &eng_patch[ui.track], TC);
        bends(130);
        break;
    case PG_MIX:
        mix_tracks(26);
        knobs(68);
        break;
    case PG_GLO:
        glo_info(26);
        knobs(66);
        break;
    case PG_SPACE:
        if (ui.sprow >= 3)
            fx_page();
        else {
            space_info(26);
            knobs(66);
        }
        break;
    case PG_SONG:
        song_page(26);
        knobs(66);
        break;
    case PG_SONGS: songbank_page(27); break;
    case PG_DJ:
        dj_page(26);
        knobs(66);
        break;
    case PG_EVOLVE:
        evolve_page(26);
        bends(130);
        break;
    case PG_PATCH: pe_draw(); break;
    case PG_LFO:
        lfo_page(26);
        lfo_knobs(66);
        break;
    default: bank_page(27); break;
    }
    am_frame(23, 121);
    am_wipe_draw(TC);
    cv_blit(0, 0);
}

/* the stage: the track's mascot big, the scope and the load beside it; the four mascots small below, each with
 * its level */
static void draw_bottom(void)
{
    static int16_t sc[168];
    int32_t i, py = 0;
    char t[24];
    uint32_t now = plat_ms();
    cv_begin(240, 96, C_BG);
    {                                    /* the big one */
        pose_t o = mascot_pose(ui.track, now);
        am_plasma(0, 0, 68, 60, TC, now, eng_meter(ui.track));   /* (amiga.h) */
        cv_rect(0, 60, 68, 4, TC);
        const spr_t *s = &masc[ui.track].spr;
        int32_t k = s->w ? 64 / (int32_t)(s->w > s->h ? s->w : s->h) : 1;
        k = k < 1 ? 1 : k;
        spr_tint_ix = 3;
        spr_tint_c = o.tint;
        spr_draw(s, o.frame, 2 + (64 - (int32_t)s->w * k) / 2 + o.dx, (64 - (int32_t)s->h * k) / 2 + o.dy, k, o.shift, o.flags);
        spr_tint_ix = -1;
        if (o.sleep)
            cv_text(56, 2 + (int32_t)((now / 600u) & 3u), &FONT_B, "Z", C_FAINT);
    }
    {                                    /* the scope's ground (amiga.h): twister in DJ, a dot tunnel while it plays, stars */
        uint32_t lv = 0;
        for (i = 0; i < NTRACK; i++)
            lv += eng_meter(i);
        lv = lv > 1000u ? 1000u : lv;
        if (ui.page == PG_DJ)
            am_twister(72, 13, 168, 37, now, lv, C_TXT, C_PAULA, dj.xf);
        else if (running)
            am_tunnel(72, 11, 168, 39, now, lv, six_n / 4u, TC);
        else
            am_stars(72, 11, 168, 39, lv, TC);
    }
    cv_rect(72, 37, 168, 1, C_FAINT);
    eng_scope(sc, 168);
    for (i = 0; i < 168; i++) {          /* the mix */
        int32_t yy = 37 - sc[i] * 24 / 16000;
        yy = clamp(yy, 13, 61);
        if (i)
            cv_line(72 + i - 1, py, 72 + i, yy, TC);
        py = yy;
    }
    {                                    /* the load: now, the peak, dropouts, voices */
        char n[8];
        int32_t x;
        uint32_t xr = plat_xruns();
        t[0] = 0;
        text_cat(t, "CPU ");
        int_text((int32_t)ui.cpu, n);
        text_cat(t, n);
        text_cat(t, "% PK ");
        int_text((int32_t)ui.cpu_peak, n);
        text_cat(t, n);
        text_cat(t, "%");
        x = cv_text(74, 0, &FONT_T, t, ui.cpu_peak >= 85u ? C_PAULA : C_MUTE);
        t[0] = 0;
        text_cat(t, "X");
        int_text((int32_t)xr, n);
        text_cat(t, n);
        cv_text(x + 6, 0, &FONT_T, t, xr ? C_PAULA : C_MUTE);
        t[0] = 'V';
        int_text(eng_active(), t + 1);
        {
            char cn[4];
            int_text(eng_voice_cap_now(), cn);
            text_cat(t, "/");
            text_cat(t, cn);
        }
        cv_text(238 - text_w(&FONT_T, t), 0, &FONT_T, t, ui.test ? TC : C_MUTE);
        cv_text(206 - text_w(&FONT_T, t), 0, &FONT_T, ui.cores == 2 ? "2C" : "1C", ui.cores == 2 ? C_MUTE : C_PAULA);
        t[0] = 0;
        text_cat(t, "OCT ");
        signed_text(ui.octave, t + 4);
        cv_text(74, 51, &FONT_T, t, C_MUTE);
        {                                /* the track's life: its steps, the one playing lit */
            const life_t *l = running ? &run[ui.track].l : &snd[ui.track].life;
            int st = l->steps ? l->steps : 16, s2;
            int32_t cw = 88 / st;
            for (s2 = 0; s2 < st; s2++) {
                int on = l->trig >> s2 & 1u, cur = running && s2 == run[ui.track].pos;
                cv_rect(112 + s2 * cw, 53, cw - 1, 6,
                        cur ? (on ? C_TXT : C_MUTE) : on ? (running ? TC : C_MUTE) : C_PANEL);
            }
        }
        if (eng_global.paula)
            cv_text(238 - text_w(&FONT_T, "PAULA"), 51, &FONT_T, "PAULA", C_PAULA);
    }
    for (i = 0; i < NTRACK; i++) {       /* the four: small, dancing to their level */
        int32_t x = i * 60, m = (int32_t)(eng_meter(i) * 26u / 1000u);
        int sel = i == ui.track;
        pose_t o = mascot_pose(i, now);
        char n[2];
        cv_rect(x + 1, 65, 58, 31, sel ? C_PANEL : C_BG);
        cv_rect(x + 1, 65, 58, 2, sel ? TRACK_C[i] : C_FAINT);
        spr_tint_ix = 3;
        spr_tint_c = o.tint;
        spr_draw(&masc[i].spr, o.frame, x + 6 + o.dx, 64 + o.dy / 2, 1, o.shift,
                 o.flags | (sel ? 0 : SPR_DIM) | (masc[i].spr.w > 32u ? SPR_HALF : 0));
        spr_tint_ix = -1;
        n[0] = (char)('1' + i);
        n[1] = 0;
        cv_text(x + 42, 68, &FONT_B, n, TRACK_C[i]);
        cv_rect(x + 52, 68, 4, 26, C_FAINT);
        cv_rect(x + 52, 94 - m, 4, m, TRACK_C[i]);
    }
    cv_blit(0, 144);
}

/* the title (Art Base/WareHousePlanet_Title.png, gen/art_builtin.h) on the dark ground: the boot screen, then held
 * a moment after the start (any key, button or knob goes on at once) */
static uint32_t intro_until;
static void title_draw(void)
{
    int32_t y0 = (240 - TITLE_H) / 2 - 10, x, y;
    lcd_fill(0, 0, 240, 240, C_BG);
    cv_begin(TITLE_W, TITLE_H, C_BG);
    for (y = 0; y < TITLE_H; y++)
        for (x = 0; x < TITLE_W; x++) {
            uint8_t b = TITLE_PX[(y * TITLE_W + x) >> 1], ix = (uint8_t)((x & 1) ? b & 15u : b >> 4);
            if (ix)
                cv_pset(x, y, TITLE_PAL[ix]);
        }
    cv_blit((240u - TITLE_W) / 2u, (uint32_t)y0);
    cv_begin(240, 12, C_BG);
    {
        static const char *const TAG = "ROLL  MUTATE  EVOLVE";
        cv_text((240 - text_w(&FONT_T, TAG)) / 2, 1, &FONT_T, TAG, C_FAINT);
    }
    cv_blit(0, (uint32_t)(y0 + TITLE_H + 14));
}
void app_splash(void) { title_draw(); }

/* the title as a cracktro (amiga.h), while it is up: stars flying behind the art, the words riding a sine along the
 * foot. The screen in two bands (a canvas is at most 240 x 144) */
static void title_rows(int32_t y, int32_t r0, int32_t r1)   /* the art's rows r0 .. r1-1, row r0 at canvas row y */
{
    int32_t r, x;
    for (r = r0; r < r1 && r < TITLE_H; r++)
        for (x = 0; x < TITLE_W; x++) {
            uint8_t b = TITLE_PX[(r * TITLE_W + x) >> 1], ix = (uint8_t)((x & 1) ? b & 15u : b >> 4);
            if (ix)
                cv_pset(x, y + r - r0, TITLE_PAL[ix]);
        }
}
static void title_anim(uint32_t now)
{
    static const char SCROLL[] = "WAREHOUSE PLANET ... FOUR MASCOTS, NO PRESETS ... ROLL - MUTATE - EVOLVE ... "
                                 "HOOVERS, BREAKS, HAPPY PIANOS, 90s VOICES ... PRESS ANY KEY ...";
    int32_t y0 = (240 - TITLE_H) / 2 - 10, split = 144 - y0;
    cv_begin(240, 144, C_BG);
    am_stars(0, 0, 240, 240, 250, C_MUTE);   /* one field over the whole screen, its upper rows here */
    title_rows(y0, 0, split);
    cv_blit(0, 0);
    cv_begin(240, 96, C_BG);
    am_stars_again(-144);                /* the same stars, their lower rows */
    title_rows(0, split, TITLE_H);
    am_scroller(74, SCROLL, now, RGB(70, 215, 255));
    cv_blit(0, 144);
}

void app_ui_init(void)
{
    touch_on(1);
    mascots_init();
    title_draw();
    intro_until = plat_ms() + 2500u;
    ui.bpm_follow = 127;
    ui.redraw = 1;
}

/* the load: plat_cpu_pct with a 3 s peak; LOAD TEST plays six notes over the four tracks, again every 400 ms, so
 * every voice runs its track's chain (the worst case is the heaviest presets on every track) */
static void load_watch(uint32_t now)
{
    static const int8_t TT[ENG_VOICES] = {0, 1, 2, 3, 2, 3};
    static const uint8_t TN[ENG_VOICES] = {48, 55, 60, 64, 67, 72};
    static uint8_t was;
    int i;
    ui.cpu = plat_cpu_pct();
    if (ui.cpu >= ui.cpu_peak || now - ui.cpu_peak_at > 3000u) {
        ui.cpu_peak = ui.cpu;
        ui.cpu_peak_at = now;
    }
    {                                    /* the circuits' guard: past 90 % for a second, the dearest one off */
        static uint32_t hot_since;
        if (ui.cpu < 90u || !fx_circuits_on())
            hot_since = now;
        else if (now - hot_since >= 1000u) {
            int c, best = -1, bc = -1;
            for (c = 0; c < NCHFX; c++)
                if (eng_fx[c].on && graph_cost(eng_fx[c].node) > bc) {
                    bc = graph_cost(eng_fx[c].node);
                    best = c;
                }
            eng_fx[best].on = 0;
            eng_fx_new(best);
            app_say(eng_fx[best].name, "OFF: CPU FULL");
            hot_since = now;
        }
    }
    {                                    /* the brake: past 80 % a voice less (oldest first), back when it is calm */
        static uint32_t at, calm_since;
        int cap = eng_voice_cap_now();
        if (ui.cpu >= 80u && cap > 3 && now - at >= 250u) {
            eng_voice_cap(cap - 1);
            at = now;
            calm_since = now;
        } else if (ui.cpu >= 60u) {
            calm_since = now;
        } else if (cap < ENG_VOICES && now - calm_since >= 2000u) {
            eng_voice_cap(cap + 1);
            calm_since = now;
        }
    }
    if (ui.test && (!was || now - ui.test_at >= 400u)) {
        for (i = 0; i < ENG_VOICES; i++) {
            if (was)
                eng_q_note(TT[i], TN[i], 0);
            eng_q_note(TT[i], TN[i], 110);
        }
        ui.test_at = now;
    } else if (!ui.test && was) {
        for (i = 0; i < ENG_VOICES; i++)
            eng_q_note(TT[i], TN[i], 0);
    }
    was = ui.test != 0;
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    static uint32_t lit_redraw;
    input();
    masc_play = running;
    ann_tick(now);
    load_watch(now);
    battery_watch(now);
    song_tick();
    gran_tick(now);
    mut_tick();
    dj_tick();
    take_tick(now);
    vid_levels(now);
    if (ui.page == PG_SONG && sg.playing && (ui.frame & 7u) == 0u)   /* the playhead moves */
        ui.redraw = 1;
    if (ui.settings_at && now - ui.settings_at > 3000u) {   /* the settings, kept once the hands rest */
        ui.settings_at = 0;
        project_save();
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }
    if (ui.knob_lit >= 0 && now - ui.knob_at >= 400u && lit_redraw != ui.knob_at) {
        lit_redraw = ui.knob_at;
        ui.redraw = 1;
    }
    if ((ui.page == PG_CIRCUIT || ui.page == PG_EVOLVE) && (ui.frame & 3u) == 0u)   /* the cables follow the signal */
        ui.redraw = 1;
    if (intro_until) {                   /* the title, until its time is up or a hand moves */
        if (now < intro_until && !ui.keys && !ui.btn && !hand_moved) {
            if ((ui.frame++ & 1u) == 0u)
                title_anim(now);
            return;
        }
        intro_until = 0;
        lcd_fill(0, 0, 240, 240, C_BG);
        ui.redraw = 1;
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw_top();
    }
    if ((ui.frame++ & 1u) == 0u)
        draw_bottom();
}

#ifdef PLAT_HOST
extern double eng_pt[4];
extern uint32_t eng_pc[2];
int app_expect(const char *what, int *got)
{
    if (!strncmp(what, "forcesrc", 8)) { /* forcesrcN: the dice start every sound from source N (RS_*), 99 as they
                                          * would; answers 1 */
        int n = atoi(what + 8);
        g_force_src = n >= 0 && n < NRS ? n : -1;
        *got = 1;
    } else if (!strncmp(what, "gencost", 7)) {   /* gencostN: N sounds rolled in every group, each graph run 0.5 s
                                                  * on a held note: nodes, the ones heard, the cost; answers 0 */
        static sound_t gs;
        static nstate_t ns;
        static int16_t d0[NODE_DELAY], d1[NODE_DELAY];
        static float ob[NODE_BLOCK];
        int nr = atoi(what + 7), r, q;
        nctl_t c;
        __builtin_memset(&c, 0, sizeof c);
        c.note_hz = 220.0f;
        c.gate = 1.0f;
        c.vel = 0.8f;
        c.env1 = c.env2 = 0.8f;
        c.m[0] = c.m[1] = c.m[2] = c.m[3] = 0.5f;
        {
            extern double node_pt[NNT];
            extern uint32_t node_pn[NNT];
            __builtin_memset(node_pt, 0, sizeof node_pt);
            __builtin_memset(node_pn, 0, sizeof node_pn);
        }
        for (r = 0; r < NROLE; r++) {
            double tot = 0.0, mx = 0.0;
            int nn = 0, nl = 0, np = 0, est[64], ne = 0;
            for (q = 0; q < nr; q++) {
                int b, j;
                uint32_t live;
                double t0;
                __builtin_memset(&gs, 0, sizeof gs);
                gen_sound(&gs, r, 0x1234567u + (uint32_t)q * 7919u + (uint32_t)r * 104729u);
                if (gs.p.slot[SL_OSCA].type != OA_PATCH)
                    continue;
                np++;
                if (ne < 64)
                    est[ne++] = graph_cost(gs.p.node);
                live = nodes_live(gs.p.node);
                for (j = 0; j < NNODE; j++)
                    if (gs.p.node[j].type) {
                        nn++;
                        nl += (int)(live >> j & 1u);
                    }
                nodes_reset(&ns, 7u);
                __builtin_memset(d0, 0, sizeof d0);
                __builtin_memset(d1, 0, sizeof d1);
                t0 = ENG_CYC();
                for (b = 0; b < 22050 / (int)NODE_BLOCK; b++)
                    nodes_run(gs.p.node, &c, &ns, d0, d1, ob, NODE_BLOCK);
                t0 = (ENG_CYC() - t0) / 22050.0;
                tot += t0;
                if (t0 > mx)
                    mx = t0;
            }
            {                            /* the estimates (NODE_COST), sorted: the median, 90 %, the most */
                int x, y;
                for (x = 1; x < ne; x++)
                    for (y = x; y > 0 && est[y - 1] > est[y]; y--) {
                        int t = est[y];
                        est[y] = est[y - 1];
                        est[y - 1] = t;
                    }
                if (ne)
                    printf("gencost %-12s est median %d, 90%% %d, max %d\n", ROLE_NAME[r], est[ne / 2], est[ne * 9 / 10],
                           est[ne - 1]);
            }
            printf("gencost %-12s patch %2d/%d nodes %5.1f heard %5.1f  avg %.0f cyc/sample  max %.0f cyc/sample\n",
                   ROLE_NAME[r], np, nr, np ? (double)nn / np : 0.0, np ? (double)nl / np : 0.0, np ? tot / np : 0.0, mx);
        }
        {                                /* where it went: every node type's share, its cost a sample */
            extern double node_pt[NNT];
            extern uint32_t node_pn[NNT];
            int ty;
            for (ty = 0; ty < NNT; ty++)
                if (node_pn[ty])
                    printf("gencost node %-8s %6.1f Mcyc  %5.1f cyc/sample\n", NODE_NAME[ty],
                           node_pt[ty] / 1e6, node_pt[ty] / node_pn[ty]);
        }
        *got = 0;
    } else if (!strncmp(what, "forceinst", 9)) {   /* forceinstN: INSTRUMENTS builds instrument N (gen.h IN_*), 99
                                                    * any; answers 1 */
        int n = atoi(what + 9);
        g_force_inst = n >= 0 && n < NIN ? n : -1;
        *got = 1;
    } else if (!strcmp(what, "dumpnodes")) {   /* prints the track's circuit, a node a line; answers its node count */
        const patch_t *pp = &snd[ui.track].p;
        int j, n = 0;
        printf("circuit %s (made %d, amp %d %d %d %d %d)\n", pp->name, snd[ui.track].made, pp->slot[SL_AMP].type,
               pp->slot[SL_AMP].k[0], pp->slot[SL_AMP].k[1], pp->slot[SL_AMP].k[2], pp->slot[SL_AMP].k[3]);
        for (j = 0; j < NNODE; j++) {
            const node_t *nd = &pp->node[j];
            if (!nd->type)
                continue;
            n++;
            printf("  %2d %-7s %3d:%3d %3d:%3d %3d:%3d rsv %d\n", j + 1, NODE_NAME[nd->type], nd->src[0], nd->val[0],
                   nd->src[1], nd->val[1], nd->src[2], nd->val[2], nd->rsv);
        }
        *got = n;
    } else if (!strcmp(what, "prof")) {  /* prints the render's profile, then starts it again */
        printf("prof Mcyc: voices %.0f, tracks+mix %.0f (bus %.0f), all %.0f; blocks %u, short %u\n",
               eng_pt[0] / 1e6, eng_pt[1] / 1e6, eng_pt[2] / 1e6, eng_pt[3] / 1e6, eng_pc[0], eng_pc[1]);
        {
            extern double node_pt[NNT];
            extern uint32_t node_pn[NNT];
            int ty;
            for (ty = 0; ty < NNT; ty++)
                if (node_pn[ty])
                    printf("  node %-8s %6.1f Mcyc  %5.1f cyc/sample\n", NODE_NAME[ty], node_pt[ty] / 1e6,
                           node_pt[ty] / node_pn[ty]);
            __builtin_memset(node_pt, 0, sizeof node_pt);
            __builtin_memset(node_pn, 0, sizeof node_pn);
        }
        __builtin_memset(eng_pt, 0, sizeof eng_pt);
        __builtin_memset(eng_pc, 0, sizeof eng_pc);
        *got = 0;
    } else if (!strcmp(what, "pdnodes")) {   /* every node from SUB on, alone, fed a saw with a pulse in it: how many
                                              * go wild or stay silent; prints each one's level and cost */
        static nstate_t ns;
        static int16_t d0[NODE_DELAY], d1[NODE_DELAY];
        static float ob[NODE_BLOCK];
        node_t g[NNODE];
        nctl_t c;
        int ty, bad = 0;
        __builtin_memset(&c, 0, sizeof c);
        c.note_hz = 220.0f;
        c.gate = 1.0f;
        c.vel = 0.8f;
        for (ty = NT_SUB; ty < NNT; ty++) {
            int b, k, wild = 0;
            double sum = 0.0, t0;
            __builtin_memset(g, 0, sizeof g);
            g[0].type = NT_SAW;          /* a saw at the note */
            g[0].src[0] = SRC_NOTE;
            g[0].val[0] = 64;
            g[1].type = NT_PULSE;        /* a pulse, 6 a second */
            g[1].val[0] = (uint8_t)(fm_log2f(12.0f) * (127.0f / 15.29f) + 0.5f);
            g[1].val[1] = 30;
            g[2].type = NT_ADD;
            g[2].src[0] = SRC_NODE0;
            g[2].val[0] = 24;
            g[2].src[1] = SRC_NODE0 + 1;
            g[2].val[1] = 127;
            g[3].type = (uint8_t)ty;
            g[3].rsv = node_kinds(ty) ? 1 : 0;
            for (k = 0; k < 3; k++) {
                g[3].val[k] = 90;
                if (NODE_KIND[ty][k] == IK_IN) {
                    g[3].src[k] = SRC_NODE0 + 2;
                    g[3].val[k] = 64;
                }
                if (NODE_KIND[ty][k] == IK_HZ && k == 0) {
                    g[3].src[k] = SRC_NOTE;
                    g[3].val[k] = 64;
                }
            }
            g[4].type = NT_OUT;
            g[4].src[0] = SRC_NODE0 + 3;
            g[4].val[0] = 64;
            g[4].val[2] = 64;
            nodes_reset(&ns, 7u);
            t0 = ENG_CYC();
            for (b = 0; b < 44100 / (int)NODE_BLOCK; b++) {
                uint32_t i;
                nodes_run(g, &c, &ns, d0, d1, ob, NODE_BLOCK);
                for (i = 0; i < NODE_BLOCK; i++) {
                    float v = ns.out[3][i];
                    if (!(v == v) || fm_fabsf(v) > 100.0f)
                        wild = 1;
                    sum += (double)v * v;
                }
            }
            t0 = (ENG_CYC() - t0) / 44100.0;
            sum = fm_sqrtf((float)(sum / 44100.0));
            if (wild || sum < 1.0e-4)
                bad++;
            printf("pdnode %-10s rms %.4f%s  %.0f cyc/sample (graph)\n", PD_OBJ[ty], sum,
                   wild ? " WILD" : sum < 1.0e-4 ? " SILENT" : "", t0);
        }
        *got = bad;
    } else if (!strcmp(what, "fxsweep")) {   /* FX circuits: many rolled (every channel, every style) and mutated, each
                                              * run on noise and a beat: the ones bad (insane, too dear, NaN, too
                                              * loud); the most a circuit cost, the families seen */
        static nstate_t ns;
        static int16_t tape[NODE_TAPE];
        static float ib[NODE_BLOCK], ob[NODE_BLOCK];
        static chfx_t f;
        nctl_t c;
        int r, b, i, bad = 0, worst = 0, fams = 0, ch;
        uint32_t x = 12345u;
        for (r = 0; r < 1500; r++) {
            float pk = 0.0f;
            ch = r % NCHFX;
            fx_roll(&f, ch, r / NCHFX % NSTYLE, 0xC0FFEEu + (uint32_t)r * 2654435761u, r & 1);
            if (r % 3 == 1)
                fx_mutate(&f, 1 + r % 4, (uint32_t)r * 7u + 1u);
            fams |= 1 << f.fam;
            if (graph_cost(f.node) > worst)
                worst = graph_cost(f.node);
            if (!fx_ok(&f)) {
                bad++;
                continue;
            }
            nodes_reset(&ns, f.seed);
            __builtin_memset(tape, 0, sizeof tape);
            __builtin_memset(&c, 0, sizeof c);
            c.note_hz = 2.0f;
            c.vel = 0.8f;
            c.in = ib;
            c.tape = tape;
            for (i = 0; i < NKNOB; i++)
                c.m[i] = (float)f.k[i] / 127.0f;
            for (b = 0; b < 600; b++) {  /* 0.43 s */
                c.gate = (b / 40) & 1 ? 0.0f : 1.0f;
                c.env1 = 0.7f;
                for (i = 0; i < (int)NODE_BLOCK; i++) {
                    x = x * 1664525u + 1013904223u;
                    ib[i] = ((float)(int32_t)x * (1.0f / 2147483648.0f)) * 0.5f * (b & 32 ? 1.0f : 0.3f);
                }
                nodes_run(f.node, &c, &ns, 0, 0, ob, NODE_BLOCK);
                for (i = 0; i < (int)NODE_BLOCK; i++) {
                    uint32_t u;
                    float a = ob[i] < 0.0f ? -ob[i] : ob[i];
                    __builtin_memcpy(&u, &ob[i], 4);
                    if ((u >> 23 & 0xFFu) == 0xFFu)
                        a = 1e9f;
                    if (a > pk)
                        pk = a;
                }
            }
            if (pk > 8.0f) {
                bad++;
                if (bad < 6)
                    printf("fxsweep bad: %s fam %d peak %.1f\n", f.name, f.fam, (double)pk);
            }
        }
        printf("fxsweep: %d bad of 1500, the dearest %d (budget %d), families 0x%x\n", bad, worst, FX_BUDGET, fams);
        *got = bad;
    } else if (!strcmp(what, "nodecosts")) {   /* every node type alone after a saw (as pdnodes), less the graph
                                                * without it: a table of cyc/sample for gen.h's NODE_COST */
        static nstate_t ns;
        static int16_t d0[NODE_DELAY], d1[NODE_DELAY];
        static float ob[NODE_BLOCK];
        node_t g[NNODE];
        nctl_t c;
        int ty, k, b, rep;
        double base = 0.0;
        __builtin_memset(&c, 0, sizeof c);
        c.note_hz = 220.0f;
        c.gate = 1.0f;
        c.vel = 0.8f;
        c.env1 = c.env2 = 0.8f;
        printf("nodecosts");
        for (ty = 0; ty < NNT; ty++) {
            double best = 1e9;
            for (rep = 0; rep < 5; rep++) {
                double t0;
                __builtin_memset(g, 0, sizeof g);
                g[0].type = NT_SAW;
                g[0].src[0] = SRC_NOTE;
                g[0].val[0] = 64;
                g[1].type = (uint8_t)ty;
                for (k = 0; k < 3 && ty; k++) {
                    g[1].val[k] = 90;
                    if (NODE_KIND[ty][k] == IK_IN) {
                        g[1].src[k] = SRC_NODE0;
                        g[1].val[k] = 64;
                    }
                    if (NODE_KIND[ty][k] == IK_HZ && k == 0) {
                        g[1].src[k] = SRC_NOTE;
                        g[1].val[k] = 64;
                    }
                }
                g[2].type = NT_OUT;
                g[2].src[0] = SRC_NODE0 + 1;
                g[2].val[0] = 64;
                g[2].val[2] = 64;
                nodes_reset(&ns, 7u);
                t0 = ENG_CYC();
                for (b = 0; b < 22050 / (int)NODE_BLOCK; b++)
                    nodes_run(g, &c, &ns, d0, d1, ob, NODE_BLOCK);
                t0 = (ENG_CYC() - t0) / 22050.0;
                if (t0 < best)
                    best = t0;
            }
            if (!ty)
                base = best;
            printf(" %s=%.0f cyc/sample", NODE_NAME[ty], best - base);
        }
        printf("\n");
        *got = 0;
    } else if (!strcmp(what, "pefree")) {   /* PATCH, for a test: picks the first empty place; 1: one found */
        int j;
        for (j = 0; j < NNODE && snd[ui.track].p.node[j].type; j++)
            ;
        if (j < NNODE)
            pe.sel = (int8_t)j;
        *got = j < NNODE;
    } else if (!strcmp(what, "vidseen"))   /* VIDEO: what went out to MIDI */
        *got = vid_seen;
    else if (!strcmp(what, "pesel"))   /* PATCH: the box picked, its object, held */
        *got = pe.sel;
    else if (!strcmp(what, "petype"))
        *got = snd[ui.track].p.node[pe.sel].type;
    else if (!strcmp(what, "peheld"))
        *got = node_locked(&snd[ui.track].p, pe.sel);
    else if (!strcmp(what, "peval0"))
        *got = snd[ui.track].p.node[pe.sel].val[0];
    else if (!strcmp(what, "pesrc"))
        *got = snd[ui.track].p.node[pe.sel].src[pe.inlet];
    else if (!strcmp(what, "exper")) {   /* EXPERIMENTAL: the track's sound has a seed, keys differ, a key repeats */
        const patch_t *p = &snd[ui.track].p;
        uint32_t a = eng_vx_sig(p, 60), b = eng_vx_sig(p, 62), c = eng_vx_sig(p, 67);
        *got = (p->rsv != 0) | (a != b) << 1 | (b != c) << 2 | (a == eng_vx_sig(p, 60)) << 3 |
               (p->slot[SL_OSCA].type == OA_PATCH) << 4;
    } else if (!strcmp(what, "nheld"))  /* how many boxes of the track are held */
    {
        int j, c = 0;
        for (j = 0; j < NNODE; j++)
            c += node_locked(&snd[ui.track].p, j);
        *got = c;
    } else if (!strcmp(what, "ext"))     /* an outside clock leads */
        *got = ext_on;
    else if (!strcmp(what, "extbpm"))
        *got = ext_spt > 1.0f ? (int)(44100.0f * 60.0f / (ext_spt * 24.0f) + 0.5f) : 0;
    else if (!strcmp(what, "sixn"))
        *got = (int)six_n;
    else if (!strcmp(what, "rec"))
        *got = rec_on;
    else if (!strcmp(what, "trig"))      /* the track's steps, as bits */
        *got = snd[ui.track].life.trig;
    else if (!strcmp(what, "slide"))
        *got = snd[ui.track].life.slide;
    else if (!strcmp(what, "accent"))
        *got = snd[ui.track].life.acc;
    else if (!strcmp(what, "take"))
        *got = take.on;
    else if (!strcmp(what, "songs")) {   /* songs in the bank */
        int k;
        *got = 0;
        for (k = 0; k < SB_N; k++)
            *got += sb_head(k) != 0;
    } else if (!strcmp(what, "tempo"))
        *got = eng_global.tempo;
    else if (what[0] == 'n' && what[1] == 'o' && what[2] == 'd' && what[3] == 'e' && what[4] >= '0' && what[4] <= '9') {
        int ty = atoi(what + 4), j;      /* nodeN: how many nodes of type N the track's circuit has */
        *got = 0;
        for (j = 0; j < NNODE; j++)
            *got += snd[ui.track].p.node[j].type == ty;
    } else if (!strcmp(what, "rcps"))   /* the roles a recipe steers */
        *got = rcp_count();
    else if (!strcmp(what, "fxtype"))   /* the track's FX circuit: its family */
        *got = eng_fx[ui.track].fam;
    else if (!strcmp(what, "fxmaster"))  /* the master's */
        *got = eng_fx[FX_MASTER].fam;
    else if (!strcmp(what, "fxok")) {    /* the five circuits sane: a bit each */
        int c;
        *got = 0;
        for (c = 0; c < NCHFX; c++)
            *got |= fx_ok(&eng_fx[c]) << c;
    }
    else if (!strcmp(what, "sprow"))
        *got = ui.sprow;
    else if (!strcmp(what, "lforow"))
        *got = ui.lforow;
    else if (!strcmp(what, "lfosync"))  /* the track's LFOs on the tempo: a bit each */
        *got = (snd[ui.track].p.lfo[0].shape >> 7) | (snd[ui.track].p.lfo[1].shape >> 7) << 1;
    else if (!strcmp(what, "lfo1")) {   /* LFO 1 as the knobs say it: shape, rate byte, the motion's rows */
        int m, n = 0;
        for (m = 0; m < NMOD; m++)
            n += snd[ui.track].p.mod[m].src == MS_LFO1 || snd[ui.track].p.mod[m].src == MS_LFO2;
        printf("lfo1: shape %u rate %u sync %u, lfo rows %d\n", LFO_SHP(snd[ui.track].p.lfo[0].shape),
               snd[ui.track].p.lfo[0].rate, snd[ui.track].p.lfo[0].shape >> 7, n);
        *got = 0;
    } else if (!strcmp(what, "grain")) {   /* the grains' sample: 1..8 a user slot, 0 a kit's, -1 no grains */
        int j = lfo_grain(ui.track);
        *got = j < 0 ? -1 : snd[ui.track].p.node[j].rsv >= SMP_USER0 ? snd[ui.track].p.node[j].rsv - SMP_USER0 + 1 : 0;
    }
    else if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strcmp(what, "track"))
        *got = ui.track;
    else if (!strcmp(what, "role"))
        *got = proj.role[ui.track];
    else if (!strcmp(what, "nodes")) {
        int j, n = 0;
        for (j = 0; j < NNODE; j++)
            n += snd[ui.track].p.node[j].type != NT_OFF;
        *got = n;
    } else if (!strcmp(what, "seed"))
        *got = (int)(snd[ui.track].seed & 0x7FFFu);
    else if (!strcmp(what, "muts"))
        *got = snd[ui.track].muts;
    else if (!strcmp(what, "hist"))
        *got = hist_n[ui.track];
    else if (!strcmp(what, "banked"))
        *got = (int)(bank_used >> ui.bslot & 1u);
    else if (!strcmp(what, "bat"))
        *got = bat.pct;
    else if (!strcmp(what, "show")) {   /* prints the track's sound: its name and the samples it plays */
        int j;
        printf("show: track %d %-7s %-9s", ui.track + 1, ROLE_NAME[proj.role[ui.track]], snd[ui.track].p.name);
        for (j = 0; j < NNODE; j++)
            if (snd[ui.track].p.node[j].type >= NT_SAMP && snd[ui.track].p.node[j].type < NNT)
                printf(" %s(%s)", NODE_NAME[snd[ui.track].p.node[j].type],
                       node_smp(snd[ui.track].p.node[j].type) && smp_get(snd[ui.track].p.node[j].rsv)
                           ? smp_tab[snd[ui.track].p.node[j].rsv].name : "");
        printf("\n");
        *got = 0;
    } else if (!strcmp(what, "usmp")) {   /* user samples there */
        int q;
        *got = 0;
        for (q = 0; q < SMP_USER; q++)
            *got += smp_tab[SMP_USER0 + q].len != 0;
    } else if (!strcmp(what, "ulen0"))
        *got = (int)smp_tab[SMP_USER0].len;
    else if (!strcmp(what, "sect"))
        *got = sg.playing ? sg.sect : -1;
    else if (!strcmp(what, "scene"))
        *got = !sg.playing ? -1 : sg.held ? sg.held - 1 : song.sc[sg.sect % NSECT];
    else if (!strcmp(what, "captured"))
        *got = song.captured;
    else if (!strcmp(what, "evolved"))   /* EVOLVE changed a track since PLAY */
        *got = ev_count > 0u;
    else if (!strcmp(what, "awake0"))    /* track 1 not put to sleep */
        *got = !(masc_asleep & 1u);
    else if (!strcmp(what, "style"))
        *got = proj.style;
    else if (!strcmp(what, "inst"))     /* the track's INSTRUMENTS instrument + 1 (0: none) */
        *got = snd[ui.track].role == R_INSTR ? snd[ui.track].life.rsv : 0;
    else if (!strcmp(what, "nature"))   /* the track's NATURE kind + 1 (0: none) */
        *got = snd[ui.track].role == R_NATURE ? snd[ui.track].life.rsv : 0;
    else if (!strcmp(what, "granfrom")) /* the track a GRANULAR last took its grains from (-1: none yet) */
        *got = gran_from;
    else if (!strcmp(what, "mutcount")) /* MUTABLE's breedings so far */
        *got = (int)mut_count;
    else if (!strcmp(what, "nearrows")) /* the track's matrix rows that listen to NEAR */
    {
        int m;
        *got = 0;
        for (m = 0; m < NMOD; m++)
            *got += snd[ui.track].p.mod[m].src == MS_NEAR;
    }
    else if (!strcmp(what, "rolemade")) {   /* 1: the track's source is one of its newer group's own */
        const recipe_t *r = role_recipe(snd[ui.track].role);
        *got = r && snd[ui.track].made && r->src[snd[ui.track].made - 1] > 0;
    } else if (!strcmp(what, "scn")) {   /* the SuperCollider-manner boxes in the track's sound */
        int j;
        *got = 0;
        for (j = 0; j < NNODE; j++)
            *got += snd[ui.track].p.node[j].type >= NT_GENDY && snd[ui.track].p.node[j].type <= NT_LFNOISE;
    } else if (!strcmp(what, "pat"))     /* 1: the track's life is a pattern (Pbind's way) */
        *got = (snd[ui.track].life.flags & LF_PAT) != 0;
    else if (!strcmp(what, "stochsweep")) {   /* 300 STOCHASTIC sounds over the styles: those with no SC box, printed
                                               * with the patterns and the dearest; 0..100: the share with SC boxes */
        static sound_t sw;
        int r, j, with = 0, pats = 0, dear = 0, keep = g_style, kinds = 0;
        for (r = 0; r < 300; r++) {
            int n = 0;
            g_style = (uint8_t)(r % NSTYLE);
            gen_sound(&sw, R_STOCH, 0xABCD1u + (uint32_t)r * 2654435761u);
            for (j = 0; j < NNODE; j++)
                if (sw.p.node[j].type >= NT_GENDY && sw.p.node[j].type <= NT_LFNOISE) {
                    n++;
                    kinds |= 1 << (sw.p.node[j].type - NT_GENDY);
                }
            with += n > 0;
            pats += (sw.life.flags & LF_PAT) != 0;
            if (graph_cost(sw.p.node) > dear)
                dear = graph_cost(sw.p.node);
        }
        g_style = (uint8_t)keep;
        printf("stochsweep: %d of 300 with SC boxes, %d patterns, the dearest %d, boxes seen 0x%x\n", with, pats, dear,
               kinds);
        *got = with >= 240;              /* (four in five, at least) */
    } else if (!strcmp(what, "pdsweep") || !strcmp(what, "colorsweep")) {
        /* pdsweep: 400 sounds of the Pd groups over the styles (SC kept out): 1 when none has an SC box or a
         * pattern; colorsweep: 200 of NATURE and GRANULAR: 1 when about half have SC boxes in them */
        static sound_t sw;
        static const uint8_t PD[] = {R_BEAT, R_GLITCH, R_LEAD, R_DRONE, R_ACID, R_RAVE, R_KEYS, R_VOX, R_BREAKS,
                                     R_MELODY, R_DUNGEON, R_80S, R_90S, R_INSTR};
        int pd = what[0] == 'p', r, j, with = 0, pats = 0, keep = g_style, n = pd ? 400 : 200;
        for (r = 0; r < n; r++) {
            int role = pd ? PD[r % (int)sizeof PD] : (r & 1) ? R_NATURE : R_GRANULAR, sc = 0;
            g_style = (uint8_t)((r / 2) % NSTYLE);
            gen_sound(&sw, role, 0x5C0DEu + (uint32_t)r * 2654435761u);
            for (j = 0; j < NNODE; j++)
                sc += sw.p.node[j].type >= NT_GENDY && sw.p.node[j].type <= NT_LFNOISE;
            with += sc > 0;
            pats += (sw.life.flags & LF_PAT) != 0;
        }
        g_style = (uint8_t)keep;
        printf("%s: %d of %d with SC boxes, %d patterns\n", what, with, n, pats);
        *got = pd ? with == 0 && pats == 0 : with * 100 / n >= 35 && with * 100 / n <= 70;   /* (about half) */
    } else if (!strcmp(what, "scon"))    /* SC let into the track's group (HOME on MIX): 1 its sounds, 2 its FX, 3 both */
        *got = g_rcps.magic == RCP_MAGIC ? (g_rcps.r[proj.role[ui.track]].scon ? 1 : 0) |
                                           (g_rcps.r[proj.role[ui.track]].scfx ? 2 : 0) : 0;
    else if (!strcmp(what, "fxon"))      /* the FX page's channel's circuit: 1 on */
        *got = eng_fx[fx_ch()].on;
    else if (!strcmp(what, "fxcircs"))   /* how many circuits play */
        *got = fx_circuits_on();
    else if (!strcmp(what, "fxsc"))      /* 1: the track's FX circuit is of SC's kind */
        *got = fx_is_sc(eng_fx[ui.track].fam);
    else if (!strcmp(what, "fxsplit")) { /* 400 circuits of the usual kind (no tape or SC box in any) and 400 of SC's:
                                          * 1 when the usual have none and most of SC's do */
        static chfx_t f;
        int r, j, bad = 0, sc = 0;
        for (r = 0; r < 800; r++) {
            int odd = 0, k = r < 400;
            fx_roll(&f, r % NTRACK, r / 7 % NSTYLE, 0xF5EEDu + (uint32_t)r * 2654435761u, !k);
            for (j = 0; j < NNODE; j++)
                odd |= (f.node[j].type >= NT_REVERSE && f.node[j].type <= NT_MELT) ||
                       (f.node[j].type >= NT_GENDY && f.node[j].type <= NT_LFNOISE);
            if (k)
                bad += odd;
            else
                sc += odd;
        }
        printf("fxsplit: usual kind %d of 400 with tape or SC boxes; SC kind %d of 400\n", bad, sc);
        *got = bad == 0 && sc >= 240;
    }
    else if (!strncmp(what, "made", 4))  /* made0..3: the track's source + 1 (RS_*) */
        *got = snd[(what[4] - '0') & 3].made;
    else if (!strcmp(what, "dj"))        /* tracks on deck B */
        *got = dj.on ? dj_on_b() : -1;
    else if (!strcmp(what, "djb"))       /* deck B loaded */
        *got = dj.has_b;
    else if (!strcmp(what, "scratch"))
        *got = bus_scratch_on();
    else if (!strcmp(what, "intro"))
        *got = intro_until != 0u;
    else if (!strcmp(what, "songon"))
        *got = song.on != 0;
    else if (!strcmp(what, "songn"))
        *got = song.n;
    else if (!strcmp(what, "songbars"))
        *got = (int)form_bars();
    else if (!strcmp(what, "gain0"))
        *got = (int)(song_gain[0] * 100.0f + 0.5f);
    else if (!strcmp(what, "gain3"))
        *got = (int)(song_gain[3] * 100.0f + 0.5f);
    else if (!strcmp(what, "running"))
        *got = running;
    else if (!strcmp(what, "hits"))
        *got = (int)eng_hits(atoi(what + 4) % NTRACK);
    else if (!strncmp(what, "hits", 4))
        *got = (int)eng_hits(atoi(what + 4) % NTRACK);
    else if (!strcmp(what, "focus"))
        *got = evo.focus;
    else if (!strcmp(what, "gen"))
        *got = evo.gen;
    else if (!strcmp(what, "spread"))
        *got = evo.spread;
    else if (!strcmp(what, "differs")) {   /* the child heard is not its parent */
        int j, d = 0;
        for (j = 0; j < NNODE; j++)
            d |= __builtin_memcmp(&snd[ui.track].p.node[j], &evo.parent.p.node[j], sizeof(node_t)) != 0;
        d |= __builtin_memcmp(snd[ui.track].bend, evo.parent.bend, sizeof evo.parent.bend) != 0;
        d |= __builtin_memcmp(snd[ui.track].p.slot, evo.parent.p.slot, sizeof evo.parent.p.slot) != 0;
        d |= __builtin_memcmp(&snd[ui.track].life, &evo.parent.life, sizeof evo.parent.life) != 0;
        *got = d;
    } else if (!strcmp(what, "bslot"))
        *got = ui.bslot;
    else if (!strcmp(what, "boots"))
        *got = (int)proj.boots;
    else if (!strcmp(what, "voices"))
        *got = eng_active();
    else if (!strcmp(what, "paula"))
        *got = eng_global.paula != 0;
    else if (!strcmp(what, "octave"))
        *got = ui.octave;
    else if (!strcmp(what, "test"))
        *got = ui.test != 0;
    else if (!strncmp(what, "meter", 5))
        *got = (int)eng_meter(atoi(what + 5) % NTRACK);
    else if (!strncmp(what, "k", 1) && what[1] >= '1' && what[1] <= '4') {
        if (ui.page == PG_CIRCUIT)
            *got = snd[ui.track].knob[what[1] - '1'];
        else {
            kref_t r = knob_ref(what[1] - '1');
            *got = r.v ? *r.v : -1;
        }
    } else
        return 0;
    return 1;
}
#endif
