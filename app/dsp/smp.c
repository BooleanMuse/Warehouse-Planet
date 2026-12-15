/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSER: the sample table (smp.h). */
#include <stdint.h>
#include "plat.h"
#include "smp.h"
#include "../gen/kit.h"

smp_t smp_tab[SMP_MAX];
int smp_kit_n;

static void name_copy(char *d, const char *s, int n)
{
    int i;
    for (i = 0; i < n - 1 && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

void smp_user_scan(int slot)
{
    smp_t *e = &smp_tab[SMP_USER0 + slot];
    const uint8_t *p = plat_data(SMP_SLOT0 + (uint32_t)slot * SMP_SLOT_BYTES);
    smp_head_t h;
    e->len = 0;
    if (!p)
        return;
    __builtin_memcpy(&h, p, sizeof h);
    if (h.magic != SMP_MAGIC || h.len < 64u || h.len > SMP_USER_FRAMES || h.rate < 4000u || h.rate > 48000u)
        return;
    e->d = (const int8_t *)(p + sizeof h);
    e->step = (float)h.rate * (1.0f / 44100.0f);
    e->loop = h.loop;
    e->root = h.root;
    e->kind = h.kind;
    {
        char n[9];
        __builtin_memcpy(n, h.name, 8);
        n[8] = 0;
        name_copy(e->name, n, sizeof e->name);
    }
    e->len = h.len;                      /* last: the render sees it whole or not at all */
}

void smp_init(void)
{
    int i;
    __builtin_memset(smp_tab, 0, sizeof smp_tab);
    smp_kit_n = KIT_N < SMP_KIT_MAX ? KIT_N : SMP_KIT_MAX;
    for (i = 0; i < smp_kit_n; i++) {
        smp_t *e = &smp_tab[i];
        e->d = KIT_DATA + KIT[i].off;
        e->step = (float)KIT[i].rate * (1.0f / 44100.0f);
        e->loop = KIT[i].loop;
        e->root = KIT[i].root;
        e->kind = KIT[i].kind;
        name_copy(e->name, KIT[i].name, sizeof e->name);
        e->len = KIT[i].len;
    }
    for (i = 0; i < SMP_USER; i++)
        smp_user_scan(i);
}
