/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER engine: 4 tracks, a shared pool of voices, each voice running its track's six-slot chain. */
#pragma once
#include <stdint.h>
#include "patch.h"

#define ENG_VOICES 6
#define ENG_SCOPE 512u

extern patch_t eng_patch[NTRACK];
uint32_t eng_vx_sig(const patch_t *p, int note);   /* EXPERIMENTAL: a key's variant, summed (the tests) */
extern global_t eng_global;
extern chfx_t eng_fx[NCHFX];                       /* the channels' FX circuits: tracks 1..4, MASTER */
void eng_fx_new(int i);                            /* channel i has a new circuit: start it from silence */

void eng_init(void);
/* audio interrupt: n stereo frames, 24-bit; gain is MASTER (0..1) */
void eng_render(int32_t *lr, uint32_t n, float gain);

/* from the main loop: queued, played at the next render */
void eng_q_note(int track, int note, int vel);     /* vel 0 = off */
void eng_q_press(int track, int note, int press);
void eng_q_all_off(void);
/* from the render (MIDI in): at once */
void eng_note_on(int track, int note, int vel);
void eng_note_off(int track, int note);
void eng_all_off(void);

/* for the screen */
int eng_active(void);                              /* voices sounding */
uint32_t eng_meter(int track);                     /* 0..1000, peak with a fall */
uint32_t eng_scope(int16_t *dst, uint32_t n);      /* the last mix, from a rising zero crossing */
float eng_lfo(int track, int i);                   /* -1..1 */
uint32_t eng_hits(int track);                      /* note ons so far */

/* the second core: app_init starts it (plat_cpu2_set), then tells the engine */
void eng_two_cores(int on);
extern volatile float eng_send_scale[NTRACK];
extern volatile float eng_dj_filt[NTRACK];   /* DJ: each track's filter, -1 a low pass .. 0 none .. 1 a high pass */   /* SONG: each track's SPACE sends scaled (1 = as set) */
void eng_voice_cap(int n);               /* at most n voices sound (2..ENG_VOICES) */
/* each app_render, first: the USB stems (each track's dry stereo on channels 3..10) this time, the input's stride (0: none) */
void eng_render_begin(int stride);
void eng_usb_parts(int stems, int pulses);   /* the stems (3..10); with VIDEO's pulses: stems mono 3..6, pulses 7..10 */
int eng_voice_cap_now(void);
/* the PATCH page's probe: node j's last block in the track's last voice; n <= 32 */
uint32_t eng_node_probe(int track, int node, float *dst, uint32_t n);
uint32_t eng_fx_probe(int ch, int node, float *dst, uint32_t n);   /* the same in channel ch's FX circuit */
