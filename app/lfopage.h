/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: LFO (the LFO button). The track's sound in motion and as material:
 *   SELECT  the row: LFO 1, LFO 2, GRAIN
 *   K1..K4  LFO: SHAPE, RATE (free in Hz, or a length of the beat when on the tempo), FADE, RETRIG
 *           GRAIN: the first cloud of grains in the circuit: POS (where in the sample), DENSE, SCAN (how fast a slow
 *           ramp moves POS; - when nothing moves it), PITCH
 *   LFO     again: the LFO row picked goes on the tempo, or free
 *   REC     RESAMPLE: the sound into a user sample slot (as REC does when stopped; here while playing too)
 *   ALGO    forward: GRANULAR, the sound resampled and a new sound made around a cloud of grains from it; back: undo
 *   PRESET  forward: MOTION, new dice for the two LFOs and where they go, the sound's tone kept; back: undo
 * Part of app.c's unity build (after resample.h). */

static void say_sound(const char *what);
static const char *const LFO_ROW[3] = {"LFO 1", "LFO 2", "GRAIN"};
static const char *const LFO_DIV_NAME[NLDIV] = {"1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2", "1 BAR", "2 BARS",
                                                  "4 BARS"};
static const char *const LFO_K_NAME[3][NKNOB] = {{"SHAPE", "RATE", "FADE", "RETRIG"},
                                                 {"SHAPE", "RATE", "FADE", "RETRIG"},
                                                 {"POS", "DENSE", "SCAN", "PITCH"}};

/* the first GRAIN node of the track's circuit, -1 none */
static int lfo_grain(int t)
{
    int j;
    for (j = 0; j < NNODE; j++)
        if (snd[t].p.node[j].type == NT_GRAIN)
            return j;
    return -1;
}

/* a frequency as text: 0.02 Hz .. 1 kHz */
static void hz_text(float hz, char *b)
{
    char t[8];
    b[0] = 0;
    if (hz < 10.0f) {
        int32_t c = (int32_t)(hz * 100.0f + 0.5f);
        int_text(c / 100, b);
        text_cat(b, ".");
        t[0] = (char)('0' + (c / 10) % 10);
        t[1] = (char)('0' + c % 10);
        t[2] = 0;
        text_cat(b, t);
    } else
        int_text((int32_t)(hz + 0.5f), b);
    text_cat(b, "Hz");
}
/* a free LFO's rate: 0.02 .. 41 Hz (dsp/engine.c lfo_step) */
static void lfo_hz_text(uint8_t rate, char *b) { hz_text(0.02f * fm_exp2f((float)rate * (1.0f / 127.0f) * 11.0f), b); }

/* knob i of the row: its byte (0: nothing to turn), its value as text */
static uint8_t *lfo_kval(int i, char *txt)
{
    sound_t *s = &snd[ui.track];
    txt[0] = 0;
    if (ui.lforow < 2) {
        lfo_t *l = &s->p.lfo[ui.lforow];
        switch (i) {
        case 0: text_cat(txt, LFO_SHAPE[LFO_SHP(l->shape) % NLS]); return &l->shape;
        case 1:
            if (l->shape & LFO_SYNC)
                text_cat(txt, LFO_DIV_NAME[lfo_div(l->rate)]);
            else
                lfo_hz_text(l->rate, txt);
            return &l->rate;
        case 2:
            if (!l->fade)
                text_cat(txt, "OFF");
            else
                fmt_val(txt, F_TIME, l->fade);
            return &l->fade;
        default: text_cat(txt, l->retrig > 63u ? "ON" : "OFF"); return &l->retrig;
        }
    } else {
        int j = lfo_grain(ui.track);
        node_t *n;
        if (j < 0)
            return 0;
        n = &s->p.node[j];
        if (i == 2) {                    /* SCAN: the ramp that moves POS, when POS is a cable from a PHASOR */
            int k = n->src[1];
            if (k < SRC_NODE0 || k >= SRC_NODE0 + NNODE || s->p.node[k - SRC_NODE0].type != NT_PHASOR)
                return 0;
            hz_text(0.5f * fm_exp2f((float)s->p.node[k - SRC_NODE0].val[0] * (15.29f / 127.0f)), txt);   /* (IK_HZ) */
            return &s->p.node[k - SRC_NODE0].val[0];
        }
        {
            uint8_t *v = &n->val[i == 0 ? 1 : i == 1 ? 2 : 0];
            if (i == 3)                  /* PITCH: a ratio of the note, 8 octaves across (gen.h rv) */
                signed_text(((int32_t)*v - 64) * 96 / 127, txt), text_cat(txt, " st");
            else {
                int_text((int32_t)*v * 100 / 127, txt);
                text_cat(txt, "%");
            }
            return v;
        }
    }
}

