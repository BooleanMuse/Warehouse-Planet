/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: SONG (the SEQ button). A song is four SCENES and a FORM that walks them.
 *
 * A scene is AUTO until captured: then it is how the four tracks played when SAVE was pressed on it (their sounds,
 * LEVEL, LIFE, VARY, PAN and SPACE sends). An AUTO scene is derived from the tracks' roles, as ambient pieces grow:
 *   A INTRO  the drone and a far lead          B RISE   the glitch comes in, the beat half there
 *   C PEAK   everyone                          D BREAK  the beat gone, the glitch alone in a bigger space
 * The FORM is a list of sections (a scene, a number of bars), made up by the machine (PRESET: another form, ALGO: a
 * change to it) from a few shapes of how ambient and IDM pieces move. PLAY with SONG on walks it, bar by bar, round
 * and round; each change of scene fades over TRANS bars, and on entering a section DRIFT may mutate a sound a little,
 * so the piece never quite repeats.
 * Everything here runs in the main loop; the render only reads song_life (and the engine its send scales). The song
 * (form, knobs, captured scenes) is kept in the flash: OBJ_SONG and two objects for the captured sounds. */

#define NSCENE 4
#define NSECT 16
#define SONG_MAGIC 0x33474E53u           /* "SNG3": 24 nodes */
static const char *const SCENE_NAME[NSCENE] = {"INTRO", "RISE", "PEAK", "BREAK"};
static const uint16_t SCENE_C[NSCENE] = {RGB(70, 215, 255), RGB(255, 228, 40), RGB(255, 70, 170), RGB(170, 120, 255)};
static const uint8_t SCENE_H[NSCENE] = {1, 2, 4, 3};   /* how high a section stands in the form strip */

typedef struct {
    uint8_t level[NTRACK], life[NTRACK], vary[NTRACK], pan[NTRACK], se[NTRACK], ss[NTRACK];
} scene_mix_t;
typedef struct {
    uint32_t magic;
    uint8_t n, len, trans, drift;        /* sections; LENGTH (0 short .. 2 long), TRANS bars, DRIFT */
    uint8_t on, captured, rsv[2];        /* SONG on; a bit per captured scene */
    uint8_t sc[NSECT], bars[NSECT];
    scene_mix_t mix[NSCENE];
} song_t;
typedef struct {
    uint32_t magic, used;
    sound_t s[2 * NTRACK];               /* two scenes' sounds */
} scnobj_t;
_Static_assert(sizeof(scnobj_t) <= PLAT_STORE_MAX, "two scenes fit an object");
_Static_assert(sizeof(song_t) <= PLAT_STORE_MAX, "the song fits an object");

static song_t song, song_prev;
static sound_t scene_snd[NSCENE][NTRACK] PLAT_POOL;
static struct {
    uint8_t cursor, sect, playing;       /* the scene SELECT points at; the section heard; walking the form */
    uint32_t six0, enter_six;            /* 16ths: the song's start, the section's start */
    uint16_t loops;
    uint8_t held;                        /* EDIT: one scene held, the form paused */
    /* the fade: from where it was to the scene's targets */
    float g0[NTRACK], g1[NTRACK], l0[NTRACK], l1[NTRACK], s0[NTRACK], s1[NTRACK];
    uint8_t m0[6][NTRACK], m1[6][NTRACK], fade_mix;
    uint32_t save_at;
} sg;

/* the AUTO scenes, by role: a gain and a LIFE scale, and the SPACE sends' scale */
static const uint8_t AUTO_G[NSCENE][NROLE] = {{0, 0, 70, 100, 0, 0, 80, 0, 0, 60, 60, 100, 80, 0, 100, 50, 0, 70, 60},
                                              {55, 75, 90, 90, 70, 75, 90, 70, 60, 80, 90, 90, 90, 70, 90, 80, 75, 90, 80},
                                              {100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100},
                                              {0, 85, 55, 100, 45, 40, 70, 90, 0, 100, 60, 100, 100, 70, 100, 50, 40, 60, 100}};
static const uint8_t AUTO_L[NSCENE][NROLE] = {{0, 0, 45, 100, 0, 0, 50, 0, 0, 40, 50, 100, 60, 0, 90, 40, 0, 50, 40},
                                              {60, 70, 90, 100, 80, 80, 90, 70, 60, 80, 90, 90, 80, 80, 90, 80, 80, 90, 80},
                                              {100, 110, 100, 100, 100, 100, 100, 110, 100, 110, 100, 100, 110, 110, 100, 100, 100, 100, 110},
                                              {0, 130, 40, 100, 50, 50, 70, 120, 0, 120, 45, 100, 120, 110, 100, 50, 40, 45, 120}};
