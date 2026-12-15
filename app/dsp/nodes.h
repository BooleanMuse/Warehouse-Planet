/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the PATCH node graph (patch.h node_t), run a block at a time inside a voice. */
#pragma once
#include <stdint.h>
#include "patch.h"

#define NODE_BLOCK 32u
#define NODE_DELAY 2048u                 /* samples per DELAY buffer (46 ms); two buffers a voice */

/* the voice's own signals, constant over a block */
typedef struct {
    float note_hz, gate, vel, press, rnd, m[4], lfo1, lfo2, env1, env2;
    const float *in;                     /* an FX circuit's input (SRC_IN), n frames; 0: silence */
    int16_t *tape;                       /* an FX circuit's tape: the delay lines' and the tape boxes' (0: a voice) */
} nctl_t;
#define NODE_TAPE 6144u                  /* an FX circuit's tape: two delay lines of NODE_DELAY, the rest the tape boxes' */

typedef struct {
    float out[NNODE][NODE_BLOCK];        /* each node's last block: what the others read */
    float st[NNODE][4];
    uint32_t u[NNODE];
    uint32_t rng, dw[2];
    float gr[2][4][4];                   /* two GRAIN nodes, four grains: position, step, age, length */
    float ex[NNODE][8];                  /* more state: MODAL's modes, VOWEL's filters */
} nstate_t;

void nodes_init(void);                  /* once: the tables */
void nodes_reset(nstate_t *s, uint32_t seed);
/* n <= NODE_BLOCK frames of the graph g into out; dl: two delay lines of NODE_DELAY */
uint32_t nodes_live(const node_t *g);     /* the nodes that reach the output, a bit each */
void nodes_run(const node_t *g, const nctl_t *c, nstate_t *s, int16_t *dl0, int16_t *dl1, float *out, uint32_t n);
