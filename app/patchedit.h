/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: PATCH (the ENV button), the circuit edited by hand, a box at a time, on its Pd canvas.
 *   SELECT  the box (empty places too: a new box goes there)
 *   ALGO    what it is (every object, Pd vanilla's included; - empties the place)
 *   PRESET  its kind: the sample it plays, biquad~'s filter, fexpr~'s formula
 *   K1..K3  its three inlets' numbers; K4 the cable into the inlet last turned (a box, the note, the gate...)
 *   ENV     held / free: a held box stays as it is when the dice roll or the sound mutates
 * A box changed by hand is held at once (its padlock shows); ENV lets it go again. The first change on the page puts
 * the sound in the history, so ALGO back on CIRCUIT undoes the editing.
 * The same page edits a channel's FX circuit (ENV on the FX page's INSERT or MASTER row): its boxes, the tape boxes
 * and inlet~ among them; nothing is held there (the dice make the whole circuit). Part of app.c's unity build. */
#pragma once

static struct {
    int8_t sel;                          /* the box */
    uint8_t inlet;                       /* the inlet K4 wires (the last K1..K3 turned) */
    uint8_t pushed, track;               /* the sound went into the history since the page opened (on this track) */
    int8_t fx;                           /* -1 the track's sound; 0..4 a channel's FX circuit */
} pe = {0, 0, 0, 0, -1};
static void fx_hist_push(int ch);
static node_t *pe_g(void) { return pe.fx >= 0 ? eng_fx[pe.fx].node : snd[ui.track].p.node; }
static int pe_held(int j) { return pe.fx < 0 && node_locked(&snd[ui.track].p, j); }
static void pe_apply(void)
{
    if (pe.fx >= 0)
        ui.settings_at = plat_ms() | 1u;  /* (the circuit is live: the project keeps it) */
    else
        sound_apply(ui.track);
}

static void pe_name(char *t, int j)
{
    char n[4];
    t[0] = 'N';
    t[1] = 0;
    int_text(j + 1, n);
    text_cat(t, n);
}

static void pe_src_name(char *t, uint8_t s)
{
    t[0] = 0;
    if (!s)
        text_cat(t, "NONE");
    else if (s < SRC_NODE0 + NNODE) {
        int j = s - SRC_NODE0;
        pe_name(t, j);
        text_cat(t, " ");
        text_cat(t, NODE_NAME[pe_g()[j].type % NNT]);
    } else if (s < NSRC)
        text_cat(t, NSRC_NAME[s - SRC_NOTE]);
}

/* about to change the box: the sound into the history (once), the box held */
static node_t *pe_touch(void)
{
    sound_t *s = &snd[ui.track];
    if (pe.fx >= 0) {
        if (!pe.pushed) {
            fx_hist_push(pe.fx);
            pe.pushed = 1;
        }
        return &eng_fx[pe.fx].node[pe.sel];
    }
    if (!pe.pushed || pe.track != ui.track) {
        hist_push(ui.track);
        pe.pushed = 1;
        pe.track = ui.track;
    }
    s->p.lock[pe.sel >> 3] |= (uint8_t)(1u << (pe.sel & 7));
    return &s->p.node[pe.sel];
}

/* the page on the sound (fx -1) or on a channel's FX circuit */
static void pe_enter_on(int fx)
{
    int j;
    page_go(PG_PATCH);
    pe.pushed = 0;
    pe.fx = (int8_t)fx;
    if (pe.sel < 0 || pe.sel >= NNODE || !pe_g()[pe.sel].type)
        for (pe.sel = 0, j = 0; j < NNODE; j++)
            if (pe_g()[j].type) {
                pe.sel = (int8_t)j;
                break;
            }
    app_say(fx >= 0 ? "FX PATCH" : "PATCH", fx >= 0 ? "SEL BOX  ALGO OBJECT  FX BACK" : "SEL BOX  ALGO OBJECT  ENV HOLD");
}
static void pe_enter(void) { pe_enter_on(-1); }

static void pe_say_box(const char *what)
{
    char t[24], n[12];
    const node_t *nd = &pe_g()[pe.sel];
    pe_name(t, pe.sel);
    text_cat(t, " ");
    text_cat(t, nd->type ? PD_OBJ[nd->type % NNT] : "EMPTY");
    if (pe_held(pe.sel)) {
        n[0] = 0;
        text_cat(n, " HELD");
        text_cat(t, n);
    }
    app_say(what, t);
}

static void pe_select(int32_t e)
{
    pe.sel = (int8_t)((pe.sel + (e > 0 ? 1 : NNODE - 1)) % NNODE);
    pe_say_box("BOX");
}

