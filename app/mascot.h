/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the four characters and how they act. Each track has one (BASS, BIMBAM, DILLY, DJZAZ built in;
 * a WSP sent to the track's slot in the data area takes its place). They talk with the sound: the mouth opens with
 * the track's level, a loud track screams, a distorted one gets angry (BAD) and shakes, a silent one falls asleep
 * (HOME + its key wakes it), a glitching one tears, PAULA crushes their colours. Part of app.c's unity build, after sprite.h. */
#pragma once

#define MASCOT_SLOT0 0x9F000u            /* = PLAT_DATA_LO (fm1.toml app_end); the track's mascot from a computer: MASCOT_SLOT0 + track * 8 KiB */
#ifdef FM1B_APP_END
_Static_assert(MASCOT_SLOT0 == PLAT_DATA_LO, "the mascots open the data area");
#endif

typedef struct {
    spr_t spr;
    uint8_t custom;                      /* from the data area, not built in */
    uint32_t hits_seen, hit_until, blink_at, blink_until, quiet_since, awake_until;
    float glow;                          /* 0 still .. 1 loud: how far its colour has moved */
    int8_t shift[64];
} mascot_t;
/* who sleeps: only the ones put to sleep by hand (HOME + its key: track_sleep in song.h, silent then); while PLAY
 * runs nobody nods off on their own. Stopped, a track quiet for 8 s still dozes (it wakes with a sound) */
static uint8_t masc_asleep, masc_play;
static mascot_t masc[NTRACK];
static uint32_t masc_rng = 0x9E3779B9u;

static uint32_t masc_rnd(void)
{
    masc_rng = masc_rng * 1664525u + 1013904223u;
    return masc_rng >> 8;
}

static void mascot_load(int t)
{
    const uint8_t *p = plat_data(MASCOT_SLOT0 + (uint32_t)t * SPR_MAX_BYTES);
    masc[t].custom = spr_open(&masc[t].spr, p, SPR_MAX_BYTES) == 0;
    if (!masc[t].custom)
        spr_open(&masc[t].spr, MASCOT_BUILTIN[t], SPR_MAX_BYTES);
}

static void mascots_init(void)
{
    int t;
    for (t = 0; t < NTRACK; t++) {
        mascot_load(t);
        masc[t].blink_at = 1000u + masc_rnd() % 3000u;
    }
}

/* what the track's mascot does now: its frame, flags and offsets */
typedef struct {
    int frame, flags, sleep;
    int32_t dx, dy;
    const int8_t *shift;
    uint16_t tint;                       /* its fill (palette index 3) now */
} pose_t;

/* the fill's tone moved by the sound: the hue turns (up to 70 degrees), the colour deepens and brightens */
static uint16_t mascot_tint(uint16_t c, float g)
{
    float r = (float)(c >> 11) / 31.0f, gr = (float)((c >> 5) & 63u) / 63.0f, b = (float)(c & 31u) / 31.0f;
    float mx = r > gr ? (r > b ? r : b) : (gr > b ? gr : b), mn = r < gr ? (r < b ? r : b) : (gr < b ? gr : b);
    float h = 0.0f, s = mx > 0.0f ? (mx - mn) / mx : 0.0f, v = mx, d = mx - mn, f, pp, q, tt;
    int i;
    if (g <= 0.01f)
        return c;
    if (d > 0.0f)
        h = mx == r ? (gr - b) / d : mx == gr ? 2.0f + (b - r) / d : 4.0f + (r - gr) / d;
    h = h / 6.0f + 0.2f * g;
    h -= (float)(int)h;
    if (h < 0.0f)
        h += 1.0f;
    s += (1.0f - s) * 0.55f * g;
    v += (1.0f - v) * 0.5f * g;
    h *= 6.0f;
    i = (int)h;
    f = h - (float)i;
    pp = v * (1.0f - s);
    q = v * (1.0f - s * f);
    tt = v * (1.0f - s * (1.0f - f));
    switch (i % 6) {
    case 0: r = v; gr = tt; b = pp; break;
    case 1: r = q; gr = v; b = pp; break;
    case 2: r = pp; gr = v; b = tt; break;
    case 3: r = pp; gr = q; b = v; break;
    case 4: r = tt; gr = pp; b = v; break;
    default: r = v; gr = pp; b = q; break;
    }
    return (uint16_t)((uint32_t)(r * 31.0f + 0.5f) << 11 | (uint32_t)(gr * 63.0f + 0.5f) << 5 | (uint32_t)(b * 31.0f + 0.5f));
}

static pose_t mascot_pose(int t, uint32_t now)
{
    mascot_t *m = &masc[t];
    const patch_t *p = &eng_patch[t];
    pose_t o = {0, 0, 0, 0, 0, 0, 0};
    float lv = (float)eng_meter(t) * (1.0f / 1000.0f);
    uint32_t hits = eng_hits(t), ms;
    const char *tag = "idle";
    int from, to, i;
    if (hits != m->hits_seen) {
        m->hits_seen = hits;
        m->hit_until = now + 110u;
    }
    if (lv > 0.02f)
        m->quiet_since = now;
    if (now >= m->blink_at) {
        m->blink_until = now + 130u;
        m->blink_at = now + 1500u + masc_rnd() % 3500u;
    }
    {                                    /* its colour glows with its track's sound; silent, it sleeps */
        float g = lv * 3.0f;
        g = g > 1.0f ? 1.0f : g;
        if (now < m->hit_until && g < 0.6f)
            g = 0.6f;
        m->glow += (g - m->glow) * (g > m->glow ? 0.6f : 0.12f);
        o.tint = mascot_tint(m->spr.pal[3], m->glow);
        if ((masc_asleep >> t & 1u) || (!masc_play && now - m->quiet_since > 8000u && now >= m->awake_until)) {
            tag = "sleep";
            o.sleep = 1;
            o.flags |= SPR_DIM;
        } else if (now < m->hit_until)
            tag = "hit";
        else if (lv > 0.28f)
            tag = "scream";
        else if (now < m->blink_until)
            tag = "blink";
    }
    if (spr_tag(&m->spr, tag, &from, &to, &ms) != 0 && spr_tag(&m->spr, "idle", &from, &to, &ms) != 0) {
        from = 0;
        to = 0;
        ms = 300u;
    }
    o.frame = from + (int)((now / ms) % (uint32_t)(to - from + 1));
    o.dy = -(int32_t)(lv * 6.0f);        /* bounces with the level */
    {                                    /* a hard shaper shakes it */
        uint8_t sh = p->slot[SL_SHAPE].type;
        if ((sh == SH_DRIVE || sh == SH_WRAP || sh == SH_FOLD || sh == SH_CRUSH) && lv > 0.12f)
            o.dx = (int32_t)(masc_rnd() % 3u) - 1;
    }
    {                                    /* a glitching track tears into rows */
        uint8_t fx = p->slot[SL_FX].type, oa = p->slot[SL_OSCA].type;
        int glitch = ((fx == FX_STUTTER || fx == FX_DECIM || fx == FX_RING) && lv > 0.05f) ||
                     ((oa == OA_CHAOS || oa == OA_NOISE) && lv > 0.25f);
        for (i = 0; i < 64; i++)
            m->shift[i] = 0;
        if (glitch && masc_rnd() % 3u == 0u) {
            int y0 = (int)(masc_rnd() % 28u), h = 2 + (int)(masc_rnd() % 8u), d = (int)(masc_rnd() % 7u) - 3;
            for (i = y0; i < y0 + h && i < 64; i++)
                m->shift[i] = (int8_t)d;
            o.shift = m->shift;
        }
    }
    if (eng_global.paula)
        o.flags |= SPR_CRUSH;
    return o;
}
