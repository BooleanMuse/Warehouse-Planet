/* SPDX-License-Identifier: MPL-2.0
 * MOD MAKER cards: sets, parts, LZSS and IMA ADPCM (modcard.h). */
#include "modcard.h"
#include "wpcode.h"
#include <stdlib.h>
#include <string.h>

const char *const MOD_KIND_NAME[MOD_KINDS] = {"", "SOUND", "RECIPES", "MASCOT", "SONG", "SAMPLE"};

static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ------------------------------------------------------------------- LZSS --- */
/* a flag byte for each eight items (1 a literal), a match: 12 bits back - 1, 4 bits length - 3 */
int mod_lz_pack(const uint8_t *in, int n, uint8_t *out, int max)
{
    int o = 0, i = 0;
    while (i < n) {
        if (o >= max) return -1;
        int fpos = o++;
        uint8_t flags = 0;
        for (int b = 0; b < 8 && i < n; b++) {
            int best = 0, bo = 0;
            for (int j = i - 1; j >= 0 && j >= i - 4096; j--) {
                int l = 0;
                while (l < 18 && i + l < n && in[j + l] == in[i + l]) l++;
                if (l > best) { best = l; bo = i - j; if (l == 18) break; }
            }
            if (best >= 3) {
                if (o + 2 > max) return -1;
                out[o++] = (uint8_t)((bo - 1) & 0xFF);
                out[o++] = (uint8_t)(((bo - 1) >> 8) << 4 | (best - 3));
                i += best;
            } else {
                if (o + 1 > max) return -1;
                flags |= (uint8_t)(1 << b);
                out[o++] = in[i++];
            }
        }
        out[fpos] = flags;
    }
    return o;
}
int mod_lz_unpack(const uint8_t *in, int n, uint8_t *out, int max)
{
    int i = 0, o = 0;
    while (i < n) {
        uint8_t flags = in[i++];
        for (int b = 0; b < 8 && i < n; b++) {
            if (flags >> b & 1) {
                if (o >= max) return -1;
                out[o++] = in[i++];
            } else {
                if (i + 2 > n) return -1;
                int off = (in[i] | (in[i + 1] >> 4) << 8) + 1, len = (in[i + 1] & 15) + 3;
                i += 2;
                if (off > o || o + len > max) return -1;
                for (int k = 0; k < len; k++, o++) out[o] = out[o - off];
            }
        }
    }
    return o;
}

/* ------------------------------------------------------------------ ADPCM --- */
static const int16_t STEP[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
    796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
    29794, 32767};