static void lfo_knob(int i, int32_t e)
{
    char t[16];
    uint8_t *v = lfo_kval(i, t);
    if (!v) {
        app_say(LFO_K_NAME[ui.lforow][i], ui.lforow == 2 ? "NO GRAIN: ALGO MAKES ONE" : "");
        return;
    }
    if (ui.lforow < 2 && i == 0)         /* SHAPE: the next of six, the tempo bit kept */
        *v = (uint8_t)((*v & LFO_SYNC) | (uint8_t)((LFO_SHP(*v) + (e > 0 ? 1u : NLS - 1u)) % NLS));
    else if (ui.lforow < 2 && i == 3)
        *v = e > 0 ? 127 : 0;
    else if (ui.lforow < 2 && i == 1 && (snd[ui.track].p.lfo[ui.lforow].shape & LFO_SYNC)) {   /* a length a click */
        int d = clamp(lfo_div(*v) + (e > 0 ? 1 : -1), 0, NLDIV - 1);
        *v = (uint8_t)(d * 128 / NLDIV + 7);
    } else
        *v = (uint8_t)clamp((int32_t)*v + accel(e), 0, 127);
    lfo_kval(i, t);
    app_say(LFO_K_NAME[ui.lforow][i], t);
    sound_apply(ui.track);
}

/* LFO again: the row's LFO on the tempo or free, at about the speed it had */
static void lfo_sync_toggle(void)
{
    lfo_t *l;
    if (ui.lforow > 1) {
        app_say("GRAIN", "ALGO: GRANULAR  REC: RESAMPLE");
        return;
    }
    l = &snd[ui.track].p.lfo[ui.lforow];
    if (l->shape & LFO_SYNC) {
        float beats = LFO_DIV_BEATS[lfo_div(l->rate)];
        float hz = (float)(60u + eng_global.tempo) / 60.0f / beats, r = 0.0f;
        while (r < 127.0f && 0.02f * fm_exp2f(r * (1.0f / 127.0f) * 11.0f) < hz)
            r += 1.0f;
        l->shape = (uint8_t)LFO_SHP(l->shape);
        l->rate = (uint8_t)r;
        app_say(LFO_ROW[ui.lforow], "FREE");
    } else {
        l->shape |= LFO_SYNC;
        l->rate = (uint8_t)(3 * 128 / NLDIV + 7);   /* a beat */
        app_say(LFO_ROW[ui.lforow], "ON THE TEMPO");
    }
    sound_apply(ui.track);
}

static void lfo_resample(void)
{
    char m[24];
    int slot = resample(ui.track);
    if (slot < 0) {
        app_say("RESAMPLE", "NOTHING HEARD");
        return;
    }
    m[0] = 'U';
    m[1] = (char)('1' + slot);
    m[2] = ' ';
    m[3] = 0;
    text_cat(m, smp_tab[SMP_USER0 + slot].name);
    app_say("RESAMPLED", m);
}

/* ALGO forward: the sound resampled, then a new one around a cloud of grains from it */
static void lfo_granular(void)
{
    int t = ui.track, slot = resample(t);
    if (slot < 0) {
        app_say("GRANULAR", "NOTHING HEARD");
        return;
    }
    hist_push(t);
    g_style = (uint8_t)(proj.style % NSTYLE);
    gen_granular(&snd[t], proj.role[t], seed_for(t), SMP_USER0 + slot);
    sound_apply(t);
    ui.lforow = 2;
    say_sound("GRANULAR");
}

/* PRESET forward: new motion, the tone kept */
static void lfo_motion(void)
{
    int t = ui.track;
    hist_push(t);
    g_rng = seed_for(t);
    gen_motion(&snd[t]);
    sound_apply(t);
    say_sound("MOTION");
}

