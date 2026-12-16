/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the dice for the FX circuits (patch.h chfx_t, docs/FX_CIRCUITS.md). A circuit is built from a
 * family (the old fixed FX live on as families; the tape boxes give the wild ones), sometimes with a motion
 * (a slow sine, the beat, the level) on one of its inlets, and always ends in mix~ (inlet~ and the effect, on knob
 * 4) into outlet~. The four knobs (r k1 .. r k4) are wired to what matters in it. MUTATE moves its numbers, swaps a
 * box for a kin, moves a cable; EVOLVE-like (a stronger mutation) is a roll of the same family.
 * Uses gen.h's dice (g_u, g_r, g_in, g_p) and its knob helpers (hzv, rv, msv, octv). */
#pragma once

enum { FXF_SLAP, FXF_COMB, FXF_CRUSH, FXF_RING, FXF_CHORUS, FXF_PHASER, FXF_REVERSE, FXF_SHATTER, FXF_GLITCH,
       FXF_MELT, FXF_FREAK, FXF_WAH, FXF_DIRT, FXF_SHIFT,
       FXF_RINGZ, FXF_DRIFT, FXF_CHAOS,  /* (0.2.2) SuperCollider's manner: ringz~, lfnoise~, maps~ */
       NFXF };
#define NFXF_0 14                        /* the families before 0.2.2 (a second effect's draw: songs made again alike) */
static const char *const FXF_NAME[NFXF] = {"SLAP", "COMB", "CRUSH", "RING", "CHORUS", "PHASER", "REVERSE",
                                           "SHATTER", "GLITCH", "MELT", "FREAK", "WAH", "DIRT", "SHIFT",
                                           "RINGZ", "DRIFT", "CHAOS"};
/* FX in two kinds, as the sounds: Pure Data's usual effects for the Pd groups, the wild ones (the tape boxes) and SC's
 * for SC's groups (sound.h role_sc_own) and the Pd groups that let them in (recipe_t.scfx). MASTER: the usual ones */
static int fx_is_sc(int fam)
{
    return (fam >= FXF_REVERSE && fam <= FXF_FREAK) || fam >= FXF_RINGZ;
}
static const uint8_t FX_NORMAL[9] = {FXF_SLAP, FXF_COMB, FXF_CRUSH, FXF_RING, FXF_CHORUS, FXF_PHASER, FXF_WAH,
                                     FXF_DIRT, FXF_SHIFT};
static const uint8_t FX_SC[8] = {FXF_REVERSE, FXF_SHATTER, FXF_GLITCH, FXF_MELT, FXF_FREAK, FXF_RINGZ, FXF_DRIFT,
                                 FXF_CHAOS};
#define FXC_MARK 0x23                    /* chfx_t.rsv: made under 0.2.3, its on meant (before: every one on) */
static uint8_t g_fxsc = 1;               /* the roll may use the SC kind (fx_roll's sc; 1: as built, a song's) */
/* the old fixed FX (a sound's FX slot, a recipe's FX weights) and the family each became */
static const uint8_t FX_TO_FXF[NFX] = {FXF_DIRT, FXF_SLAP, FXF_COMB, FXF_CRUSH, FXF_GLITCH, FXF_RING, FXF_MELT,
                                       FXF_CHORUS, FXF_PHASER};
/* what the four knobs do in each family (k4: the mix, always) */
static const char *const FXF_K[NFXF][3] = {{"TIME", "FDBK", "-"}, {"PITCH", "RING", "-"}, {"BITS", "RATE", "-"},
    {"FREQ", "-", "-"}, {"SPEED", "DEPTH", "-"}, {"SPEED", "FDBK", "-"}, {"LENGTH", "CHANCE", "-"},
    {"RANGE", "OFTEN", "-"}, {"CHANCE", "SIZE", "-"}, {"WOW", "LOSS", "-"}, {"WILD 1", "WILD 2", "-"},
    {"CUTOFF", "RESO", "-"}, {"DRIVE", "BIAS", "-"}, {"SHIFT", "-", "-"}, {"PITCH", "COLOR", "-"},
    {"SPEED", "RESO", "-"}, {"RATE", "DEPTH", "-"}};
