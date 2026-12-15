/* SPDX-License-Identifier: MPL-2.0
 * WPC1: read a code from a PGM (P5) photo and print what it holds: gcc -O2 -I../src wpc_read.c ../src/wpcode.c -lm */
#include "wpcode.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    int w, h, mx;
    if (!f || fscanf(f, "P5 %d %d %d", &w, &h, &mx) != 3) return 2;
    fgetc(f);
    unsigned char *g = malloc((size_t)w * h), out[8000];
    if (fread(g, 1, (size_t)w * h, f) != (size_t)w * h) return 2;
    wpc_info_t in = {0};
    int n = wpc_decode(g, w, h, out, sizeof out, &in);
    printf("%d bytes  grid %dx%d  fixed %d  mirrored %d\n", n, in.w, in.h, in.fixed, in.mirrored);
    return n < 0;
}
