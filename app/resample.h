/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: RESAMPLE (REC). The track's sound, as its knobs bend it now, played once at C4 offline and written
 * to a user sample slot (dsp/smp.h): 8-bit at 16 kHz, up to 1.5 s. From then on the dice can pick it (three times as
 * likely as a kit sample), so a sound becomes material for the next ones: resampling, the sound designer's loop.
 * A BEAT or GLITCH becomes a HIT (its tail trimmed); a LEAD or DRONE a TONE that loops (its end crossfaded into the
 * loop's start, so it holds). Two passes: the first finds the peak and the tail, the second writes page by page, so
 * no big buffer is needed. Main loop only; the flash erase holds the sound for a moment. */

#define RS_RATE 16000
#define RS_FADE 600                      /* frames crossfaded at a tone's loop */
#define RS_MAX ((uint32_t)SMP_USER_FRAMES)

static struct {
    float acc, lp, peak;
    uint32_t frames, last_loud;
    int role;
} rs;
static int8_t rs_fade_buf[RS_FADE];
static int rs_force_slot = -1;           /* GRANULAR (neighbours.h): its own slot, written again */
static int8_t gran_slot[NTRACK] = {-1, -1, -1, -1}, gran_from = -1;   /* each GRANULAR track's slot; the last source */
static uint8_t rs_page[256];
static uint32_t rs_off, rs_fill;

/* the sound's own envelope stands in for the voice's amp: short for hits, held for tones */
static float rs_env(int role, uint32_t n)
{
    float t = (float)n * (1.0f / 44100.0f);
    switch (role) {
    case R_BEAT: return fm_expf(-t / 0.18f);
    case R_GLITCH: return t < 0.25f ? 1.0f : fm_expf(-(t - 0.25f) / 0.12f);
    default: return t < 0.03f ? t / 0.03f : 1.0f;
    }
}

static void rs_put(int8_t v)             /* a byte to the slot, a page at a time */
{
    rs_page[rs_fill++] = (uint8_t)v;
    if (rs_fill == sizeof rs_page) {
        plat_data_write(rs_off, rs_page, sizeof rs_page);
        rs_off += sizeof rs_page;
        rs_fill = 0;
    }
}

/* one pass: the patch played, filtered and taken down to 16 kHz; write 0 measures, 1 writes (scaled) */
static void rs_pass(const patch_t *p, uint32_t seed, int write, float scale, uint32_t len, int32_t loop)
{
    nctl_t c;
    float buf[NODE_BLOCK];
    uint32_t n = 0, out = 0, gate_off = rs.role == R_BEAT ? 6615u : rs.role == R_GLITCH ? 17640u : 0xFFFFFFFFu;
    __builtin_memset(&c, 0, sizeof c);
    c.note_hz = 261.63f;
    c.vel = 0.8f;
    c.rnd = 0.3f;
    c.m[0] = c.m[1] = c.m[2] = c.m[3] = 0.5f;
    nodes_reset(&g_st, seed);
    __builtin_memset(g_dl, 0, sizeof g_dl);
    rs.acc = 0.0f;
    rs.lp = 0.0f;
    while (out < len) {
        uint32_t i;
        c.gate = n < gate_off ? 1.0f : 0.0f;
        c.env1 = c.gate;
        c.env2 = n < 2646u ? 1.0f - (float)n / 2646.0f : 0.0f;
        c.lfo1 = fm_sin_turns((float)n * (0.1f / 44100.0f));
        c.lfo2 = fm_sin_turns((float)n * (0.37f / 44100.0f));
        nodes_run(p->node, &c, &g_st, g_dl[0], g_dl[1], buf, NODE_BLOCK);
        for (i = 0; i < NODE_BLOCK && out < len; i++, n++) {
            float x = buf[i] * rs_env(rs.role, n);
            rs.lp += (x - rs.lp) * 0.62f;      /* a band limit before 16 kHz */
            rs.acc += (float)RS_RATE / 44100.0f;
            if (rs.acc < 1.0f)
                continue;
            rs.acc -= 1.0f;
            if (!write) {
                float a = fm_fabsf(rs.lp);
                if (a > rs.peak)
                    rs.peak = a;
                if (a > 0.01f)
                    rs.last_loud = out;
            } else {
                float v = rs.lp * scale;
                int8_t q;
                if (loop >= 0 && out >= len - RS_FADE) {   /* the end into the loop's start */
                    float k = (float)(out - (len - RS_FADE)) / (float)RS_FADE;
                    v = v * (1.0f - k) + (float)rs_fade_buf[out - (len - RS_FADE)] * (1.0f / 127.0f) * k;
                }
                v = fm_clampf(v, -1.0f, 1.0f);
                q = (int8_t)(v * 127.0f);
                if (loop >= 0 && (int32_t)out >= loop - RS_FADE && (int32_t)out < loop)
                    rs_fade_buf[out - (uint32_t)(loop - RS_FADE)] = q;
                rs_put(q);
            }
            out++;
        }
    }
}

/* the track's sound into a user slot; returns the slot, or -1 */
static int resample(int t)
{
    patch_t p;
    smp_head_t h;
    uint32_t base, len, k;
    int32_t loop;
    int slot, i, tonal;
    uint32_t seed = snd[t].seed | 1u;
    float peak;
    for (slot = rs_force_slot >= 0 && rs_force_slot < SMP_USER ? rs_force_slot : -1, i = 0; i < SMP_USER && slot < 0; i++)
        if (!smp_tab[SMP_USER0 + i].len)  /* an empty slot, or the next in turn */
            slot = i;
    if (slot < 0) {
        slot = proj.smp_ring % SMP_USER;
        proj.smp_ring = (uint8_t)((slot + 1) % SMP_USER);
    }
    if (slot != rs_force_slot)           /* a GRANULAR's slot taken for something else is no longer its own */
        for (i = 0; i < NTRACK; i++)
            if (gran_slot[i] == slot)
                gran_slot[i] = -1;
    bend_apply(&snd[t], &p);
    rs.role = snd[t].role % NROLE;
    tonal = rs.role == R_LEAD || rs.role == R_DRONE || rs.role == R_ACID || rs.role == R_RAVE || rs.role == R_KEYS || rs.role == R_MELODY ||
            rs.role == R_NATURE || rs.role == R_GRANULAR || rs.role == R_MUTABLE || rs.role == R_DUNGEON || rs.role == R_80S ||
            rs.role == R_90S || rs.role == R_INSTR ||
            rs.role == R_VOX;
    rs.peak = 0.0f;
    rs.last_loud = 0;
    rs_pass(&p, seed, 0, 1.0f, RS_MAX, -1);
    peak = rs.peak;
    if (peak < 0.003f)
        return -1;                       /* nothing to keep */
    len = tonal ? RS_MAX : (uint32_t)g_clamp((int)rs.last_loud + 160, 256, (int)RS_MAX);
    loop = tonal ? (int32_t)(len / 3u) : -1;
    /* the slot: away from the render first, then erased, then written */
    smp_tab[SMP_USER0 + slot].len = 0;
    base = SMP_SLOT0 + (uint32_t)slot * SMP_SLOT_BYTES;
    for (k = 0; k < SMP_SLOT_BYTES; k += 4096u)
        if (plat_data_erase(base + k) != 0)
            return -1;
    __builtin_memset(&h, 0, sizeof h);
    h.magic = SMP_MAGIC;
    h.len = len;
    h.rate = RS_RATE;
    h.loop = (int16_t)loop;
    h.root = 60;
    h.kind = (uint8_t)(tonal ? SK_TONE : SK_HIT);
    for (i = 0; i < 8 && snd[t].p.name[i]; i++)
        h.name[i] = snd[t].p.name[i];
    rs_off = base;
    rs_fill = 0;
    for (k = 0; k < sizeof h; k++)
        rs_put((int8_t)((const uint8_t *)&h)[k]);
    rs_pass(&p, seed, 1, 0.95f / peak, len, loop);
    if (rs_fill) {                       /* the last page, its rest left erased */
        for (k = rs_fill; k < sizeof rs_page; k++)
            rs_page[k] = 0xFF;
        plat_data_write(rs_off, rs_page, sizeof rs_page);
    }
    smp_user_scan(slot);
    ui.settings_at = plat_ms() | 1u;     /* the next slot in turn is kept */
    return smp_tab[SMP_USER0 + slot].len ? slot : -1;
}
