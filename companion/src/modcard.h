/* SPDX-License-Identifier: MPL-2.0
 * MOD MAKER cards: what a printed card set carries. Plain C, shared by the companion and the web reader.
 *
 * A MOD is one of the FM-1's files (app/companion.h), its bytes as the FM-1 keeps them, with a name:
 *   SOUND   trackN.wsnd   a sound_t (the circuit, its boxes, cables, bends and pattern)
 *   RECIPES recipes.wrcp  the dice's recipes (recipes_t)
 *   MASCOT  mascotN.wsp   a track's mascot (WSP1)
 *   SONG    songN.wsong   a SONG BANK song (its sounds, scenes and form)
 *   SAMPLE  sampleN.wsmp  a sample slot (smp_head_t, signed 8-bit frames), carried as 4-bit IMA ADPCM
 * The set: kind, flags (1 LZSS, 2 ADPCM), the name (12 bytes), the body. Cut into parts, one a card (the WPC1 code,
 * wpcode.h, carries each): "WM", version 1, kind, part, parts, the set's CRC-32, the set's length, the piece. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MOD_SOUND = 1, MOD_RECIPES, MOD_MASCOT, MOD_SONG, MOD_SAMPLE, MOD_KINDS };
#define MOD_HEAD 14          /* a card's own head */
#define MOD_MAXPARTS 16
#define MOD_MAXSET 65536

extern const char *const MOD_KIND_NAME[MOD_KINDS];   /* "", "SOUND", "RECIPES", "MASCOT", "SONG", "SAMPLE" */

typedef struct {
    int kind;
    char name[13];
    uint8_t *file;           /* malloc'd: the file's bytes (mod_free) */
    int n;
} wmod_t;

/* the set's bytes for a file: its length, or -1 (too big for max) */
int mod_pack(int kind, const char *name, const uint8_t *file, int n, uint8_t *set, int max);
/* a set back to its file: 0 ok */
int mod_unpack(const uint8_t *set, int n, wmod_t *m);
void mod_free(wmod_t *m);

/* part idx of count (each card carries up to chunk bytes of the set): the card's bytes, their length */
int mod_part(const uint8_t *set, int n, int idx, int count, int chunk, uint8_t *card);

/* the cards read so far, put together */
typedef struct {
    uint32_t id, total;
    int kind, count, have;
    uint8_t got[MOD_MAXPARTS];
    uint8_t buf[MOD_MAXSET];
} mod_join_t;
void mod_join_reset(mod_join_t *j);
/* a card read: -1 not a MOD card, 0 a new part, 1 one already had, 2 the set is whole (j->buf, j->total);
   a card of another set starts again from it */
int mod_join_add(mod_join_t *j, const uint8_t *card, int n);

/* IMA ADPCM of signed 8-bit frames, two a byte: the bytes written ((n + 1) / 2 + 3) */
int mod_adpcm_enc(const int8_t *x, int n, uint8_t *out);
void mod_adpcm_dec(const uint8_t *in, int n, int8_t *x);
/* LZSS (a 4096-byte window): the bytes written, or -1 */
int mod_lz_pack(const uint8_t *in, int n, uint8_t *out, int max);
int mod_lz_unpack(const uint8_t *in, int n, uint8_t *out, int max);

#ifdef __cplusplus
}
#endif
