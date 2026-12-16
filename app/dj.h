/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: DJ (SEQ a third time). Two songs of the SONG BANK mixed part by part: deck A is the song heard
 * (or a slot, ALGO), deck B a slot (PRESET). The crossfader (K1) hands the tracks one by one from A to B, on the beat,
 * each with a short dip: the DRONE first, then the LEAD, the GLITCH, the BEAT last; in the middle the two songs play
 * together. K2 nudges the tempo, K3 and K4 filter each deck (left a low pass, right a high pass), EDIT is SYNC (the
 * tempo follows the crossfader from A's to B's). Hold REC and turn SELECT: the scratch, over the last 0.74 s of the
 * master (dsp/bus.c keeps it in the echo's memory, so DJ has no echo).
 * Part of app.c's unity build, after songbank.h. */

static struct {
    uint8_t on, a, b;                    /* the decks: their slots (a 255: the song heard when DJ began) */
    uint8_t xf, nudge, filt_a, filt_b, sync;   /* the knobs */
    uint8_t deck[NTRACK], want[NTRACK];  /* each track: the deck it plays, the deck the crossfader wants */
    uint8_t ta, tb;                      /* the decks' tempos (global.tempo) */
    uint8_t song_on, drift, tempo;       /* what DJ put aside, given back after */
    uint8_t has_b, swaps;
    float dip[NTRACK];                   /* the swap's dip: 1 heard, 0 gone */
    uint32_t six;                        /* the 16th of the last swap */
} dj = {.a = 255, .nudge = 64, .filt_a = 64, .filt_b = 64};
static sound_t dj_snd[2][NTRACK];

/* the order the tracks cross in, by role: the bed first, the beat last */
static const uint8_t DJ_ORDER[NROLE] = {3, 2, 1, 0, 1, 1, 1, 2, 3, 2, 1, 0, 2, 2, 0, 1, 1, 1, 2};
/* BEAT GLITCH LEAD DRONE ACID RAVE KEYS VOX BREAKS EXPER MELODY NATURE GRANULAR MUTABLE DUNGEON 80S 90S INSTRUMENTS
 * STOCHASTIC */

static int dj_rank(int t)                /* 0..3: when track t crosses */
{
    int r = proj.role[t], i, n = 0;
    int mine = r < NROLE ? DJ_ORDER[r] * 4 + t : 16 + t;
    for (i = 0; i < NTRACK; i++) {
        int o = proj.role[i], his = o < NROLE ? DJ_ORDER[o] * 4 + i : 16 + i;
        if (his < mine)
            n++;
    }
    return n;
}

static int dj_read(int slot, sound_t *dst, uint8_t *tempo)   /* a slot's four sounds and its tempo */
{
    const sb_head_t *h;
    if (sb_check(slot) || !(h = sb_head(slot)))
        return -1;
    if (h->len != sizeof(sb_head_t) + SB_PROJ + sizeof(song_t) + sizeof snd + sizeof scene_snd &&
        h->len != sizeof(sb_head_t) + SB_PROJ + sizeof(song_t) + sizeof snd + sizeof scene_snd + sizeof sb_fx)
        return -1;
    *tempo = h->tempo;
    return sb_read(slot, dst, sizeof(sb_head_t) + SB_PROJ + sizeof(song_t), sizeof snd);
}

/* deck B's sound for track t: the one of the same role, else the same track */
static const sound_t *dj_match(int deck, int t)
{
    int i;
    for (i = 0; i < NTRACK; i++)
        if (dj_snd[deck][(t + i) % NTRACK].role == proj.role[t])
            return &dj_snd[deck][(t + i) % NTRACK];
    return &dj_snd[deck][t];
}

static void dj_say_deck(int d)
{
    char m[24];
    const sb_head_t *h;
    int slot = d ? dj.b : dj.a;
    m[0] = 0;
    if (slot == 255) {
        app_say("DECK A", "THE SONG HEARD");
        return;
    }
    int_text(slot + 1, m);
    text_cat(m, " ");
    if ((h = sb_head(slot)) != 0) {
        char nm[13];
        __builtin_memcpy(nm, h->name, 12);
        nm[12] = 0;
        text_cat(m, nm);
        app_say(d ? "DECK B" : "DECK A", m);
    } else
        app_say(d ? "DECK B EMPTY" : "DECK A EMPTY", m);
}

static void dj_load(int d, int slot)     /* a deck from the bank; what it plays now changes at once */
{
    uint8_t tempo;
    int t;
    if (slot == 255) {
        __builtin_memcpy(dj_snd[0], snd, sizeof snd);
        dj.ta = dj.tempo;
        dj.a = 255;
    } else {
        if (dj_read(slot, dj_snd[d], &tempo)) {
            if (d)
                dj.b = (uint8_t)slot, dj.has_b = 0;
            else
                dj.a = (uint8_t)slot;
            dj_say_deck(d);
            return;
        }
        if (d)
            dj.b = (uint8_t)slot, dj.tb = tempo, dj.has_b = 1;
        else
            dj.a = (uint8_t)slot, dj.ta = tempo;
    }
    for (t = 0; t < NTRACK; t++)
        if (dj.deck[t] == d) {
            snd[t] = *dj_match(d, t);
            sound_apply(t);
        }
    dj_say_deck(d);
}

static void dj_enter(void)
{
    int t;
    dj.on = 1;
    dj.song_on = song.on;
    dj.drift = song.drift;
    dj.tempo = eng_global.tempo;
    song.on = 0;                         /* the four tracks all heard, no song form, no drift */
    song.drift = 0;
    for (t = 0; t < NTRACK; t++) {
        dj.deck[t] = dj.want[t] = 0;
        dj.dip[t] = dj_gain[t] = 1.0f;
    }
    dj.xf = 0;
    dj.nudge = dj.filt_a = dj.filt_b = 64;
    dj_load(0, 255);
    dj.b = sb_slot;                      /* deck B: the slot picked on SONGS */
    dj.has_b = !dj_read(dj.b, dj_snd[1], &dj.tb);
    bus_dj(1);
}

static void dj_leave(void)               /* the mix stays as it is; the song form and the echo come back */
{
    int t;
    if (!dj.on)
        return;
    dj.on = 0;
    song.on = dj.song_on;
    song.drift = dj.drift;
    bus_dj(0);
    for (t = 0; t < NTRACK; t++) {
        eng_dj_filt[t] = 0.0f;
        if (dj_gain[t] != 1.0f) {
            dj_gain[t] = 1.0f;
            sound_apply(t);
        }
    }
}

static void dj_tick(void)
{
    int t, n_b = 0;
    float lv;
    if (!dj.on)
        return;
    /* the crossfader: how many tracks on B (with a little give either side) */
    for (t = 0; t < NTRACK; t++) {
        int at = 16 + dj_rank(t) * 26;   /* 16 42 68 94 */
        if (!dj.has_b)
            dj.want[t] = 0;
        else if (dj.xf >= at + 3)
            dj.want[t] = 1;
        else if (dj.xf + 3 <= at)
            dj.want[t] = 0;
    }
    /* the swaps: a dip, the sound changed on a beat (or now, stopped), back up */
    for (t = 0; t < NTRACK; t++) {
        float g = dj.dip[t];
        if (dj.want[t] != dj.deck[t]) {
            g -= 0.2f;
            if (g <= 0.0f) {
                g = 0.0f;
                if (!running || (six_n % 4u == 0u && six_n != dj.six)) {
                    dj.deck[t] = dj.want[t];
                    snd[t] = *dj_match(dj.deck[t], t);
                    dj.six = six_n;
                    dj.swaps++;
                }
            }
        } else if (g < 1.0f)
            g = g + 0.08f > 1.0f ? 1.0f : g + 0.08f;
        if (g != dj.dip[t]) {
            dj.dip[t] = g;
            dj_gain[t] = g;
            sound_apply(t);
        }
        n_b += dj.deck[t];
        lv = (float)((int)(dj.deck[t] ? dj.filt_b : dj.filt_a) - 64) * (1.0f / 63.0f);
        eng_dj_filt[t] = lv < -1.0f ? -1.0f : lv > 1.0f ? 1.0f : lv;
    }
    /* the tempo: A's, or (SYNC) from A's to B's along the crossfader; and the nudge */
    {
        int32_t base = dj.ta, tp;
        if (dj.sync > 63u && dj.has_b)
            base = dj.ta + ((int32_t)dj.tb - (int32_t)dj.ta) * (int32_t)dj.xf / 127;
        tp = clamp(base + ((int32_t)dj.nudge - 64) / 4, 0, 255);
        eng_global.tempo = (uint8_t)tp;
    }
    (void)n_b;
}

static int dj_on_b(void)
{
    int t, n = 0;
    for (t = 0; t < NTRACK; t++)
        n += dj.deck[t];
    return n;
}

static void dj_page(int32_t y)
{
    int t, d;
    char s[24];
    cv_rect(0, y, 240, 38, C_PANEL);
    for (d = 0; d < 2; d++) {            /* the decks */
        int32_t x = d ? 122 : 4;
        int slot = d ? dj.b : dj.a;
        const sb_head_t *h = slot == 255 ? 0 : sb_head(slot);
        uint16_t c = d ? C_PAULA : C_TXT;
        cv_text(x, y + 2, &FONT_T, d ? "B" : "A", c);
        if (slot == 255)
            s[0] = 0, text_cat(s, "NOW");
        else if (h) {
            __builtin_memcpy(s, h->name, 12);
            s[12] = 0;
        } else
            s[0] = 0, text_cat(s, "EMPTY");
        cv_text(x + 10, y + 2, &FONT_T, s, (slot == 255 || h) ? C_TXT : C_MUTE);
        s[0] = 0;
        int_text(60 + (d ? dj.tb : dj.ta), s);
        text_cat(s, " BPM");
        cv_text(x + 10, y + 11, &FONT_T, s, C_MUTE);
    }
    /* the crossfader, the tracks over it where they cross */
    cv_rect(4, y + 29, 232, 3, C_FAINT);
    for (t = 0; t < NTRACK; t++) {
        int32_t at = 4 + (16 + dj_rank(t) * 26) * 232 / 127;
        cv_rect(at - 4, y + 21, 8, 6, dj.deck[t] ? C_PAULA : TRACK_C[t]);
        if (dj.want[t] != dj.deck[t])
            cv_rect(at - 4, y + 27, 8, 1, C_TXT);
    }
    cv_rect(4 + (int32_t)dj.xf * 226 / 127, y + 27, 6, 7, C_TXT);
    if (dj.sync > 63u)
        cv_text(206, y + 11, &FONT_T, "SYNC", C_PAULA);
    if (bus_scratch_on())
        cv_text(196, y + 2, &FONT_T, "SCRATCH", C_PAULA);
}
