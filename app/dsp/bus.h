/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the SPACE bus, shared by the four tracks through their sends: a tape echo (ping-pong, synced to the
 * tempo, wow and flutter, darker each time round) into a cloud reverb (eight fed-back delays, slowly moving; FREEZE
 * holds it forever). The kick can duck it. */
#pragma once
#include <stdint.h>
#include "patch.h"

void bus_init(void);
/* n frames: the echo and reverb sends (mono), the duck's key; the returns added to l and r */
void bus_run(const float *echo_in, const float *space_in, const float *key, float *l, float *r, uint32_t n);
/* DJ mode: the echo's memory records the master instead (0.74 s, 22.05 kHz), and REC + SELECT scratch it */
void bus_dj(int on);
int bus_dj_on(void);
void bus_dj_sample(float *l, float *r);  /* in the render, each master sample: kept, or scratched */
void bus_scratch_hold(int on);           /* the hand on the record (recording stops: the last 0.74 s are its) */
void bus_scratch_move(int32_t d);        /* the record moved d half-rate samples (+ toward now, - into the past) */
int bus_scratch_on(void);
