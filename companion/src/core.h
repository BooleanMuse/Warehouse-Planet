/* SPDX-License-Identifier: MPL-2.0
 * Warehouser Companion: the FM-1's own sound, on the computer or the phone. The firmware's DSP (app/dsp: engine,
 * nodes, bus, samples) and its generator (app/gen.h: dice, mutations, recipes) built as they are, so a sound
 * heard here is the sound the FM-1 makes. A small life player plays the tracks' patterns (PLAY). */
#pragma once
#include <stdint.h>
#include "sound.h"

#ifdef __cplusplus
extern "C" {
#endif

void core_init(void);
/* the generator (the UI's thread): no lock needed, it has its own state */
void core_dice(sound_t *s, int role, uint32_t seed);
void core_mutate(sound_t *s, int amount, uint32_t seed);
uint32_t eng_vx_sig(const patch_t *p, int note);   /* EXPERIMENTAL: a key's variant, summed (dsp/engine.c) */
int core_level(sound_t *s);                        /* its level set as the dice would: 0 ok, -1 silent or exploding */
void core_recipes(const recipes_t *r);             /* 0: none (the roles as built) */
void core_style(int style);                        /* ST_*: where the dice lean (EXPERIMENTAL: nowhere) */
void core_name(char *d12, int role, uint32_t seed);
void core_name_mut(char *d12, int letters, uint32_t seed);
void core_bend_roll(sound_t *s, int knob, uint32_t seed);   /* new bend points for a knob (-1: all four) */

/* what plays (any thread: locked inside) */
void core_track(int t, const sound_t *s, int level, int pan);
void core_global(const global_t *g);
void core_note(int t, int note, int vel);          /* vel 0: off */
void core_all_off(void);
void core_play(int on);
void core_harmony(int key, int mode, int tempo);   /* tempo 60 + v BPM, as the FM-1 */
int core_playing(void);
int core_pos(int t);                               /* the step shown */
void core_render(float *lr, int frames);           /* the audio thread */
uint32_t core_meter(int t);
uint32_t core_probe(int t, int node, float *dst, uint32_t n);
uint32_t core_scope(int16_t *dst, uint32_t n);

/* the samples: the kit inside, eight user slots (a .wsmp file each; 0: empty) */
void core_sample(int slot, const uint8_t *file, uint32_t n);
int core_sample_n(void);                           /* the kit's and the user's */
const char *core_sample_name(int i);               /* "" none */
int core_sample_kind(int i);                       /* SK_* */

#ifdef __cplusplus
}
#endif
