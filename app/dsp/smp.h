/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the samples the circuits play (SAMPLE, SLICE, GRAIN nodes). Signed 8-bit, read in place from the flash:
 * the factory kit inside the firmware (gen/kit.h, made by tools/make_kit.py) and eight user slots in the data area
 * (RESAMPLE writes them; a computer later). A node holds a sample's number in node_t.rsv: the kit's first, then
 * the user's (SMP_USER0 + slot). */
#pragma once
#include <stdint.h>

enum { SK_HIT, SK_TONE, SK_TEXTURE, SK_LOOP, SK_BREAK };   /* BREAK: a drum break, a bar or two, cut in 16 */
typedef struct {
    const int8_t *d;
    uint32_t len;                        /* 0: nothing there */
    float step;                          /* its rate / 44100: how far a frame at the root moves */
    int32_t loop;                        /* where a loop starts, -1 none */
    uint8_t root, kind;
    char name[10];
} smp_t;

#define SMP_KIT_MAX 40
#define SMP_USER 8
#define SMP_USER0 SMP_KIT_MAX
#define SMP_MAX (SMP_KIT_MAX + SMP_USER)
#define SMP_SLOT_BYTES 0x5000u           /* 20 KiB a user slot: 5 sectors */
#define SMP_SLOT0 0xA7000u               /* after the mascots (0x9F000 + 4 x 8 KiB), before the store (0xD0000) */
#define SMP_MAGIC 0x314D5357u            /* "WSM1" */
typedef struct {                         /* a user slot's head; the frames follow */
    uint32_t magic, len;
    uint16_t rate;
    int16_t loop;
    uint8_t root, kind, rsv[2];
    char name[8];
} smp_head_t;
#define SMP_USER_FRAMES (SMP_SLOT_BYTES - sizeof(smp_head_t))

extern smp_t smp_tab[SMP_MAX];
extern int smp_kit_n;

void smp_init(void);                     /* main loop: the kit, and the user slots found in the flash */
void smp_user_scan(int slot);
static inline const smp_t *smp_get(uint32_t i) { return i < SMP_MAX && smp_tab[i].len ? &smp_tab[i] : 0; }
/* a frame, read between two: pos in frames (0 .. len); a loop wraps, past the end (no loop) is silence */
static inline float smp_at(const smp_t *s, float pos)
{
    uint32_t i = (uint32_t)pos;
    float fr = pos - (float)i, a, b;
    if (i + 1u >= s->len)
        return 0.0f;
    a = (float)s->d[i];
    b = (float)s->d[i + 1u];
    return (a + (b - a) * fr) * (1.0f / 128.0f);
}