static const uint8_t AUTO_S[NSCENE] = {110, 100, 80, 150};

static uint8_t *mix_field(int f, int t)  /* a captured scene's fields, where they live while playing */
{
    switch (f) {
    case 0: return &proj.level[t];
    case 1: return &proj.life[t];
    case 2: return &proj.vary[t];
    case 3: return &proj.pan[t];
    case 4: return &eng_global.send_echo[t];
    default: return &eng_global.send_space[t];
    }
}
static void mix_take(scene_mix_t *m)
{
    int t, f;
    for (f = 0; f < 6; f++)
        for (t = 0; t < NTRACK; t++)
            (&m->level[0])[f * NTRACK + t] = *mix_field(f, t);
}

/* ------------------------------------------------------------------ form --- */
/* shapes of a piece, in scenes (0..3) and bars at LENGTH 1 */
#define NSHAPE 6
static const char *const SHAPES[NSHAPE] = {"A8B8C16D8C16B8A8", "A8B8C8B8D8B8C16A8", "A16B16D8B16A16",
                                           "B8C8D4C8D4C16A8",  "A8A8B8D16C16D8A16", "A16B8C8B8C16D16A8"};
static void form_make(void)
{
    const char *s = SHAPES[g_r(NSHAPE)];
    int n = 0;
    while (*s && n < NSECT) {
        int b = 0;
        song.sc[n] = (uint8_t)(*s++ - 'A');
        while (*s >= '0' && *s <= '9')
            b = b * 10 + (*s++ - '0');
        if (g_p(0.25f))                  /* a section longer or shorter than the shape says */
            b = g_p(0.5f) ? b * 2 : b / 2;
        song.bars[n++] = (uint8_t)g_clamp(b, 4, 32);
    }
    song.n = (uint8_t)n;
}
static void form_mutate(void)
{
    int i = g_r(song.n), what = g_r(4);
    if (what == 0)
        song.sc[i] = (uint8_t)g_r(NSCENE);
    else if (what == 1)
        song.bars[i] = (uint8_t)g_clamp(song.bars[i] * (g_p(0.5f) ? 2 : 1) / (g_p(0.5f) ? 2 : 1), 4, 32);
    else if (what == 2 && song.n < NSECT) {   /* a section doubled */
        int k;
        for (k = song.n; k > i; k--) {
            song.sc[k] = song.sc[k - 1];
            song.bars[k] = song.bars[k - 1];
        }
        song.n++;
    } else if (song.n > 3) {             /* or one taken out */
        int k;
        for (k = i; k < song.n - 1; k++) {
            song.sc[k] = song.sc[k + 1];
            song.bars[k] = song.bars[k + 1];
        }
        song.n--;
    }
}
static uint32_t sect_bars(int i)         /* LENGTH: half, as made, double */
{
    uint32_t b = song.bars[i];
    return song.len == 0 ? (b + 1u) / 2u : song.len == 2 ? b * 2u : b;
}
static uint32_t form_bars(void)
{
    uint32_t b = 0;
    int i;
    for (i = 0; i < song.n; i++)
        b += sect_bars(i);
    return b ? b : 1u;
}

/* ----------------------------------------------------------------- store --- */
static scnobj_t scn_buf;
static void song_save(void)
{
    int o, k;
    song.magic = SONG_MAGIC;
    plat_store_save(OBJ_SONG, &song, sizeof song);
    for (o = 0; o < 2; o++) {
        scn_buf.magic = SONG_MAGIC;
        scn_buf.used = (song.captured >> (2 * o)) & 3u;
        for (k = 0; k < 2; k++)
            __builtin_memcpy(&scn_buf.s[k * NTRACK], scene_snd[2 * o + k], sizeof scene_snd[0]);
        plat_store_save(OBJ_SCN0 + o, &scn_buf, sizeof scn_buf);
    }
}
static void song_load(void)
{
    int o, k;
    if (plat_store_load(OBJ_SONG, &song, sizeof song) != (int)sizeof song || song.magic != SONG_MAGIC ||
        song.n < 1 || song.n > NSECT) {
        __builtin_memset(&song, 0, sizeof song);
        song.len = 1;
        song.trans = 2;
        song.drift = 48;
        song.on = 127;
        form_make();
        return;
    }
    for (o = 0; o < 2; o++)
        if (plat_store_load(OBJ_SCN0 + o, &scn_buf, sizeof scn_buf) == (int)sizeof scn_buf &&
            scn_buf.magic == SONG_MAGIC)
            for (k = 0; k < 2; k++)
                __builtin_memcpy(scene_snd[2 * o + k], &scn_buf.s[k * NTRACK], sizeof scene_snd[0]);
        else
            song.captured &= (uint8_t)~(3u << (2 * o));
}
static void song_dirty(void) { sg.save_at = plat_ms() | 1u; }

