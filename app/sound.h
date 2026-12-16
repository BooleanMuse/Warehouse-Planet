/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: a sound as the generator (gen.h) invents it and the bank, the song bank and the companion keep it: the
 * circuit, its knobs' bend points, its role, its life; the song's modes; the dice's recipes. Plain types, shared with
 * the Warehouser Companion app (companion/, C++), so they stay C and C++ alike. */
#pragma once
#include <stdint.h>
#include "dsp/patch.h"
#ifdef __cplusplus
#define _Static_assert static_assert
#endif

/* RAVE, KEYS, VOX and BREAKS: groups of their own, built in the manner of an older one (role_base: RAVE and KEYS as
 * a LEAD, VOX as a GLITCH, BREAKS as a BEAT) from their own sources (gen.h role_recipe) */
/* EXPERIMENTAL: a Pd circuit whose every key plays its own variant of it (dsp/engine.c vx_make: other values, other
 * objects, other cables, the same each time that key is played); patch_t.rsv is the variants' seed (0: one sound) */
/* MELODY: a singable sound and a melody that sounds right in the song's key (gen.h melody_life: a hook, a phrase that
 * asks and answers, or an arpeggio of the chord of the moment); built in a LEAD's manner. Last, so a kept project's
 * roles keep their numbers */
/* INSTRUMENTS: guitars, a bass, sax, flute, clarinet, trumpet, violin, cello, piano, marimba, harp, organ, each its
 * own circuit and a melody in the key (gen.h role_instr). NATURE: animals, water, wind and big beasts, each its own circuit (gen.h role_nature); GRANULAR: a cloud of grains
 * of a neighbour track's sound, rendered on each roll (app.c gran_roll); MUTABLE: hears its neighbours (the matrix's
 * NEAR) and every 8 bars breeds with one of them (gen.h gen_cross); DUNGEON, 80S, 90S: their eras' sounds and figures */
enum { R_BEAT, R_GLITCH, R_LEAD, R_DRONE, R_ACID, R_RAVE, R_KEYS, R_VOX, R_BREAKS, R_EXPER, R_MELODY,
       R_NATURE, R_GRANULAR, R_MUTABLE, R_DUNGEON, R_80S, R_90S, R_INSTR,
       R_STOCH,                          /* STOCHASTIC: SuperCollider's manner: gendy~, maps~, ringz~, blip~, formant~,
                                          * and a life that is a pattern (Pbind's way: gen.h pat_life) */
       NROLE };
static const char *const ROLE_NAME[NROLE] = {"BEAT", "GLITCH", "LEAD", "DRONE", "ACID", "RAVE", "KEYS", "VOX", "BREAKS", "EXPERIMENTAL", "MELODY",
                                            "NATURE", "GRANULAR", "MUTABLE", "DUNGEON", "80S", "90S", "INSTRUMENTS",
                                            "STOCHASTIC"};

/* a bend point: a byte of the circuit, moved by a knob */
#define NBEND 3
typedef struct { uint8_t tgt, curve; int8_t depth; } bend_t;
#define BT_SLOT0 (NNODE * 3)             /* below: node j inlet k = j*3+k; from here: slot s knob k = s*4+k */
#define BT_N (BT_SLOT0 + NSLOT * NKNOB)
#define BT_ENV2D BT_N                    /* one more: the filter envelope's decay (ACID's DECAY knob) */
enum { BC_LIN, BC_FOLD, BC_STEP, BC_SQ, NBC };

/* its life: how it plays by itself (PLAY): steps of a division of the beat, each with a note from the root */
#define LIFE_MAX 16
typedef struct {
    uint16_t trig, acc;                  /* the steps that fire; the louder ones */
    int8_t note[LIFE_MAX];               /* semitones from the root */
    uint8_t steps;                       /* 3..16: odd lengths drift against the others */
    uint8_t div;                         /* a step: 1 a 16th, 2 an 8th, 4 a beat, 16 a bar */
    uint8_t len;                         /* how long a note holds, in 16ths of a step (up to 64: four steps) */
    uint8_t ratchet;                     /* the chance a step stutters (0..127) */
    uint8_t prob;                        /* how sure a step is (0..127) */
    uint8_t root;                        /* the MIDI note it plays around */
    uint8_t flags, rsv;                  /* LF_TONAL: note[] are degrees of the song's mode, not semitones */
    uint16_t slide, up;                  /* a step that glides into the next (held over, legato); an octave up */
} life_t;
#define LF_TONAL 1u
#define LF_PAT 2u                        /* a pattern (gen.h pat_life): each time round its random part is drawn anew
                                          * (pat_pass); flags bits 2..4 how (PV_*), 5..7 how much */

/* the song's modes (HARMONY): a degree is a step of the mode; past its end, an octave up */
#define NMODE 8
static const uint8_t MODE_LEN[NMODE] = {5, 5, 7, 7, 7, 7, 6, 5};
static const int8_t MODES[NMODE][7] = {{0, 3, 5, 7, 10}, {0, 2, 4, 7, 9}, {0, 2, 3, 5, 7, 9, 10},
                                       {0, 2, 3, 5, 7, 8, 10}, {0, 2, 4, 6, 7, 9, 11}, {0, 1, 3, 5, 7, 8, 10},
                                       {0, 2, 4, 6, 8, 10}, {0, 2, 3, 7, 8}};