/* the page: the two LFOs drawn as they move, what each is set to, the cloud's sample */
static void lfo_page(int32_t y)
{
    const sound_t *s = &snd[ui.track];
    int i, j;
    char b[24];
    cv_rect(0, y, 240, 36, C_PANEL);
    for (i = 0; i < 2; i++) {
        const lfo_t *l = &s->p.lfo[i];
        int32_t x = 4 + i * 80, w = 72, cy = y + 13, lv;
        int sel = ui.lforow == i;
        cv_rect(x, y + 3, w, 20, C_BG);
        cv_rect(x, cy, w, 1, C_FAINT);
        lv = (int32_t)(eng_lfo(ui.track, i) * 9.0f);
        cv_rect(x + w - 6, cy - (lv > 0 ? lv : 0), 4, (lv > 0 ? lv : -lv) + 1, sel ? TC : C_MUTE);
        for (j = 0; j < w - 8; j++) {    /* its shape, one cycle */
            float ph = (float)j / (float)(w - 8), v;
            switch (LFO_SHP(l->shape)) {
            case LS_TRI: v = 1.0f - 4.0f * fm_fabsf(ph - 0.5f); break;
            case LS_SAW: v = 1.0f - 2.0f * ph; break;
            case LS_SQUARE: v = ph < 0.5f ? 1.0f : -1.0f; break;
            case LS_SH: v = (float)((int)(ph * 5.0f) * 37 % 9 - 4) / 4.0f; break;
            case LS_DRUNK: v = fm_sin_turns(ph * 0.5f) * 0.6f + fm_sin_turns(ph * 1.7f) * 0.3f; break;
            default: v = fm_sin_turns(ph); break;
            }
            cv_rect(x + 2 + j, cy - (int32_t)(v * 8.0f), 1, 1, sel ? TC : C_MUTE);
        }
        b[0] = 0;
        text_cat(b, i ? "L2 " : "L1 ");
        if (l->shape & LFO_SYNC)
            text_cat(b, LFO_DIV_NAME[lfo_div(l->rate)]);
        else {
            char h[12];
            lfo_hz_text(l->rate, h);
            text_cat(b, h);
        }
        cv_text(x, y + 24, &FONT_T, b, sel ? TC : C_MUTE);
        if (l->shape & LFO_SYNC)
            cv_text(x + w - 16, y + 24, &FONT_T, "BPM", sel ? TC : C_FAINT);
    }
    j = lfo_grain(ui.track);
    b[0] = 0;
    if (j < 0)
        text_cat(b, "NO GRAIN");
    else {
        const smp_t *sm = &smp_tab[s->p.node[j].rsv % SMP_MAX];
        if (s->p.node[j].rsv >= SMP_USER0) {
            char u[4] = "U1 ";
            u[1] = (char)('1' + s->p.node[j].rsv - SMP_USER0);
            text_cat(b, u);
        }
        text_cat(b, sm->len ? sm->name : "EMPTY");
    }
    cv_text(164, y + 3, &FONT_T, "GRAIN", ui.lforow == 2 ? TC : C_MUTE);
    cv_text(164, y + 14, &FONT_T, b, ui.lforow == 2 ? C_TXT : C_FAINT);
    cv_text(164, y + 25, &FONT_T, LFO_ROW[ui.lforow], C_MUTE);
}

/* the knobs under the page (app.c knobs()) */
static void lfo_knobs(int32_t y)
{
    int i;
    uint32_t now = plat_ms();
    for (i = 0; i < NKNOB; i++) {
        int32_t cx = 30 + i * 60;
        char t[16];
        int lit = ui.knob_lit == i && now - ui.knob_at < 400u;
        uint8_t *v = lfo_kval(i, t), k = 0;
        if (v)
            k = ui.lforow < 2 && i == 0 ? (uint8_t)(LFO_SHP(*v) * 127u / (NLS - 1u)) : *v;
        knob_draw(cx, y + 24, 20, k, 0, lit ? C_TXT : TC, v != 0, i, lit);
        text_c(cx, y + 48, &FONT_T, v ? LFO_K_NAME[ui.lforow][i] : "-", v ? C_MUTE : C_FAINT);
        if (v)
            text_c(cx, y + 60, &FONT_XS, t, lit ? TC : C_TXT);
    }
}
