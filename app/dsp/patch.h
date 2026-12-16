/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the sound data shared by the engine (dsp/engine.c) and the UI (app.c).
 * Every knob is a byte 0..127 (64 = centre for bipolar ones), so a patch is small, saves whole and maps to MIDI CC. */
#pragma once
#ifdef PLAT_HOST                          /* the simulator's profile clock: x86 cycles, elsewhere (the browser, arm) ns */
#if defined(__x86_64__) || defined(__i386__)
#define ENG_CYC() ((double)__builtin_ia32_rdtsc())
#else
#include <time.h>
static inline double eng_cyc_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
#define ENG_CYC() eng_cyc_ns()
#endif
#endif
#include <stdint.h>

#define NTRACK 4
#define NKNOB 4

/* the chain: six slots, each a type and four knobs (K1..K4) */
enum { SL_OSCA, SL_OSCB, SL_SHAPE, SL_FILT, SL_AMP, SL_FX, NSLOT };

enum { OA_VA, OA_FM, OA_FOLD, OA_NOISE, OA_CHAOS, OA_PATCH, OA_OFF, NOA };
enum { OB_OFF, OB_SUB, OB_MIX, OB_RING, OB_PM, OB_SYNC, OB_NOISE, NOB };
enum { SH_OFF, SH_DRIVE, SH_FOLD, SH_CRUSH, SH_RECT, SH_WRAP, NSH };
enum { FI_OFF, FI_LP, FI_BP, FI_HP, FI_NOTCH, FI_FORMANT, FI_COMB, FI_ACID, NFI };   /* ACID: a 4-pole ladder, driven */
enum { AM_ADSR, AM_PERC, NAM };
enum { FX_OFF, FX_ECHO, FX_COMB, FX_DECIM, FX_STUTTER, FX_RING, FX_CODEC, FX_CHORUS, FX_PHASER, NFX };

enum { LS_SINE, LS_TRI, LS_SAW, LS_SQUARE, LS_SH, LS_DRUNK, NLS };
/* an LFO on the tempo (the LFO page): lfo_t.shape's top bit; its RATE then picks a length of the beat, LFO_DIV_BEATS
 * (beats a cycle), instead of a frequency. A sound kept before this has the bit clear: free, as it was */
#define LFO_SYNC 0x80u
#define LFO_SHP(s) ((s) & 0x7Fu)    /* the shape without the tempo bit */
#define NLDIV 9
static const float LFO_DIV_BEATS[NLDIV] = {0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f, 8.0f, 16.0f};
static inline int lfo_div(uint8_t rate) { return (int)((uint32_t)rate * NLDIV / 128u); }
/* NEAR: the tracks beside this one (the one before, the one after), as loud as the louder of them is now (0..1):
 * MUTABLE's ears */
enum { MS_OFF, MS_ENV1, MS_ENV2, MS_LFO1, MS_LFO2, MS_VEL, MS_KEY, MS_PRESS, MS_RAND, MS_NEAR, NMS };

/* modulation destinations: off, pitch, level, pan, then every slot knob (slot * 4 + knob) */
enum { MD_OFF, MD_PITCH, MD_LEVEL, MD_PAN, MD_SLOT0 };
#define NMD (MD_SLOT0 + NSLOT * NKNOB)
#define NMOD 8

typedef struct { uint8_t type, k[NKNOB]; } slot_t;
typedef struct { uint8_t a, d, s, r; } env_t;
typedef struct { uint8_t shape, rate, fade, retrig; } lfo_t;
typedef struct { uint8_t src, dest; int8_t amt; uint8_t rsv; } mod_t;

/* ------------------------------------------------------------------ PATCH --- */
/* OSC A's PATCH: a little Pure Data inside each voice. Up to 24 nodes, run in order a block (32 frames) at a time;
 * each has three inlets, and an inlet is either a number (its knob, `val`) or a signal (`src`: another node, the
 * note, the gate, a macro...) scaled by its knob. A node may read a later one (or itself): that is a feedback loop,
 * one block late, as in Pd. The voice hears the OUT nodes (or, with none, the last node). */