/* ---------------------------------------------------------------- scenes --- */
/* go to a scene: its sounds now (they start at their next round), its mix faded over TRANS bars */
#define SONG_FLOOR 0.5f                  /* the AUTO form shapes a track's level and life, never below half: a track goes
                                         * quiet only when put to sleep by hand (track_sleep) */

static void scene_enter(int sc)
{
    int t, f;
    uint32_t now6 = six_n;
    vid_scene(sc);                       /* VIDEO: a program change */
    for (t = 0; t < NTRACK; t++) {
        int role = proj.role[t] % NROLE;
        sg.g0[t] = song_gain[t];
        sg.l0[t] = song_life[t];
        sg.s0[t] = eng_send_scale[t];
        if (song.captured >> sc & 1u) {
            sg.g1[t] = sg.l1[t] = sg.s1[t] = 1.0f;
            snd[t] = scene_snd[sc][t];
            sound_apply(t);
        } else {
            sg.g1[t] = (float)AUTO_G[sc][role] * 0.01f;
            sg.l1[t] = (float)AUTO_L[sc][role] * 0.01f;
            sg.s1[t] = (float)AUTO_S[sc] * 0.01f;
        }
        sg.g1[t] = sg.g1[t] > SONG_FLOOR ? sg.g1[t] : SONG_FLOOR;
        sg.l1[t] = sg.l1[t] > SONG_FLOOR ? sg.l1[t] : SONG_FLOOR;
    }
    sg.fade_mix = (uint8_t)((song.captured >> sc & 1u) != 0u);
    if (sg.fade_mix)
        for (f = 0; f < 6; f++)
            for (t = 0; t < NTRACK; t++) {
                sg.m0[f][t] = *mix_field(f, t);
                sg.m1[f][t] = (&song.mix[sc].level[0])[f * NTRACK + t];
            }
    sg.enter_six = now6;
}
static void scene_fade(void)
{
    uint32_t span = 16u * (song.trans ? song.trans : 0u), done = six_n - sg.enter_six;
    float k = span ? (float)(done < span ? done : span) / (float)span : 1.0f;
    int t, f;
    for (t = 0; t < NTRACK; t++) {
        float g = sg.g0[t] + (sg.g1[t] - sg.g0[t]) * k;
        song_life[t] = sg.l0[t] + (sg.l1[t] - sg.l0[t]) * k;
        eng_send_scale[t] = sg.s0[t] + (sg.s1[t] - sg.s0[t]) * k;
        if (g != song_gain[t]) {
            song_gain[t] = g;
            sound_apply(t);
        }
    }
    if (sg.fade_mix) {
        for (f = 0; f < 6; f++)
            for (t = 0; t < NTRACK; t++)
                *mix_field(f, t) = (uint8_t)((float)sg.m0[f][t] + ((float)sg.m1[f][t] - (float)sg.m0[f][t]) * k);
        if (k >= 1.0f)
            sg.fade_mix = 0;
        for (t = 0; t < NTRACK; t++)
            sound_apply(t);
    }
}
static void song_neutral(void)           /* SONG off or stopped: every track as the mix says */
{
    int t;
    for (t = 0; t < NTRACK; t++) {
        song_life[t] = 1.0f;
        eng_send_scale[t] = 1.0f;
        if (song_gain[t] != 1.0f) {
            song_gain[t] = 1.0f;
            sound_apply(t);
        }
    }
}

/* HOME + a track's key (the first four white keys, F G A B): it falls asleep (silent, its mascot dozing) until the
 * same again wakes it, a little changed (a sleeping pattern gets a new one). Only by hand: nothing else puts one to
 * sleep while PLAY runs. */