#define FX_CH_NAME(i) ((i) == FX_MASTER ? "MASTER" : (i) == 0 ? "TRACK 1" : (i) == 1 ? "TRACK 2" : (i) == 2 ? "TRACK 3" : "TRACK 4")

typedef struct { chfx_t *f; int n; } fb_t;
static int fx_add(fb_t *b, int type, int s0, int v0, int s1, int v1, int s2, int v2)
{
    node_t *nd;
    if (b->n >= NNODE - 2)               /* two kept: the mix and the outlet */
        return 0;
    nd = &b->f->node[b->n];
    nd->type = (uint8_t)type;
    nd->src[0] = (uint8_t)s0;
    nd->val[0] = (uint8_t)g_clamp(v0, 0, 127);
    nd->src[1] = (uint8_t)s1;
    nd->val[1] = (uint8_t)g_clamp(v1, 0, 127);
    nd->src[2] = (uint8_t)s2;
    nd->val[2] = (uint8_t)g_clamp(v2, 0, 127);
    nd->rsv = 0;
    return NS(b->n++);
}
/* a frequency the knob kn sweeps: lo Hz and oct octaves over it (mtof~ on the knob) */
static int fx_hz(fb_t *b, int kn, float lo, float oct)
{
    return fx_add(b, NT_PITCH, SRC_M1 + kn, 64, 0, hzv(lo), 0, octv(oct));
}
/* something that moves: a slow sine, the beat's gate, the level, the sound's LFO (0: none) */
static int fx_motion(fb_t *b, int master)
{
    switch (g_r(master ? 2 : 4)) {
    case 0: return fx_add(b, NT_SINE, 0, hzv(0.05f + g_f() * 1.5f), 0, 0, 0, 0);
    case 1: return fx_add(b, NT_SLEW, SRC_GATE, 64, 0, msv(0.01f), 0, msv(0.15f));
    case 2: return SRC_ENV1;
    default: return SRC_LFO1;
    }
}