#define NNODE 24
typedef struct { uint8_t type, src[3], val[3], rsv; } node_t;
enum { NT_OFF, NT_SINE, NT_SAW, NT_PULSE, NT_PHASOR, NT_NOISE, NT_DUST, NT_SH, NT_LOGIS, NT_LORENZ, NT_BYTE,
       NT_ADD, NT_MUL, NT_MIX, NT_TANH, NT_FOLD, NT_WRAP, NT_CRUSH, NT_RECT, NT_LOP, NT_HIP, NT_BP, NT_VCF,
       NT_DELAY, NT_ENV, NT_DECAY, NT_SLEW, NT_PITCH, NT_OUT,
       NT_SAMP, NT_SLICE, NT_GRAIN,         /* the samples (dsp/smp.h): node_t.rsv says which */
       NT_MODAL, NT_PLUCK, NT_VOWEL, NT_WTBL, NT_COMP, NT_COUNT,
       NT_SUPER, NT_ORGAN, NT_PIANO, NT_VOX, NT_BREAK,   /* the rave's: a hoover, a stab, a piano, a voice, a break */
       /* Pd vanilla's own (phase 8): signal maths, filters, the control objects run at signal rate */
       NT_SUB, NT_DIV, NT_MIN, NT_MAX, NT_CLIP, NT_POW, NT_EXP, NT_LOG, NT_SQRT, NT_COS, NT_SIG, NT_DBTORMS, NT_MODW,
       NT_SAMPH, NT_RPOLE, NT_RZERO, NT_BIQUAD, NT_BOB, NT_SLOP, NT_CPOLE, NT_ALLPASS, NT_VD, NT_LINE, NT_VLINE,
       NT_THRESH, NT_ENVF, NT_BONK, NT_METRO, NT_RANDOM, NT_DRUNK, NT_TDEL, NT_SPIGOT, NT_TABREAD, NT_TABOSC,
       NT_LRSHIFT, NT_SIGMUND, NT_FEXPR, NT_FTOM, NT_SEL, NT_MOSES,
       /* phase 2: a formant oscillator, a frequency shifter, a blown tube, a pitch shifter, a chaos */
       NT_PAF, NT_FSHIFT, NT_BLOW, NT_PSHIFT, NT_HENON,
       /* phase 10, the FX circuits' tape boxes (they need a circuit's tape: in a voice they pass their input) */
       NT_REVERSE, NT_SHATTER, NT_GLITCH, NT_MELT,
       /* phase 11, in SuperCollider's manner (our own code from the ideas): stochastic synthesis, chaotic maps, a
        * ringing resonator, band-limited pulses, a formant grain, smooth random */
       NT_GENDY, NT_MAPS, NT_RINGZ, NT_BLIP, NT_FORMANT, NT_LFNOISE,
       NNT };
/* what an inlet's knob means: a frequency, 0.5 Hz .. 20 kHz (a ratio when connected), a bipolar number (a gain when connected), a
 * 0..1 amount, a signal in (its gain), a time, a time that takes a frequency when connected (a tuned delay) */