static int pe_first_smp(int from, int dir)
{
    int i, k;
    for (i = 1; i <= SMP_MAX; i++) {
        k = ((from + dir * i) % SMP_MAX + SMP_MAX) % SMP_MAX;
        if (smp_get((uint32_t)k))
            return k;
    }
    return 0;
}

static void pe_type(int32_t e)
{
    node_t *nd = pe_touch();
    int k, ty = (int)(((int32_t)nd->type + e) % (int32_t)NNT + (int32_t)NNT) % NNT;   /* a fast spin goes further */
    while (ty == NT_OUT || (pe.fx < 0 && node_tape(ty)))   /* the outlet stays where the dice put it; the tape
                                                            * boxes are an FX circuit's */
        ty = (ty + (e > 0 ? 1 : NNT - 1)) % NNT;
    if (!nd->type)                       /* a new box: its numbers in the middle */
        for (k = 0; k < 3; k++)
            nd->val[k] = 64;
    nd->type = (uint8_t)ty;
    for (k = 0; k < 3; k++)
        if (!NODE_KIND[ty][k])
            nd->src[k] = 0;
    nd->rsv = node_smp(ty) ? (uint8_t)pe_first_smp(-1, 1) : 0;
    if (!ty && pe.fx < 0)                /* emptied: nothing held there */
        snd[ui.track].p.lock[pe.sel >> 3] &= (uint8_t)~(1u << (pe.sel & 7));
    pe_apply();
    pe_say_box("OBJECT");
}

static void pe_kind(int32_t e)
{
    const node_t *cur = &pe_g()[pe.sel];
    char t[24];
    if (node_smp(cur->type)) {
        node_t *nd = pe_touch();
        const smp_t *sm;
        nd->rsv = (uint8_t)pe_first_smp(nd->rsv, e > 0 ? 1 : -1);
        sm = smp_get(nd->rsv);
        pe_apply();
        app_say("SAMPLE", sm ? sm->name : "NONE");
    } else if (node_kinds(cur->type)) {
        node_t *nd = pe_touch();
        int nk = node_kinds(nd->type);
        nd->rsv = (uint8_t)((nd->rsv + (e > 0 ? 1 : nk - 1)) % nk);
        pe_apply();
        (void)t;
        app_say(PD_OBJ[nd->type], kind_name(nd->type, nd->rsv));
    } else
        app_say("PRESET", "THIS BOX HAS NO KINDS");
}

static void pe_knob(int i, int32_t e)
{
    const node_t *cur = &pe_g()[pe.sel];
    char t[24];
    if (!cur->type) {
        app_say("EMPTY", "ALGO PUTS A BOX HERE");
        return;
    }
    if (i < 3) {
        node_t *nd;
        if (!NODE_KIND[cur->type][i]) {
            app_say(NODE_NAME[cur->type], "NO SUCH INLET");
            return;
        }
        nd = pe_touch();
        nd->val[i] = (uint8_t)clamp((int32_t)nd->val[i] + accel(e), 0, 127);
        pe.inlet = (uint8_t)i;
        if (pe.fx >= 0)
            pe_apply();
        fmt_val(t, node_fmt(NODE_KIND[nd->type][i], nd->src[i] != 0), nd->val[i]);
        app_say(NODE_IN[nd->type][i], t);
    } else {                             /* K4: the cable into the inlet last turned: none, a box, a signal */
        node_t *nd;
        int s, tries;
        if (!NODE_KIND[cur->type][pe.inlet]) {
            app_say("CABLE", "TURN K1..K3 FIRST");
            return;
        }
        nd = pe_touch();
        s = nd->src[pe.inlet];
        for (tries = 0; tries < NSRC; tries++) {   /* the next source there is: an empty place is skipped */
            s = (s + (e > 0 ? 1 : NSRC - 1)) % NSRC;
            if (s == SRC_IN && pe.fx < 0)  /* inlet~ is an FX circuit's */
                continue;
            if (!s || s >= SRC_NOTE || pe_g()[s - SRC_NODE0].type)
                break;
        }
        nd->src[pe.inlet] = (uint8_t)s;
        pe_apply();
        pe_src_name(t, (uint8_t)s);
        app_say(NODE_IN[nd->type][pe.inlet], t);
    }
}

