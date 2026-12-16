/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the SONG BANK (SEQ again on SONG). Eight whole songs kept in the flash: the settings (tempo, harmony,
 * roles, mix, SPACE, SYNC), the form, the four tracks' sounds and the four scenes' captured sounds. SAVE keeps the
 * song heard in the slot picked, EDIT brings one back.
 *
 * Where: the data window PLAT_XDATA1 (0xE5000..0xFBFFF, plat.h), two 4 KiB sectors a song from 0xE5000. In that
 * window the update loader may rewrite bytes 0xF00..0xF07 of any sector, so a sector holds 0xF00 bytes of the song
 * and the rest stays erased. A song: a head (magic, length, a sum of its bytes, a name) then its parts in a row. */

#define SB_N 8
#define SB_BASE 0xE5000u
#define SB_SLOT 0x2000u
#define SB_USE 0xF00u                    /* the bytes of a sector a song uses */
#define SB_MAGIC 0x32425357u             /* "WSB2": 24 nodes */
typedef struct {
    uint32_t magic, len, sum;
    char name[12];
    uint8_t tempo, key, mode, rsv;
    uint16_t bars, rsv2;
} sb_head_t;

static sb_head_t sb_h;
static project_t sb_proj;
/* a song keeps the project up to its FX circuits (the layout before them), then each circuit as its dice made it:
 * family, seed, knobs (a song keeps 76 bytes spare: the whole circuits, mutated and edited, are the project's) */
#define SB_PROJ ((uint32_t)__builtin_offsetof(project_t, fx))
typedef struct { uint32_t seed; uint8_t fam, on, k[NKNOB]; uint16_t rsv; } sbfx_t;
static sbfx_t sb_fx[NCHFX];
static uint8_t sb_slot;

/* the parts, in the order they are kept */
static uint32_t sb_parts(const void **p, uint32_t *n)
{
    p[0] = &sb_h;
    n[0] = sizeof sb_h;
    p[1] = &sb_proj;
    n[1] = SB_PROJ;
    p[2] = &song;
    n[2] = sizeof song;
    p[3] = snd;
    n[3] = sizeof snd;
    p[4] = scene_snd;
    n[4] = sizeof scene_snd;
    p[5] = sb_fx;
    n[5] = sizeof sb_fx;
    return 6;
}
_Static_assert(sizeof(sb_head_t) + __builtin_offsetof(project_t, fx) + sizeof(song_t) +
                       NTRACK * sizeof(sound_t) * (1 + NSCENE) + sizeof sb_fx <= 2u * SB_USE,
               "a song fits two sectors");

static uint32_t sb_addr(int slot, uint32_t at) { return SB_BASE + (uint32_t)slot * SB_SLOT + (at / SB_USE) * 0x1000u + at % SB_USE; }

static const sb_head_t *sb_head(int slot)  /* the head in the flash, or 0 */
{
    const sb_head_t *h = (const sb_head_t *)plat_data(sb_addr(slot, 0));
    if (!h || h->magic != SB_MAGIC || h->len > 2u * SB_USE)
        return 0;
    return h;
}

static uint32_t sb_sum(const uint8_t *b, uint32_t n, uint32_t s)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        s = (s ^ b[i]) * 16777619u;
    return s;
}

static int sb_save(int slot)
{
    const void *p[6];
    uint32_t n[6], np, i, at = 0, sum = 2166136261u, k;
    const sb_head_t *old = sb_head(slot);
    for (i = 0; i < NCHFX; i++) {
        sb_fx[i].seed = eng_fx[i].seed;
        sb_fx[i].fam = eng_fx[i].fam;
        sb_fx[i].on = eng_fx[i].on;
        __builtin_memcpy(sb_fx[i].k, eng_fx[i].k, NKNOB);
        sb_fx[i].rsv = FXC_MARK;          /* (its on kept as chosen: before 0.2.3 every circuit was on) */
    }
    sb_proj = proj;
    sb_proj.g = eng_global;
    sb_proj.octave = ui.octave;
    sb_proj.track = ui.track;
    __builtin_memset(&sb_h, 0, sizeof sb_h);
    if (old)                             /* a slot keeps its name */
        __builtin_memcpy(sb_h.name, old->name, sizeof sb_h.name);
    else
        g_name(sb_h.name, R_DRONE);
    sb_h.tempo = eng_global.tempo;
    sb_h.key = proj.key;
    sb_h.mode = proj.mode;
    sb_h.bars = (uint16_t)form_bars();
    song.magic = SONG_MAGIC;
    np = sb_parts(p, n);
    for (i = 1; i < np; i++) {
        sum = sb_sum((const uint8_t *)p[i], n[i], sum);
        sb_h.len += n[i];
    }
    sb_h.len += n[0];
    sb_h.sum = sum;
    sb_h.magic = SB_MAGIC;
    if (plat_data_erase(SB_BASE + (uint32_t)slot * SB_SLOT) || plat_data_erase(SB_BASE + (uint32_t)slot * SB_SLOT + 0x1000u))
        return -1;
    for (i = 0; i < np; i++) {           /* each part, cut where a sector's room ends */
        const uint8_t *b = (const uint8_t *)p[i];
        uint32_t left = n[i];
        while (left) {
            k = SB_USE - at % SB_USE;
            if (k > left)
                k = left;
            if (plat_data_write(sb_addr(slot, at), b, k))
                return -1;
            b += k;
            at += k;
            left -= k;
        }
    }
    return 0;
}