static void track_sleep(int t)
{
    if (!(masc_asleep >> t & 1u)) {
        masc_asleep |= (uint8_t)(1u << t);
        sound_apply(t);
        app_say(MASCOT_NAME[t], "SLEEPS");
        ui.redraw = 1;
        return;
    }
    masc_asleep &= (uint8_t)~(1u << t);
    gen_mutate(&snd[t], 1);
    if (!snd[t].life.trig || snd[t].life.prob < 40u)
        sound_life(&snd[t]);
    sound_apply(t);
    masc[t].quiet_since = plat_ms();
    masc[t].awake_until = plat_ms() + 12000u;
    masc[t].hit_until = plat_ms() + 400u;
    app_say(MASCOT_NAME[t], running ? "AWAKE" : "AWAKE: PLAY");
    ui.redraw = 1;
}

/* EVOLVE (the SONG page's third knob): while PLAY runs, every 8 bars a track that is playing may change a little
 * (its circuit mutates; now and then a new pattern), SONG on or off */
static uint32_t ev_bar, ev_count;
static uint8_t ev_on;                    /* PLAY without SONG: the bar count started */
static void evolve_tick(void)
{
    uint32_t bar = (six_n - sg.six0) / 16u;
    int t, n = 0, pick[NTRACK];
    if (bar == ev_bar || bar == 0u || bar % 8u)
        return;
    ev_bar = bar;
    if (!g_p((float)song.drift * (1.0f / 127.0f)))
        return;
    for (t = 0; t < NTRACK; t++)
        if (eng_meter(t) > 20u || song_gain[t] > 0.3f)
            pick[n++] = t;
    if (!n)
        return;
    t = pick[g_r(n)];
    if (song.on && (song.captured >> song.sc[sg.sect % NSECT] & 1u))
        return;                          /* a scene kept by hand stays as kept */
    gen_mutate(&snd[t], 1);
    ev_count++;
    if (g_p(0.3f))
        sound_life(&snd[t]);
    sound_apply(t);
    masc[t].hit_until = plat_ms() + 250u;
    ui.redraw = 1;
}

/* where the form is, in the main loop: a new section entered, the fade moved on */
static void song_tick(void)
{
    uint32_t bar, b = 0, total;
    int i, t;
    if (sg.save_at && plat_ms() - sg.save_at > 3000u) {
        sg.save_at = 0;
        song_save();
    }
    if (run_start)                       /* PLAY asked, the render not there yet */
        return;
    if (running && !song.on) {           /* PLAY without SONG: it still evolves */
        if (!sg.six0 || !ev_on) {
            sg.six0 = six_n;
            ev_on = 1;
        }
        evolve_tick();
    } else if (!running)
        ev_on = 0;
    if (!running || !song.on) {
        if (sg.playing) {
            sg.playing = 0;
            song_neutral();
        }
        return;
    }
    if (!sg.playing) {                   /* PLAY: from the top */
        sg.playing = 1;
        ev_on = 0;
        sg.loops = 0;
        sg.six0 = six_n;
        sg.sect = 0xFF;
    }
    if (sg.held) {
        scene_fade();
        return;
    }
    total = form_bars();
    bar = (six_n - sg.six0) / 16u;
    if (bar / total != sg.loops)
        sg.loops = (uint16_t)(bar / total);
    bar %= total;
    for (i = 0; i < song.n; i++) {
        if (bar < b + sect_bars(i))
            break;
        b += sect_bars(i);
    }
    if (i >= song.n)
        i = song.n - 1;
    if (i != sg.sect) {
        sg.sect = (uint8_t)i;
        if (sg.loops || i)               /* DRIFT: a sound moves a little as the piece goes on */
            for (t = 0; t < NTRACK; t++)
                if (g_p((float)song.drift * (1.0f / 254.0f)) && !(song.captured >> song.sc[i] & 1u)) {
                    gen_mutate(&snd[t], 1);
                    sound_apply(t);
                }
        scene_enter(song.sc[i]);
        ui.redraw = 1;
    }
    evolve_tick();
    scene_fade();
}