static void pe_hold(void)
{
    sound_t *s = &snd[ui.track];
    if (pe.fx >= 0) {
        app_say("FX PATCH", "NOTHING IS HELD HERE");
        return;
    }
    if (!s->p.node[pe.sel].type) {
        app_say("EMPTY", "NOTHING TO HOLD");
        return;
    }
    s->p.lock[pe.sel >> 3] ^= (uint8_t)(1u << (pe.sel & 7));
    sound_apply(ui.track);
    pe_say_box(node_locked(&s->p, pe.sel) ? "HELD" : "FREE");
}

/* the canvas, smaller, and under it the box picked: what it is, its inlets (K1..K3) and the cable K4 sets */
static void pe_draw(void)
{
    const node_t *nd = &pe_g()[pe.sel];
    char t[32], v[16];
    int k, held = pe_held(pe.sel);
    uint32_t now = plat_ms();
    pd_h = 74;
    pd_sel = pe.sel;
    if (pe.fx >= 0) {                    /* an FX circuit: drawn as a patch with only its boxes */
        static patch_t fp;
        __builtin_memcpy(fp.node, eng_fx[pe.fx].node, sizeof fp.node);
        pd_fx = pe.fx;
        pd_draw(pe.fx < NTRACK ? pe.fx : ui.track, &fp, TC);
        pd_fx = -1;
    } else
        pd_draw(ui.track, &eng_patch[ui.track], TC);
    pd_h = PD_H;
    pd_sel = -1;
    cv_rect(0, 98, 240, 33, C_PANEL);
    pe_name(t, pe.sel);
    text_cat(t, "  ");
    text_cat(t, nd->type ? PD_OBJ[nd->type % NNT] : "(EMPTY: ALGO)");
    if (node_smp(nd->type)) {
        const smp_t *sm = smp_get(nd->rsv);
        text_cat(t, " ");
        text_cat(t, sm ? sm->name : "-");
    } else if (nd->type == NT_BIQUAD || nd->type == NT_FEXPR) {
        static const char *const BQ[NBIQ] = {"lp", "hp", "bp", "notch", "peak", "ap"};
        if (nd->type == NT_BIQUAD)
            text_cat(t, " "), text_cat(t, BQ[nd->rsv % NBIQ]);
        else
            v[0] = ' ', v[1] = 'f', int_text(nd->rsv % NFEXPR + 1, v + 2), text_cat(t, v);
    } else if (node_kinds(nd->type)) {   /* maps~, lfnoise~: the kind's name, short and low */
        int q;
        const char *kn = kind_name(nd->type, nd->rsv);
        for (q = 0; q < 6 && kn[q]; q++)
            v[q + 1] = (char)(kn[q] + 32);
        v[0] = ' ';
        v[q + 1] = 0;
        text_cat(t, v);
    }
    pd_text(4, 98, t, C_TXT);            /* (the Pd font: lower case, the ~) */
    if (pe.fx >= 0)
        cv_text(236 - text_w(&FONT_T, FX_CH_NAME(pe.fx)), 98, &FONT_T, FX_CH_NAME(pe.fx), C_MUTE);
    else
        cv_text(236 - text_w(&FONT_T, held ? "HELD" : "FREE"), 98, &FONT_T, held ? "HELD" : "FREE",
                held ? C_PAULA : C_MUTE);
    for (k = 0; k < 4; k++) {
        int32_t x = k * 60;
        int lit = ui.knob_lit == k && now - ui.knob_at < 400u;
        t[0] = 'K';
        t[1] = (char)('1' + k);
        t[2] = 0;
        cv_text(x + 2, 110, &FONT_T, t, C_FAINT);
        if (!nd->type)
            continue;
        if (k < 3) {
            uint8_t kind = NODE_KIND[nd->type][k];
            if (!kind)
                continue;
            cv_text(x + 14, 110, &FONT_T, NODE_IN[nd->type][k], lit || pe.inlet == k ? C_TXT : C_MUTE);
            fmt_val(v, node_fmt(kind, nd->src[k] != 0), nd->val[k]);
            if (nd->src[k]) {            /* a cable in: where from, then the number that scales it */
                pe_src_name(t, nd->src[k]);
                t[6] = 0;
                text_cat(t, " ");
                text_cat(t, v);
                cv_text(x + 2, 120, &FONT_T, t, TC);
            } else
                cv_text(x + 2, 120, &FONT_T, v, C_TXT);
        } else {
            cv_text(x + 14, 110, &FONT_T, "CABLE", lit ? C_TXT : C_MUTE);
            if (NODE_KIND[nd->type][pe.inlet]) {
                t[0] = 0;
                text_cat(t, NODE_IN[nd->type][pe.inlet]);
                t[6] = 0;
                cv_text(x + 2, 120, &FONT_T, t, C_MUTE);
            }
        }
    }
}