static int sb_read(int slot, void *dst, uint32_t at, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    while (n) {
        uint32_t k = SB_USE - at % SB_USE;
        const uint8_t *s = plat_data(sb_addr(slot, at));
        if (!s)
            return -1;
        if (k > n)
            k = n;
        __builtin_memcpy(d, s, k);
        d += k;
        at += k;
        n -= k;
    }
    return 0;
}

static int sb_check(int slot)            /* the song there whole: its sum read in place */
{
    const sb_head_t *h = sb_head(slot);
    uint32_t at = sizeof(sb_head_t), sum = 2166136261u;
    if (!h)
        return -1;
    while (at < h->len) {
        uint32_t k = SB_USE - at % SB_USE;
        const uint8_t *s = plat_data(sb_addr(slot, at));
        if (!s)
            return -1;
        if (k > h->len - at)
            k = h->len - at;
        sum = sb_sum(s, k, sum);
        at += k;
    }
    return sum == h->sum ? 0 : -1;
}

static int sb_load(int slot)
{
    const void *p[6];
    uint32_t n[6], np, i, at = 0, total = 0;
    int t;
    if (sb_check(slot))
        return -1;
    np = sb_parts(p, n);
    for (i = 0; i < np; i++)
        total += n[i];
    if (total - sizeof sb_fx == sb_head(slot)->len)   /* a song from before the circuits: the FX stay as they are */
        np--;
    else if (total != sb_head(slot)->len)   /* another firmware's songs: not these */
        return -1;
    for (i = 0; i < np; i++) {
        if (sb_read(slot, (void *)p[i], at, n[i]))
            return -1;
        at += n[i];
    }
    sb_proj.boots = proj.boots;
    __builtin_memcpy(sb_proj.fx, eng_fx, sizeof sb_proj.fx);
    proj = sb_proj;
    proj.magic = PROJ_MAGIC;
    if (np == 6)                         /* the song's circuits, made again from their dice */
        for (t = 0; t < NCHFX; t++)
            if (sb_fx[t].fam < NFXF) {
                fx_build(&eng_fx[t], t, sb_fx[t].fam, sb_fx[t].seed);
                eng_fx[t].on = sb_fx[t].on && sb_fx[t].rsv == FXC_MARK ? 1 : 0;
                __builtin_memcpy(eng_fx[t].k, sb_fx[t].k, NKNOB);
                eng_fx_new(t);
            }
    eng_global = proj.g;
    ui.octave = (int8_t)clamp(proj.octave, -2, 2);
    for (t = 0; t < NTRACK; t++)
        sound_apply(t);
    sg.playing = 0;
    sg.held = 0;
    song_dirty();
    ui.settings_at = plat_ms() | 1u;
    return 0;
}

static void sb_button(int save)
{
    char m[24];
    int rc = save ? sb_save(sb_slot) : sb_load(sb_slot);
    const sb_head_t *h = sb_head(sb_slot);
    m[0] = 0;
    int_text(sb_slot + 1, m);
    text_cat(m, " ");
    if (h) {
        char nm[13];
        __builtin_memcpy(nm, h->name, 12);
        nm[12] = 0;
        text_cat(m, nm);
    }
    if (rc)
        app_say(save ? "NOT SAVED" : "EMPTY", m);
    else
        app_say(save ? "SONG SAVED" : "SONG LOADED", m);
    ui.redraw = 1;
}

static void songbank_page(int32_t y)
{
    int k;
    for (k = 0; k < SB_N; k++) {
        int32_t yy = y + k * 13;
        const sb_head_t *h = sb_head(k);
        int sel = k == sb_slot;
        char t[24], nm[13];
        if (sel)
            cv_rect(1, yy - 1, 238, 13, TC);
        int_text(k + 1, t);
        cv_text(4, yy, &FONT_T, t, sel ? C_BG : C_FAINT);
        if (!h) {
            cv_text(20, yy, &FONT_T, "-", sel ? C_BG : C_FAINT);
            continue;
        }
        __builtin_memcpy(nm, h->name, 12);
        nm[12] = 0;
        cv_text(20, yy, &FONT_T, nm, sel ? C_BG : C_TXT);
        int_text(60 + h->tempo, t);
        text_cat(t, " BPM");
        cv_text(104, yy, &FONT_T, t, sel ? C_BG : C_MUTE);
        t[0] = 0;
        text_cat(t, KEY_NAME[h->key % 12u]);
        text_cat(t, " ");
        text_cat(t, MODE_NAME[h->mode % NMODE]);
        cv_text(160, yy, &FONT_T, t, sel ? C_BG : C_MUTE);
    }
    cv_text(4, y + 104, &FONT_T, "SAVE: KEEP SONG   EDIT: LOAD", C_MUTE);
}