static const int8_t IDX[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int8_t to8(int v) { return (int8_t)clampi((v + (v >= 0 ? 128 : -128)) / 256, -128, 127); }

/* the head: the first frame (int16 LE) and the step index; the first frame isn't coded again */
int mod_adpcm_enc(const int8_t *x, int n, uint8_t *out)
{
    int pred = n ? x[0] * 256 : 0, idx = 20, o = 3;
    out[0] = (uint8_t)(pred & 0xFF);
    out[1] = (uint8_t)(pred >> 8 & 0xFF);
    out[2] = (uint8_t)idx;
    for (int i = 0; i < n; i++) {
        int d = x[i] * 256 - pred, step = STEP[idx], code = 0;
        if (d < 0) { code = 8; d = -d; }
        int diff = step >> 3;
        if (d >= step) { code |= 4; d -= step; diff += step; }
        if (d >= step >> 1) { code |= 2; d -= step >> 1; diff += step >> 1; }
        if (d >= step >> 2) { code |= 1; diff += step >> 2; }
        pred = clampi(code & 8 ? pred - diff : pred + diff, -32768, 32767);
        idx = clampi(idx + IDX[code], 0, 88);
        if (i & 1) out[o++] |= (uint8_t)(code << 4);
        else out[o] = (uint8_t)code;
    }
    if (n & 1) o++;
    return o;
}
void mod_adpcm_dec(const uint8_t *in, int n, int8_t *x)
{
    int pred = (int16_t)(in[0] | in[1] << 8), idx = clampi(in[2], 0, 88);
    for (int i = 0; i < n; i++) {
        int code = i & 1 ? in[3 + i / 2] >> 4 : in[3 + i / 2] & 15, step = STEP[idx], diff = step >> 3;
        if (code & 4) diff += step;
        if (code & 2) diff += step >> 1;
        if (code & 1) diff += step >> 2;
        pred = clampi(code & 8 ? pred - diff : pred + diff, -32768, 32767);
        idx = clampi(idx + IDX[code], 0, 88);
        x[i] = to8(pred);
    }
}

/* -------------------------------------------------------------------- sets --- */
#define SMP_HEAD 24          /* smp_head_t: magic, len, rate, loop, root, kind, rsv[2], name[8] */

int mod_pack(int kind, const char *name, const uint8_t *file, int n, uint8_t *set, int max)
{
    if (kind <= 0 || kind >= MOD_KINDS || max < 14 + 8) return -1;
    memset(set, 0, 14);
    set[0] = (uint8_t)kind;
    for (int i = 0; i < 12 && name && name[i]; i++) set[2 + i] = (uint8_t)name[i];
    int o = 14;
    if (kind == MOD_SAMPLE) {
        if (n < SMP_HEAD) return -1;
        int frames = (int)get32(file + 4);
        if (frames > n - SMP_HEAD) frames = n - SMP_HEAD;
        if (o + SMP_HEAD + 3 + (frames + 1) / 2 > max) return -1;
        set[1] = 2;
        memcpy(set + o, file, SMP_HEAD);
        put32(set + o + 4, (uint32_t)frames);
        o += SMP_HEAD;
        o += mod_adpcm_enc((const int8_t *)file + SMP_HEAD, frames, set + o);
        return o;
    }
    if (o + 4 > max) return -1;
    put32(set + o, (uint32_t)n);
    int z = mod_lz_pack(file, n, set + o + 4, max - o - 4);
    if (z >= 0 && z < n) {
        set[1] = 1;
        return o + 4 + z;
    }
    if (o + 4 + n > max) return -1;
    memcpy(set + o + 4, file, (size_t)n);
    return o + 4 + n;
}

int mod_unpack(const uint8_t *set, int n, wmod_t *m)
{
    memset(m, 0, sizeof *m);
    if (n < 14 || set[0] <= 0 || set[0] >= MOD_KINDS) return -1;
    m->kind = set[0];
    memcpy(m->name, set + 2, 12);
    const uint8_t *b = set + 14;
    int bn = n - 14;
    if (set[1] & 2) {
        if (bn < SMP_HEAD + 3) return -1;
        int frames = (int)get32(b + 4);
        if (frames < 0 || frames > 1 << 20 || SMP_HEAD + 3 + (frames + 1) / 2 > bn) return -1;
        m->n = SMP_HEAD + frames;
        m->file = (uint8_t *)malloc((size_t)m->n);
        memcpy(m->file, b, SMP_HEAD);
        mod_adpcm_dec(b + SMP_HEAD, frames, (int8_t *)m->file + SMP_HEAD);
        return 0;
    }
    if (bn < 4) return -1;
    int len = (int)get32(b);
    if (len < 0 || len > MOD_MAXSET * 4) return -1;
    m->file = (uint8_t *)malloc((size_t)len + 1);
    m->n = len;
    if (set[1] & 1) {
        if (mod_lz_unpack(b + 4, bn - 4, m->file, len) != len) { mod_free(m); return -1; }
    } else {
        if (bn - 4 < len) { mod_free(m); return -1; }
        memcpy(m->file, b + 4, (size_t)len);
    }
    return 0;
}
void mod_free(wmod_t *m)
{
    free(m->file);
    m->file = NULL;
    m->n = 0;
}

int mod_part(const uint8_t *set, int n, int idx, int count, int chunk, uint8_t *card)
{
    int from = idx * chunk, len = n - from < chunk ? n - from : chunk;
    if (len < 0) len = 0;
    card[0] = 'W';
    card[1] = 'M';
    card[2] = 1;
    card[3] = set[0];
    card[4] = (uint8_t)idx;
    card[5] = (uint8_t)count;
    put32(card + 6, wpc_crc32(set, n));
    put32(card + 10, (uint32_t)n);
    memcpy(card + MOD_HEAD, set + from, (size_t)len);
    return MOD_HEAD + len;
}

void mod_join_reset(mod_join_t *j)
{
    j->id = j->total = 0;
    j->kind = j->count = j->have = 0;
    memset(j->got, 0, sizeof j->got);
}

int mod_join_add(mod_join_t *j, const uint8_t *card, int n)
{
    if (n < MOD_HEAD || card[0] != 'W' || card[1] != 'M' || card[2] != 1) return -1;
    int idx = card[4], count = card[5];
    uint32_t id = get32(card + 6), total = get32(card + 10);
    if (!count || count > MOD_MAXPARTS || idx >= count || total > MOD_MAXSET) return -1;
    if (j->id != id || j->total != total || j->count != count) {
        mod_join_reset(j);
        j->id = id;
        j->total = total;
        j->count = count;
        j->kind = card[3];
    }
    if (j->got[idx]) return j->have == j->count ? 2 : 1;
    int chunk = n - MOD_HEAD, from;
    /* every part but the last carries the same: the last one's offset from the others' size, or the count */
    if (idx < count - 1) from = idx * chunk;
    else from = (int)total - chunk;
    if (from < 0 || from + chunk > (int)total) return -1;
    memcpy(j->buf + from, card + MOD_HEAD, (size_t)chunk);
    j->got[idx] = 1;
    j->have++;
    if (j->have == j->count) return wpc_crc32(j->buf, (int)j->total) == j->id ? 2 : (mod_join_reset(j), -1);
    return 0;
}