/* one family's effect on the signal s; the effect's output as a source (0 if there was no room) */
static int fx_family(fb_t *b, int fam, int s, int master)
{
    int a, m;
    switch (fam) {
    case FXF_SLAP:                       /* a short echo that wobbles: vd~ on k1, its feedback k2, darkened */
        a = fx_add(b, NT_VD, s, 64, SRC_M1, msv(0.045f), SRC_M2, g_in(70, 110));
        return fx_add(b, NT_LOP, a, 64, 0, hzv(1500.0f + g_f() * 5000.0f), 0, 0);
    case FXF_COMB:                       /* a tuned comb (delread~ on a pitch), its pitch k1, ring k2 */
        m = fx_hz(b, 0, 60.0f + g_f() * 200.0f, 3.0f);
        return fx_add(b, NT_DELAY, s, 64, m, 64, SRC_M2, g_in(90, 122));
    case FXF_CRUSH:                      /* bits k1, rate k2 */
        m = fx_hz(b, 1, 900.0f + g_f() * 2000.0f, 3.5f);
        return fx_add(b, NT_CRUSH, s, 64, SRC_M1, 64, m, 64);
    case FXF_RING:                       /* a sine's frequency on k1 times the signal */
        m = fx_hz(b, 0, 30.0f + g_f() * 300.0f, 5.0f);
        a = fx_add(b, NT_SINE, m, 64, 0, 0, 0, g_in(0, 50));
        return fx_add(b, NT_MUL, s, 64, a, 96, 0, 0);
    case FXF_CHORUS:                     /* vd~ swayed by a slow sine: speed k1, depth k2 */
        m = fx_hz(b, 0, 0.1f, 5.0f);
        a = fx_add(b, NT_SINE, m, 64, 0, 0, 0, 0);
        a = fx_add(b, NT_MUL, a, 64, SRC_M2, 80, 0, 0);
        a = fx_add(b, NT_ADD, a, 32, 0, 96, 0, 0);
        return fx_add(b, NT_VD, s, 64, a, msv(0.012f), 0, g_in(64, 80));
    case FXF_PHASER:                     /* four allpasses swept by a slow sine (speed k1), their feedback k2 */
        m = fx_hz(b, 0, 0.05f, 5.0f);
        a = fx_add(b, NT_SINE, m, 64, 0, 0, 0, 0);
        a = fx_add(b, NT_PITCH, a, 64, 0, hzv(300.0f + g_f() * 500.0f), 0, octv(2.0f));
        return fx_add(b, NT_ALLPASS, s, 64, a, 64, SRC_M2, g_in(80, 115));
    case FXF_REVERSE:                    /* chunks backwards: length k1, chance k2 */
        return fx_add(b, NT_REVERSE, s, 64, SRC_M1, 64, SRC_M2, 64);
    case FXF_SHATTER:                    /* a pitch that jumps: range k1, how often k2 (on the beat's multiples) */
        m = fx_add(b, NT_MUL, SRC_NOTE, 64, SRC_M2, g_in(70, 127), 0, 0);
        return fx_add(b, NT_SHATTER, s, 64, SRC_M1, 64, m, rv(1.0f + (float)g_r(4)));
    case FXF_GLITCH:                     /* rolls, freezes, stops: chance k1, size k2 */
        a = fx_add(b, NT_GLITCH, s, 64, SRC_M1, 64, SRC_M2, 64);
        if (g_p(0.4f))
            a = fx_add(b, NT_CRUSH, a, 64, 0, g_in(40, 80), 0, hzv(4000.0f + g_f() * 8000.0f));
        return a;
    case FXF_MELT:                       /* a melting tape: wow k1, loss k2 */
        a = fx_add(b, NT_MELT, s, 64, SRC_M1, 64, SRC_M2, 64);
        if (g_p(0.35f))
            a = fx_add(b, NT_TANH, a, 64, 0, g_in(40, 100), 0, 0);
        return a;
    case FXF_FREAK: {                    /* two or three tape boxes in a row, their knobs shared */
        static const uint8_t T[4] = {NT_REVERSE, NT_SHATTER, NT_GLITCH, NT_MELT};
        int k, nk = master ? 2 : 2 + g_r(2), last = -1;
        a = s;
        for (k = 0; k < nk; k++) {
            int t = T[g_r(4)], r;
            if (t == last)
                t = T[(g_r(3) + 1 + (last - NT_REVERSE)) % 4];
            last = t;
            r = t == NT_SHATTER ? fx_add(b, NT_MUL, SRC_NOTE, 64, SRC_M2, g_in(60, 127), 0, 0) : 0;
            a = g_or(fx_add(b, t, a, 64, SRC_M1 + (k & 1), g_in(48, 80), t == NT_SHATTER ? r : SRC_M2 - (k & 1),
                            t == NT_SHATTER ? rv(1.0f + (float)g_r(4)) : g_in(48, 80)), a);
        }
        return a;
    }
    case FXF_WAH:                        /* a singing ladder its cutoff on k1, moved by something */
        m = fx_motion(b, master);
        a = fx_add(b, NT_ADD, SRC_M1, 64, m, g_in(70, 96), 0, 0);
        a = fx_add(b, NT_PITCH, a, 64, 0, hzv(200.0f + g_f() * 300.0f), 0, octv(4.5f));
        return fx_add(b, NT_BOB, s, 64, a, 64, SRC_M2, 64);
    case FXF_DIRT:                       /* folds and tanh: drive k1, bias k2 */
        a = fx_add(b, NT_FOLD, s, 64, SRC_M1, 64, SRC_M2, 64);
        return fx_add(b, NT_TANH, a, 64, 0, g_in(30, 80), 0, 0);
    case FXF_RINGZ:                      /* two resonators the signal strikes, a fifth or an octave apart: pitch k1,
                                          * between them k2 */
        m = fx_hz(b, 0, 80.0f + g_f() * 300.0f, 4.0f);
        a = fx_add(b, NT_RINGZ, s, g_in(14, 30), m, 64, 0, msv(0.08f + g_f() * 0.6f));
        {
            int r2 = fx_add(b, NT_RINGZ, s, g_in(14, 30), m, rv(g_p(0.5f) ? 1.5f : 2.0f), 0, msv(0.05f + g_f() * 0.4f));
            return r2 ? fx_add(b, NT_MIX, a, 64, r2, 64, SRC_M2, 64) : a;
        }
    case FXF_DRIFT: {                    /* a resonant filter wandering on lfnoise~'s curves: speed k1, reso k2 */
        node_t *nd;
        m = fx_hz(b, 0, 0.1f, 5.0f);
        a = fx_add(b, NT_LFNOISE, m, 64, 0, g_in(80, 127), 0, 0);
        if (a && (nd = &b->f->node[a - SRC_NODE0]) != 0)
            nd->rsv = 2;                 /* (CURVES) */
        a = fx_add(b, NT_PITCH, a, 64, 0, hzv(300.0f + g_f() * 1200.0f), 0, octv(2.0f + g_f()));
        return fx_add(b, NT_VCF, s, 64, a, 64, SRC_M2, 64);
    }
    case FXF_CHAOS: {                    /* a chaotic tremolo: a map clocked at k1, smoothed, deep as k2 */
        node_t *nd;
        m = fx_hz(b, 0, 2.0f, 5.0f);
        a = fx_add(b, NT_MAPS, m, 64, 0, g_in(0, 127), 0, g_in(0, 127));
        if (a && (nd = &b->f->node[a - SRC_NODE0]) != 0)
            nd->rsv = (uint8_t)g_r(NMAPS);
        a = fx_add(b, NT_SLEW, a, 64, 0, msv(0.004f), 0, msv(0.02f));
        a = fx_add(b, NT_MUL, a, 64, SRC_M2, 96, 0, 0);
        a = fx_add(b, NT_ADD, a, 48, 0, 120, 0, 0);
        return fx_add(b, NT_MUL, s, 64, a, 96, 0, 0);
    }
    default:                             /* SHIFT: every partial moved the same Hz (k1), a barber pole when slow */
        m = fx_hz(b, 0, 2.0f, 8.0f);
        return fx_add(b, NT_FSHIFT, s, 64, m, 64, 0, g_in(30, 98));
    }
}