enum { IK_NONE, IK_HZ, IK_LIN, IK_UNI, IK_IN, IK_MS, IK_PER };
static const uint8_t NODE_KIND[NNT][3] = {
    {0, 0, 0},                           /* OFF */
    {IK_HZ, IK_IN, IK_UNI},              /* SINE   freq, phase mod, feedback */
    {IK_HZ, IK_UNI, 0},                  /* SAW    freq, saw..triangle */
    {IK_HZ, IK_UNI, 0},                  /* PULSE  freq, width */
    {IK_HZ, 0, 0},                       /* PHASOR freq: a 0..1 ramp */
    {IK_UNI, 0, 0},                      /* NOISE  colour */
    {IK_HZ, 0, 0},                       /* DUST   clicks a second */
    {IK_IN, IK_HZ, 0},                   /* S&H    in, clock */
    {IK_HZ, IK_UNI, 0},                  /* LOGIS  clock, chaos: the logistic map */
    {IK_UNI, IK_UNI, IK_UNI},            /* LORENZ speed, rho, which axis */
    {IK_HZ, IK_UNI, IK_UNI},             /* BYTE   clock, formula, twist: bytebeat */
    {IK_IN, IK_LIN, 0},                  /* ADD    a, b */
    {IK_IN, IK_LIN, 0},                  /* MUL    a, b */
    {IK_IN, IK_IN, IK_UNI},              /* MIX    a, b, a..b */
    {IK_IN, IK_UNI, 0},                  /* TANH   in, drive */
    {IK_IN, IK_UNI, IK_LIN},             /* FOLD   in, gain, bias */
    {IK_IN, IK_UNI, IK_LIN},             /* WRAP   in, gain, bias */
    {IK_IN, IK_UNI, IK_HZ},              /* CRUSH  in, bits, rate */
    {IK_IN, 0, 0},                       /* RECT   in: |in| */
    {IK_IN, IK_HZ, 0},                   /* LOP    in, cutoff */
    {IK_IN, IK_HZ, 0},                   /* HIP    in, cutoff */
    {IK_IN, IK_HZ, IK_UNI},              /* BP     in, freq, Q */
    {IK_IN, IK_HZ, IK_UNI},              /* VCF    in, cutoff, reso: a resonant low pass */
    {IK_IN, IK_PER, IK_LIN},             /* DELAY  in, time (a pitch when connected), feedback */
    {IK_MS, IK_MS, IK_UNI},              /* ENV    attack, decay, sustain: on the gate */
    {IK_IN, IK_MS, 0},                   /* DECAY  trigger, time: 1 falling to 0 at each rise */
    {IK_IN, IK_MS, IK_MS},               /* SLEW   in, rise, fall */
    {IK_IN, IK_HZ, IK_UNI},              /* PITCH  in, centre, octaves: centre x 2^(in x octaves), Pd's mtof~ */
    {IK_IN, IK_IN, IK_UNI},              /* OUT    a, b, level */
    {IK_HZ, IK_IN, IK_UNI},              /* SAMPLE pitch (the note: its root), trigger, start */
    {IK_HZ, IK_IN, IK_UNI},              /* SLICE  pitch, clock (a slice each rise), chaos (jumps, backwards) */
    {IK_HZ, IK_UNI, IK_UNI},             /* GRAIN  pitch, position, density: a cloud of grains */
    {IK_IN, IK_HZ, IK_UNI},              /* MODAL  strike, freq, material: four modes ring (bar, plate, bell, glass..) */
    {IK_HZ, IK_IN, IK_UNI},              /* PLUCK  freq, trigger, bright: a plucked string (a DELAY line) */
    {IK_IN, IK_UNI, IK_LIN},             /* VOWEL  in, vowel (A E I O U), shift: three formants */
    {IK_HZ, IK_UNI, IK_UNI},             /* WTBL   freq, morph (8 waves), warp */
    {IK_IN, IK_LIN, 0},                  /* COMP   a, b: 1 while a > b */
    {IK_IN, IK_UNI, IK_IN},              /* COUNT  clock, steps (2..16), reset: 0..1 in steps */
    {IK_HZ, IK_UNI, IK_UNI},             /* SUPER  freq, detune, shape: five saws (a reese) .. pulse-saws whose width
                                          *        wobbles, an octave under them (a hoover) */
    {IK_HZ, IK_UNI, IK_UNI},             /* ORGAN  freq, chord (8), drawbars (8 registrations): a rave stab */
    {IK_HZ, IK_IN, IK_UNI},              /* PIANO  freq, trigger, chord (8): struck partials dying, the high ones first */
    {IK_HZ, IK_IN, IK_UNI},              /* VOX    pitch, trigger, word (8): a voice says a syllable on each rise */
    {IK_UNI, IK_IN, IK_UNI},             /* BREAK  rate, trigger, chop: a break in 16; the note picks the slice, CHOP
                                          *        repeats, jumps and reverses */
    {IK_IN, IK_LIN, 0},                  /* -~      a, b */
    {IK_IN, IK_LIN, 0},                  /* /~      a, b (0 over nothing) */
    {IK_IN, IK_LIN, 0},                  /* min~    a, b */
    {IK_IN, IK_LIN, 0},                  /* max~    a, b */
    {IK_IN, IK_LIN, IK_LIN},             /* clip~   in, low, high */
    {IK_IN, IK_UNI, 0},                  /* pow~    in, power (1/4 .. 4), the sign kept */
    {IK_IN, IK_UNI, 0},                  /* exp~    in, how steep */
    {IK_IN, IK_UNI, 0},                  /* log~    in, how flat */
    {IK_IN, 0, 0},                       /* sqrt~   in, the sign kept */
    {IK_IN, IK_UNI, 0},                  /* cos~    in (turns), gain */
    {IK_LIN, 0, 0},                      /* sig~    a number as a signal */
    {IK_IN, IK_UNI, 0},                  /* dbtorms~ in (0..1 = -range dB .. 0 dB), range */
    {IK_IN, IK_UNI, 0},                  /* wrap~ .. %: in, modulus */
    {IK_IN, IK_IN, 0},                   /* samphold~ in, control: holds when the control falls (a phasor's wrap) */
    {IK_IN, IK_LIN, 0},                  /* rpole~  in, coefficient: one pole */
    {IK_IN, IK_LIN, 0},                  /* rzero~  in, coefficient: one zero */
    {IK_IN, IK_HZ, IK_UNI},              /* biquad~ in, freq, Q; node_t.rsv the kind: LP HP BP NOTCH PEAK ALLPASS */
    {IK_IN, IK_HZ, IK_UNI},              /* bob~    in, cutoff, reso: a 4-pole ladder that sings */
    {IK_IN, IK_HZ, IK_UNI},              /* slop~   in, cutoff, how fast it may move: a slew-limited low pass */
    {IK_IN, IK_HZ, IK_UNI},              /* cpole~  in, freq, ring: a complex pole, a resonator */
    {IK_IN, IK_HZ, IK_LIN},              /* rzero_rev~+rpole~ in, freq, feedback: four allpasses (a phaser) */
    {IK_IN, IK_MS, IK_LIN},              /* vd~     in, time (moved by a signal, read between samples), feedback */
    {IK_IN, IK_MS, 0},                   /* line~   target, time: a straight ramp to each new target */
    {IK_IN, IK_MS, IK_UNI},              /* vline~  trigger, time, fall: up and down in straight lines */
    {IK_IN, IK_LIN, IK_UNI},             /* threshold~ in, level, gap: 1 above the level, 0 below it less the gap */
    {IK_IN, IK_MS, 0},                   /* env~    in, time: its RMS level */
    {IK_IN, IK_UNI, IK_MS},              /* bonk~   in, sense, wait: a pulse on each attack */
    {IK_HZ, IK_UNI, 0},                  /* metro   rate, width: a gate */
    {IK_IN, IK_UNI, 0},                  /* random  trigger, steps: a new number at each rise */
    {IK_IN, IK_UNI, 0},                  /* drunk   trigger, stride: a random walk */
    {IK_IN, IK_MS, 0},                   /* delay   trigger, time: the rise again, later */
    {IK_IN, IK_IN, 0},                   /* spigot  in, control: open while the control is up */
    {IK_IN, IK_UNI, 0},                  /* tabread4~ index (0..1), span: a sample read by a signal; rsv: which */
    {IK_HZ, IK_UNI, 0},                  /* tabosc4~ freq, where: a piece of a sample as a wavetable; rsv: which */
    {IK_IN, IK_UNI, IK_LIN},             /* lrshift~ in, shift (1..8), mix: in with itself a few samples late */
    {IK_IN, IK_UNI, 0},                  /* sigmund~ in, smooth: the pitch it hears, in Hz */
    {IK_IN, IK_LIN, IK_LIN},             /* fexpr~  x, a, b; rsv: which of 8 formulas of x and its last outputs */
    {IK_IN, 0, 0},                       /* ftom~   Hz in, octaves from middle C out */
    {IK_IN, IK_LIN, IK_UNI},             /* select  in, value, width: 1 while in is near the value */
    {IK_IN, IK_LIN, 0},                  /* moses   in, split: in below the split, 0 above */
    {IK_HZ, IK_HZ, IK_UNI},              /* paf~    freq, centre (a ratio of the note when connected), bandwidth:
                                          *         Puckette's phase-aligned formant, a vowel's peak on any note */
    {IK_IN, IK_HZ, IK_LIN},              /* freqshift~ in, shift (Hz), down..up: hilbert~ and a complex sine; every
                                          *         partial moved the same Hz (metal, a barber pole when slow) */
    {IK_HZ, IK_IN, IK_UNI},              /* blow~   freq, breath (an envelope), tone: a reed on a bore (a waveguide):
                                          *         clarinets, flutes, a bottle */
    {IK_IN, IK_LIN, IK_MS},              /* pitchshift~ in, shift (-12..12 semitones), window: Pd's two taps in a
                                          *         sliding delay, crossfaded */
    {IK_HZ, IK_UNI, IK_UNI},             /* henon~  clock, a, b: the Henon map, stepped at the clock */
    {IK_IN, IK_UNI, IK_UNI},             /* reverse~ in, length, chance: chunks just gone by, played backwards at random */
    {IK_IN, IK_UNI, IK_HZ},              /* shatter~ in, range (0..24 semitones), rate: a pitch that jumps and glides */
    {IK_IN, IK_UNI, IK_UNI},             /* glitch~ in, chance, size: rolls that speed up, freezes, tape stops */
    {IK_IN, IK_UNI, IK_UNI},             /* melt~   in, wow, loss: a melting tape (wow, flutter, dropouts, lost bits) */
    {IK_HZ, IK_UNI, IK_UNI},             /* gendy~  freq, amp walk, time walk: six breakpoints of a wave each take a
                                          *         random step every time round (dynamic stochastic synthesis) */
    {IK_HZ, IK_UNI, IK_UNI},             /* maps~   clock, a, b: a chaotic map stepped at the clock (kind: latoocarfian,
                                          *         standard, gingerbread, cusp, crackle) */
    {IK_IN, IK_HZ, IK_MS},               /* ringz~  in, freq, decay: one resonance that rings as long as asked */
    {IK_HZ, IK_UNI, 0},                  /* blip~   freq, harmonics: a band-limited pulse, up to 64 equal harmonics */
    {IK_HZ, IK_HZ, IK_HZ},               /* formant~ freq, formant, width: a sine grain at the formant each period */
    {IK_HZ, IK_UNI, 0},                  /* lfnoise~ freq, depth: random values at freq, held, joined by lines or curves
                                          *         (kind) */
};

