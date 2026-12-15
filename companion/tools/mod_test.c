/* SPDX-License-Identifier: MPL-2.0
 * MOD MAKER cards: sets packed and unpacked, cut into cards, coded, read back and put together.
 *   gcc -O2 -I../src mod_test.c ../src/modcard.c ../src/wpcode.c -lm -o mod_test && ./mod_test ../../app/art/bass.wsp */
#include "modcard.h"
#include "wpcode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int fails;
static void check(int ok, const char *what) { printf("  %-48s %s\n", what, ok ? "ok" : "FAIL"); fails += !ok; }

/* a file through cards of a w x h grid: the number of cards */
static int through(int kind, const char *name, const uint8_t *file, int n, int w, int h, uint8_t *back, int *bn)
{
    static uint8_t set[MOD_MAXSET], card[8000], got[8000], mods[251 * 251];
    static mod_join_t j;
    int sn = mod_pack(kind, name, file, n, set, sizeof set);
    if (sn < 0) return -1;
    int chunk = wpc_capacity(w, h) - MOD_HEAD, count = (sn + chunk - 1) / chunk;
    mod_join_reset(&j);
    int r = -1;
    for (int k = count - 1; k >= 0; k--) {          /* read in any order */
        int cn = mod_part(set, sn, k, count, chunk, card);
        wpc_encode(card, cn, w, h, mods);
        /* the modules drawn 6 px each with a quiet zone, then read */
        int pw = (w + 8) * 6, ph = (h + 8) * 6;
        uint8_t *img = malloc((size_t)pw * ph);
        for (int y = 0; y < ph; y++)
            for (int x = 0; x < pw; x++) {
                int mx = x / 6 - 4, my = y / 6 - 4;
                img[y * pw + x] = mx >= 0 && my >= 0 && mx < w && my < h && mods[my * w + mx] ? 20 : 230;
            }
        int gn = wpc_decode(img, pw, ph, got, sizeof got, NULL);
        free(img);
        if (gn != cn || memcmp(got, card, cn)) return -2;
        r = mod_join_add(&j, got, gn);
    }
    if (r != 2) return -3;
    wmod_t m;
    if (mod_unpack(j.buf, (int)j.total, &m)) return -4;
    memcpy(back, m.file, m.n);
    *bn = m.n;
    printf("  %s \"%s\": %d bytes -> set %d -> %d card(s) of %dx%d\n", MOD_KIND_NAME[kind], m.name, n, sn, count, w, h);
    mod_free(&m);
    return count;
}

int main(int argc, char **argv)
{
    static uint8_t f[65536], back[65536];
    int n = 0, bn = 0;
    printf("LZSS / ADPCM\n");
    for (int i = 0; i < 5000; i++) f[i] = (uint8_t)((i * 7) % 13 + (i % 100 == 0) * 50);
    {
        static uint8_t z[20000], u[20000];
        int zn = mod_lz_pack(f, 5000, z, sizeof z), un = mod_lz_unpack(z, zn, u, sizeof u);
        check(un == 5000 && !memcmp(u, f, 5000), "LZSS round trip");
    }
    {
        static int8_t s[16000], d[16000];
        static uint8_t a[9000];
        for (int i = 0; i < 16000; i++) s[i] = (int8_t)(100 * sin(i * 0.05) * exp(-i / 6000.0));
        mod_adpcm_enc(s, 16000, a);
        mod_adpcm_dec(a, 16000, d);
        double e = 0, p = 0;
        for (int i = 0; i < 16000; i++) { e += (s[i] - d[i]) * (s[i] - d[i]); p += s[i] * s[i]; }
        printf("  ADPCM SNR %.1f dB\n", 10 * log10(p / e));
        check(10 * log10(p / e) > 20, "ADPCM SNR above 20 dB");
    }
    printf("MODS\n");
    if (argc > 1) {                                   /* a real mascot */
        FILE *fp = fopen(argv[1], "rb");
        n = fp ? (int)fread(f, 1, sizeof f, fp) : 0;
        if (fp) fclose(fp);
        check(n > 0 && through(MOD_MASCOT, "BASS", f, n, 109, 107, back, &bn) > 0 && bn == n && !memcmp(back, f, n), "mascot through the cards");
    }
    for (int i = 0; i < 368; i++) f[i] = (uint8_t)(i < 200 ? (i * 31) & 0x3F : 0);
    check(through(MOD_SOUND, "ZAPKRUSH", f, 368, 109, 107, back, &bn) == 1 && bn == 368 && !memcmp(back, f, 368), "sound on one card");
    for (int i = 0; i < 872; i++) f[i] = (uint8_t)(i % 48 < 8 ? 64 : i % 5);
    check(through(MOD_RECIPES, "MY DICE", f, 872, 109, 107, back, &bn) == 1 && bn == 872 && !memcmp(back, f, 872), "recipes on one card");
    for (int i = 0; i < 7600; i++) f[i] = (uint8_t)(i % 368 < 120 ? (i * 13) % 40 : (i / 7) % 3);
    check(through(MOD_SONG, "NIGHT BUS", f, 7600, 163, 193, back, &bn) >= 1 && bn == 7600 && !memcmp(back, f, 7600), "song");
    {   /* a sample: 0.75 s at 8 kHz */
        int fr = 6000;
        memset(f, 0, 24);
        f[0] = 'W'; f[4] = (uint8_t)fr; f[5] = (uint8_t)(fr >> 8); f[8] = 0x40; f[9] = 0x1F; f[10] = 0xFF; f[11] = 0xFF; f[12] = 60;
        memcpy(f + 16, "KICKZ", 5);
        for (int i = 0; i < fr; i++) f[24 + i] = (uint8_t)(int8_t)(110 * sin(i * (0.2 - i * 0.00002)) * exp(-i / 2500.0));
        int c = through(MOD_SAMPLE, "KICKZ", f, 24 + fr, 163, 193, back, &bn);
        check(c >= 1 && bn == 24 + fr && !memcmp(back, f, 24), "sample, its head exact");
        printf("  a 0.75 s 8 kHz sample: %d card(s)\n", c);
    }
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