/* a family for channel ch, of the kind g_fxsc allows: SC's (now and then a usual one) or the usual ones only; the
 * style leans it; MASTER: a usual one, mild */
static int fx_pick(int ch, int style)
{
    static const uint8_t MILD[6] = {FXF_CRUSH, FXF_WAH, FXF_PHASER, FXF_CHORUS, FXF_SLAP, FXF_SHIFT};
    if (ch == FX_MASTER)
        return MILD[g_r(6)];
    if (g_fxsc && g_p(0.8f))
        switch (style) {
        case ST_RAVE: case ST_JUNGLE: case ST_TECHNO:
            return g_p(0.6f) ? (int)(uint8_t[]){FXF_GLITCH, FXF_SHATTER, FXF_REVERSE, FXF_CHAOS}[g_r(4)] : FX_SC[g_r(8)];
        case ST_AMBIENT: case ST_ORGANIC:
            return g_p(0.65f) ? (int)(uint8_t[]){FXF_MELT, FXF_REVERSE, FXF_RINGZ, FXF_DRIFT}[g_r(4)] : FX_SC[g_r(8)];
        default: return FX_SC[g_r(8)];
        }
    switch (style) {
    case ST_TECHNO: return g_p(0.6f) ? (int)(uint8_t[]){FXF_WAH, FXF_CRUSH, FXF_SLAP, FXF_PHASER}[g_r(4)] : FX_NORMAL[g_r(9)];
    case ST_RAVE: case ST_JUNGLE: return g_p(0.6f) ? (int)(uint8_t[]){FXF_DIRT, FXF_CRUSH, FXF_RING, FXF_SLAP}[g_r(4)] : FX_NORMAL[g_r(9)];
    case ST_AMBIENT: case ST_ORGANIC: return g_p(0.65f) ? (int)(uint8_t[]){FXF_CHORUS, FXF_SHIFT, FXF_PHASER, FXF_SLAP}[g_r(4)] : FX_NORMAL[g_r(9)];
    case ST_HAPPY: return g_p(0.6f) ? (int)(uint8_t[]){FXF_CHORUS, FXF_PHASER, FXF_SLAP, FXF_WAH}[g_r(4)] : FX_NORMAL[g_r(9)];
    default: return FX_NORMAL[g_r(9)];
    }
}