/* what each node costs a sample, measured on the host (tests: expect nodecosts; PIANO, ORGAN and SUPER with four
 * notes or saws): the dice keep a sound within a budget (gen.h g_cost), the EXPERIMENTAL keys swap no box for a
 * dearer one (engine.c vx_make), the voices go to the two cores by it */
static const uint8_t NODE_COST[NNT] = {
    0, 16, 11, 12, 9, 4, 6, 3, 3, 8, 3, 2, 2, 3, 3, 7, 6, 4, 2, 6, 6, 9, 9, 12, 4, 3, 7, 8, 4, 7, 9, 14, 14, 12,
    15, 8, 3, 5, 30, 28, 65, 25, 7, 2, 4, 3, 3, 4, 24, 6, 11, 8, 6, 1, 8, 4, 2, 3, 2, 6, 32, 7, 6, 20, 10, 2, 3,
    3, 8, 5, 9, 3, 2, 4, 4, 8, 10, 2, 5, 6, 7, 2, 3, 25, 20, 17, 28, 3,
    11, 21, 14, 30,
    5, 4, 6, 10, 8, 3
};
/* a graph's cost a sample, as NODE_COST counts it (and 2 a box for reading its inlets) */
static inline int graph_cost(const node_t *g)
{
    int j, c = 0;
    for (j = 0; j < NNODE; j++)
        if (g[j].type && g[j].type < NNT)
            c += NODE_COST[g[j].type] + 2;
    return c;
}
/* the nodes whose node_t.rsv names a sample (dsp/smp.h), and those whose rsv picks a kind */
static inline int node_smp(int t)
{
    return (t >= NT_SAMP && t <= NT_GRAIN) || t == NT_BREAK || t == NT_TABREAD || t == NT_TABOSC;
}
#define NBIQ 6
#define NFEXPR 8
#define NMAPS 5
#define NLFN 3
static inline int node_kinds(int t)
{
    return t == NT_BIQUAD ? NBIQ : t == NT_FEXPR ? NFEXPR : t == NT_MAPS ? NMAPS : t == NT_LFNOISE ? NLFN : 0;
}
/* the tape boxes: they record into a circuit's tape (an FX circuit's; nodes_run's nctl_t.tape) */
static inline int node_tape(int t) { return t >= NT_REVERSE && t <= NT_MELT; }
/* where an inlet reads from: 0 its knob alone, a node, or the voice's own signals */
#define SRC_NODE0 1
enum { SRC_NOTE = SRC_NODE0 + NNODE, SRC_GATE, SRC_VEL, SRC_PRESS, SRC_RAND, SRC_M1, SRC_M2, SRC_M3, SRC_M4,
       SRC_LFO1, SRC_LFO2, SRC_ENV1, SRC_ENV2,
       SRC_IN,                           /* an FX circuit's input, sample by sample: Pd's inlet~ (a voice: silence) */
       NSRC };