static int deg_semi(int mode, int deg)
{
    int n = MODE_LEN[mode % NMODE], o = deg >= 0 ? deg / n : -((-deg + n - 1) / n);
    return 12 * o + MODES[mode % NMODE][deg - o * n];
}
/* slow progressions, in degrees: each chord a few bars */
#define NPROG 6
static const int8_t PROGS[NPROG][4] = {{0, 5, 3, 4}, {0, -2, -3, -1}, {0, 2, 5, 4}, {0, 4, 5, 3}, {0, 0, 3, 3},
                                       {0, 6, 5, 4}};

typedef struct {
    patch_t p;                           /* the circuit as invented (the knobs bend a copy: eng_patch) */
    bend_t bend[NKNOB][NBEND];
    uint8_t knob[NKNOB];
    uint8_t role, muts, made, rsv;       /* made: the recipe's source + 1 (RS_*), its life follows it; 0 none */
    uint32_t seed;
    life_t life;
} sound_t;

/* ----------------------------------------------------------------- recipes --- */
/* A RECIPE: a computer's say in the dice (the companion app's RECIPES page), one a role. Which source a circuit
 * starts from and which FX it ends in (weights; all 0: as the role is built), how likely each extra is (64: as
 * built), how busy its life is and how far its notes wander. Off (on 0): the role exactly as built. Kept in a file
 * of the data area (app.c rcp_load), written by the companion (recipes.rcp). */
enum { RS_SAMPLE, RS_SLICE, RS_GRAIN, RS_DROP, RS_MODAL, RS_PLUCK, RS_VOICE, RS_WTBL, RS_FM, RS_SAW, RS_SQUARE,
       RS_STRING, RS_CHAOS, RS_NOISE,
       RS_HOOVER, RS_REESE, RS_STAB, RS_PIANO, RS_VOX, RS_BREAK,
       RS_TABLE, RS_EARS, RS_MATH,          /* Pd's own: a sample as a wave, a circuit that listens, the maths */
       RS_BLOW,                             /* a reed on a bore (blow~): clarinets, flutes */
       NRS };
typedef struct {
    uint8_t on, sc, scon, scfx;          /* sc: SuperCollider's manner (gen.h b_sc), weighed with the sources (0..15);
                                          * scon: SC's sounds let into a Pd group, scfx: SC's FX (fxgen.h FX_SC) let
                                          * into it (HOME on MIX), whether or not the recipe is on */
    uint8_t src[NRS], rsv1[24 - NRS];    /* 0..15 each */
    uint8_t fx[NFX], rsv2[12 - NFX];     /* 0..15 each; FX_OFF: dry */
    uint8_t dirt, filt, fb, chop, layer; /* the chance of a shaper, a filter, a cable back, ratchets, a second layer */
    uint8_t busy, wander;                /* its life: steps that fire (64 as built), how far notes move (64 as built) */
    uint8_t rsv3;
} recipe_t;
#define RCP_MAGIC 0x38435257u            /* "WRC8": nineteen roles (rcp_upgrade takes a "WRC7" file of eighteen) */
#define RCP_MAGIC7 0x37435257u
#define RCP_SIZE7 (8u + 18u * 48u)

/* STYLES: the dice leaning one way (gen.h style_rc: a recipe a role, and the lives that go with them). EXPERIMENTAL
 * is the dice as built, leaning nowhere. */
enum { ST_EXPERIMENTAL, ST_TECHNO, ST_RAVE, ST_HAPPY, ST_JUNGLE, ST_ORGANIC, ST_AMBIENT, NSTYLE };
static const char *const STYLE_NAME[NSTYLE] = {"EXPERIMENTAL", "TECHNO", "RAVE", "HAPPY", "JUNGLE", "ORGANIC", "AMBIENT"};
static const uint8_t STYLE_BPM[NSTYLE] = {0, 132, 140, 168, 172, 100, 84};   /* 0: the tempo as it is */
typedef struct {
    uint32_t magic, size;
    recipe_t r[NROLE];
} recipes_t;
_Static_assert(sizeof(recipe_t) == 48, "a recipe is 48 bytes");
/* the groups made in SuperCollider's manner (gen.h b_sc, sc_color; the patterns): the others are Pure Data's own and
 * let SC in only when asked (recipe_t.scon) */
static inline int role_sc_own(int r)
{
    return r == R_EXPER || r == R_MUTABLE || r == R_GRANULAR || r == R_STOCH || r == R_NATURE;
}
/* recipes read whole (n bytes into r): an eighteen-role file grown to nineteen (STOCHASTIC's off); 1 when good */
static inline int rcp_upgrade(recipes_t *r, uint32_t n)
{
    if (n == RCP_SIZE7 && r->magic == RCP_MAGIC7) {
        unsigned k;
        uint8_t *b = (uint8_t *)&r->r[18];
        for (k = 0; k < sizeof(recipe_t) * (NROLE - 18); k++)
            b[k] = 0;
        r->magic = RCP_MAGIC;
        r->size = sizeof *r;
        return 1;
    }
    return n == sizeof *r && r->magic == RCP_MAGIC && r->size == sizeof *r;
}