/* the circuit made again from fam, with seed */
#define FX_BUDGET 120                    /* a circuit's most cost (NODE_COST's units, the boxes' inlets counted) */
static void fx_build(chfx_t *f, int ch, int fam, uint32_t seed)
{
    fb_t b;
    int w, mx, k, again;
    uint32_t keep = g_rng;
    for (again = 0; again < 2; again++) {   /* too dear with a second effect: made again without it */
        int second;
        g_rng = seed ? seed : 0x2545F491u;
        __builtin_memset(f->node, 0, sizeof f->node);
        b.f = f;
        b.n = 0;
        w = fx_family(&b, fam, SRC_IN, ch == FX_MASTER);
        second = g_r(NFXF_0);
        if (!g_fxsc && fx_is_sc(second))   /* (the usual kind only: one of those instead) */
            second = FX_NORMAL[second % 9];
        if (g_p(0.3f) && !again && fam != FXF_FREAK && ch != FX_MASTER && b.n < NNODE - 6)   /* now and then a
                                                                                            * second effect after */
            w = g_or(fx_family(&b, second == FXF_FREAK ? FXF_DIRT : second, w, 0), w);
        if (graph_cost(f->node) <= FX_BUDGET - 30)   /* (room for the mix and the outlet) */
            break;
    }
    if (!w)
        w = SRC_IN;
    mx = fx_add(&b, NT_MIX, SRC_IN, 64, w, 64, SRC_M4, 64);   /* dry .. wet on k4 */
    b.n = b.n < NNODE - 1 ? b.n : NNODE - 2;
    f->node[b.n].type = NT_OUT;
    f->node[b.n].src[0] = (uint8_t)(mx ? mx : w);
    f->node[b.n].val[0] = 64;
    f->node[b.n].val[2] = 64;
    f->fam = (uint8_t)fam;
    f->seed = seed;
    f->muts = 0;
    f->on = 0;                           /* (0.2.3: a circuit plays only when the player turns it on) */
    f->rsv = FXC_MARK;
    for (k = 0; k < NKNOB - 1; k++)      /* the knobs somewhere in the middle; the mix: wet, MASTER: less */
        f->k[k] = (uint8_t)g_in(40, 90);
    f->k[3] = (uint8_t)(ch == FX_MASTER ? g_in(25, 55) : g_in(55, 100));
    {
        const char *nm = FXF_NAME[fam];
        for (k = 0; k < 11 && nm[k]; k++)
            f->name[k] = nm[k];
        f->name[k++] = ' ';
        if (k < 11)
            f->name[k++] = (char)('A' + (seed >> 3) % 26u);
        f->name[k < 12 ? k : 11] = 0;
    }
    g_rng = keep;
}