typedef struct {
    char name[12];
    slot_t slot[NSLOT];
    env_t env2;
    lfo_t lfo[2];
    mod_t mod[NMOD];
    uint8_t level, pan, mono, glide;
    uint8_t lock[3], rsv;                /* the nodes held by hand (ENV page): a bit a node, the dice leave them;
                                          * rsv: EXPERIMENTAL's seed of a variant a key (0: every key the same sound) */
    node_t node[NNODE];
} patch_t;
static inline int node_locked(const patch_t *p, int j) { return p->lock[j >> 3] >> (j & 7) & 1; }

typedef struct {
    uint8_t paula, rate, led, stereo;    /* PAULA: on, sample rate, LED filter, Amiga hard panning */
    uint8_t drive, a500, tempo, rsv0;    /* master drive; the A500's fixed output filter; 60 + tempo BPM */
    /* the SPACE bus (dsp/bus.c) */
    uint8_t send_echo[NTRACK], send_space[NTRACK];
    uint8_t echo_div, echo_fb, echo_tone, echo_wow;   /* time (a division of the beat), feedback, colour, tape */
    uint8_t sp_size, sp_decay, sp_tone, sp_freeze;    /* the cloud: size, decay, brightness, held */
    uint8_t duck, ret, rsv[2];           /* the bus under track 1's hits; its level */
} global_t;
#define NECHO_DIV 8

/* ------------------------------------------------------------ FX circuits --- */
/* A channel's effect: a circuit like a sound's PATCH that hears the channel (SRC_IN) and gives back what its
 * OUT nodes say (docs/FX_CIRCUITS.md). Five: the four tracks (an insert before the level), then the MASTER. */
#define NCHFX (NTRACK + 1)
#define FX_MASTER NTRACK
typedef struct {
    char name[12];
    node_t node[NNODE];
    uint8_t k[NKNOB];                    /* the FX page's four knobs: r k1 .. r k4 */
    uint8_t fam, muts, on, rsv;          /* the family the dice built it from (FXF_*), mutations since, heard */
    uint32_t seed;
} chfx_t;
