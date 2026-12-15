/* SPDX-License-Identifier: MPL-2.0
 * WPC1: the MOD MAKER cards' printed dot code. Plain C, no allocation outside the calls, shared by the companion
 * (Windows, Android) and the web reader (emscripten).
 *
 * A grid of W x H modules (both odd, 21..251):
 *   a black frame two modules thick, a white ring one module wide inside it, then the timing tracks (the row and
 *   column next to the ring on every side, black and white by turns, black at both ends), a solid black 3x3 block
 *   in the top-left inner corner (white in the other three: which way up), and the data in the rest, row by row,
 *   whitened (xorshift32 0x57504331) and Reed-Solomon coded in GF(256) (0x11D), blocks of up to 255 bytes, a quarter
 *   of each block parity, the blocks interleaved byte by byte so a stain or a fold spreads over all of them.
 *   The data: length (u16 LE), the bytes, CRC-32 (LE) of both; zeros after.
 * Print it with at least three modules of white around the frame. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int w, h;                 /* the grid read */
    int fixed;                /* bytes Reed-Solomon put right */
    int mirrored;             /* read through the back (a selfie camera) */
    float corner[8];          /* the frame's outer corners in the image: x0 y0 .. x3 y3 */
} wpc_info_t;

int wpc_capacity(int w, int h);                                     /* the bytes a w x h grid carries; -1 bad size */
/* the modules (w*h, 1 black) for n bytes; 0 ok, -1 bad size, -2 too much */
int wpc_encode(const uint8_t *data, int n, int w, int h, uint8_t *mods);
/* find a code in a grey image (8 bits, iw*ih) and read it: the bytes (<= outmax), or -1 none read */
int wpc_decode(const uint8_t *gray, int iw, int ih, uint8_t *out, int outmax, wpc_info_t *info);
uint32_t wpc_crc32(const uint8_t *d, int n);

#ifdef __cplusplus
}
#endif