/* ----------------------------------------------------------------- input --- */
static void song_capture(void)
{
    int sc = sg.cursor;
    if (song.captured >> sc & 1u) {      /* again: back to AUTO */
        song.captured &= (uint8_t)~(1u << sc);
        app_say(SCENE_NAME[sc], "AUTO");
    } else {
        int t;
        for (t = 0; t < NTRACK; t++)
            scene_snd[sc][t] = snd[t];
        mix_take(&song.mix[sc]);
        song.captured |= (uint8_t)(1u << sc);
        app_say(SCENE_NAME[sc], "CAPTURED");
    }
    song_dirty();
}
static void song_hold(void)              /* EDIT: the scene at the cursor, held (again: the form walks on) */
{
    if (sg.held && sg.held - 1u == sg.cursor) {
        sg.held = 0;
        sg.sect = 0xFF;
        app_say("FORM", "WALKS ON");
    } else {
        sg.held = (uint8_t)(sg.cursor + 1u);
        scene_enter(sg.cursor);
        app_say(SCENE_NAME[sg.cursor], "HELD");
    }
}
static void song_new_form(int32_t e)
{
    if (e > 0) {
        song_prev = song;
        form_make();
        app_say("FORM", "NEW");
    } else {
        song_t keep = song;
        if (song_prev.n) {
            song.n = song_prev.n;
            __builtin_memcpy(song.sc, song_prev.sc, sizeof song.sc);
            __builtin_memcpy(song.bars, song_prev.bars, sizeof song.bars);
            song_prev = keep;
            app_say("FORM", "BEFORE");
        }
    }
    sg.sect = 0xFF;
    song_dirty();
}
static void song_mutate_form(void)
{
    song_prev = song;
    form_mutate();
    sg.sect = 0xFF;
    app_say("FORM", "CHANGED");
    song_dirty();
}

/* ------------------------------------------------------------------ draw --- */
static void song_page(int32_t y)
{
    int i, t;
    uint32_t total = form_bars(), x = 4, bar = 0;
    char s[24];
    cv_rect(0, y, 240, 38, C_PANEL);
    for (i = 0; i < NSCENE; i++) {       /* the scenes */
        int32_t cx = 4 + i * 59;
        int cur = sg.cursor == i, heard = sg.playing && song.sc[sg.sect % NSECT] == i && !sg.held;
        int held = sg.held == i + 1;
        uint16_t c = SCENE_C[i];
        cv_rect(cx, y + 2, 56, 17, cur ? c : C_BG);
        s[0] = (char)('A' + i);
        s[1] = 0;
        cv_text(cx + 3, y + 4, &FONT_T, s, cur ? C_BG : c);
        cv_text(cx + 12, y + 4, &FONT_T, SCENE_NAME[i], cur ? C_BG : (heard || held) ? C_TXT : C_MUTE);
        for (t = 0; t < NTRACK; t++) {   /* the tracks it plays */
            int on = song.captured >> i & 1u ? song.mix[i].life[t] > 0 && song.mix[i].level[t] > 0
                                             : AUTO_G[i][proj.role[t] % NROLE] > 0;
            cv_rect(cx + 3 + t * 6, y + 15, 4, 2, on ? TRACK_C[t] : C_FAINT);
        }
        if (song.captured >> i & 1u)
            cv_rect(cx + 50, y + 15, 3, 2, cur ? C_BG : C_TXT);
        if (heard || held)
            cv_rect(cx, y + 19, 56, 1, held ? C_PAULA : C_TXT);
    }
    /* the form: a block a section, as wide as its bars, as high as its scene stands */
    for (i = 0; i < song.n; i++) {
        uint32_t w = sect_bars(i) * 232u / total, h = SCENE_H[song.sc[i] % NSCENE] * 3u + 2u;
        int now = sg.playing && sg.sect == i;
        if (w < 2u)
            w = 2u;
        cv_rect((int32_t)x, y + 36 - (int32_t)h, (int32_t)w - 1, (int32_t)h, now ? C_TXT : SCENE_C[song.sc[i] % NSCENE]);
        x += w;
        bar += sect_bars(i);
    }
    if (sg.playing) {                    /* the playhead */
        uint32_t b = ((six_n - sg.six0) / 16u) % total;
        cv_rect(4 + (int32_t)(b * 232u / total), y + 21, 1, 16, C_PAULA);
    }
    (void)bar;
}
static void song_status(char *s)         /* the header's line on SONG */
{
    uint32_t total = form_bars();
    s[0] = 0;
    if (!song.on)
        text_cat(s, "SONG OFF");
    else if (sg.playing) {
        int_text((int32_t)(((six_n - sg.six0) / 16u) % total + 1u), s);
        text_cat(s, "/");
        {
            char n[8];
            int_text((int32_t)total, n);
            text_cat(s, n);
        }
        text_cat(s, " BARS");
    } else {
        int_text((int32_t)total, s);
        text_cat(s, " BARS");
    }
}