/* a new circuit for channel ch; sc: SC's kind allowed (its track's group: app.c fx_sc_ok) */
static void fx_roll(chfx_t *f, int ch, int style, uint32_t seed, int sc)
{
    uint32_t keep = g_rng;
    g_rng = seed | 1u;
    g_fxsc = (uint8_t)(sc != 0);
    {
        int fam = fx_pick(ch, style);
        g_rng = keep;
        fx_build(f, ch, fam, seed * 2654435761u + 0x9E37u);
    }
    g_fxsc = 1;
}

/* MUTATE: its numbers moved (amt 1 a little .. 4 a lot), a box swapped for a kin, a cable moved; the inlet~, the
 * mix and the outlet stay */
static void fx_mutate(chfx_t *f, int amt, uint32_t seed)
{
    static const uint8_t KIN[][4] = {{NT_REVERSE, NT_GLITCH, NT_SHATTER, NT_MELT}, {NT_LOP, NT_HIP, NT_BOB, NT_VCF},
                                     {NT_TANH, NT_FOLD, NT_WRAP, NT_CRUSH}, {NT_DELAY, NT_VD, NT_DELAY, NT_VD}};
    uint32_t keep = g_rng;
    int j, k, n = 0, last = -1;
    g_rng = seed | 1u;
    for (j = 0; j < NNODE; j++)
        if (f->node[j].type) {
            n++;
            if (f->node[j].type == NT_MIX && f->node[j].src[0] == SRC_IN)
                last = j;
        }
    for (j = 0; j < NNODE; j++) {
        node_t *nd = &f->node[j];
        if (!nd->type || nd->type == NT_OUT || j == last)
            continue;
        for (k = 0; k < 3; k++)
            if (NODE_KIND[nd->type][k] && g_p(0.25f * (float)amt)) {
                int v = (int)nd->val[k] + g_in(-6 * amt, 6 * amt);
                nd->val[k] = (uint8_t)g_clamp(v, 0, 127);
            }
        if (g_p(0.06f * (float)amt)) {   /* a box for a kin with the same inlets */
            int r, c;
            for (r = 0; r < 4; r++)
                for (c = 0; c < 4; c++)
                    if (KIN[r][c] == nd->type) {
                        int t = KIN[r][g_r(4)];
                        if (NODE_KIND[t][0] == NODE_KIND[nd->type][0] && NODE_KIND[t][1] == NODE_KIND[nd->type][1]
                            && NODE_KIND[t][2] == NODE_KIND[nd->type][2])
                            nd->type = (uint8_t)t;
                        r = c = 4;
                    }
        }
        if (g_p(0.04f * (float)amt)) {   /* a parameter inlet takes another knob or a motion */
            k = 1 + g_r(2);
            if (NODE_KIND[nd->type][k] == IK_UNI || NODE_KIND[nd->type][k] == IK_LIN)
                nd->src[k] = (uint8_t)(g_p(0.6f) ? SRC_M1 + g_r(3) : g_p(0.5f) ? SRC_ENV1 : SRC_LFO1);
        }
    }
    f->muts = (uint8_t)(f->muts < 255 ? f->muts + 1 : 255);
    (void)n;
    g_rng = keep;
}

/* a circuit's sanity (tests, a file from outside): sources in range, the cost within the budget (and some room
 * for boxes put in by hand) */
static int fx_ok(const chfx_t *f)
{
    int j, k, outs = 0;
    for (j = 0; j < NNODE; j++) {
        const node_t *nd = &f->node[j];
        if (nd->type >= NNT)
            return 0;
        outs += nd->type == NT_OUT;
        for (k = 0; k < 3; k++)
            if (nd->src[k] >= NSRC)
                return 0;
    }
    return outs > 0 && graph_cost(f->node) <= FX_BUDGET + 40;
}
