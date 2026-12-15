/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the groups that listen to the tracks beside them (the one before, the one after).
 *   GRANULAR  a roll is the kit's grains at once; once the track has rested in the group a moment (0.6 s, so turning
 *             ALGO past it writes nothing), a neighbour's sound is rendered (RESAMPLE) into the track's own user slot,
 *             always the same one while it is its own, and the sound is made again round a cloud of its grains. Not at
 *             power-on (no flash written then). The flash erase holds the sound for a moment.
 *   MUTABLE   live, the engine's NEAR (dsp/engine.c) moves it; here, every 8 bars while PLAY runs, it breeds with a
 *             neighbour (gen.h gen_cross): the sound before goes to the history (ALGO back undoes it). */

static uint32_t gran_due[NTRACK];        /* when a GRANULAR roll was asked (0: none) */

static void gran_ask(int t)
{
    if (app_booted && snd[t].role == R_GRANULAR)
        gran_due[t] = plat_ms() | 1u;
}

/* the neighbours that sound: awake, not GRANULAR themselves (grains of grains: no) */
static int near_list(int t, int *out, int granular_ok)
{
    int i, n = 0;
    for (i = -1; i <= 1; i += 2) {
        int o = t + i;
        if (o < 0 || o >= NTRACK || (masc_asleep >> o & 1u) || (!granular_ok && snd[o].role == R_GRANULAR))
            continue;
        out[n++] = o;
    }
    return n;
}

static int gran_roll(int t)
{
    int nb[2], n = near_list(t, nb, 0), k, from = -1, slot = -1;
    if (!n)
        return -1;
    g_rng = seed_for(t);
    for (k = 0; k < n && slot < 0; k++) {    /* one of them; the other when the first is silent */
        from = nb[(k + g_r(n)) % n];
        rs_force_slot = gran_slot[t];
        slot = resample(from);
        rs_force_slot = -1;
    }
    if (slot < 0)
        return -1;
    gran_slot[t] = (int8_t)slot;
    g_style = (uint8_t)(proj.style % NSTYLE);
    gen_granular(&snd[t], R_GRANULAR, seed_for(t), SMP_USER0 + slot);
    sound_apply(t);
    gran_from = (int8_t)from;
    if (t == ui.track)
        app_say("GRANULAR", MASCOT_NAME[from]);
    ui.redraw = 1;
    return from;
}

static void gran_tick(uint32_t now)
{
    int t;
    for (t = 0; t < NTRACK; t++)
        if (gran_due[t] && now - gran_due[t] > 600u) {
            gran_due[t] = 0;
            if (snd[t].role == R_GRANULAR && gran_roll(t) < 0 && t == ui.track)
                app_say("GRANULAR", "KIT GRAINS");
        }
}

/* MUTABLE: every 8 bars of PLAY, each MUTABLE track breeds with a neighbour */
static uint32_t mut_six0, mut_bar, mut_count;
static uint8_t mut_on;
static void mut_tick(void)
{
    uint32_t bar;
    int t;
    if (!running) {
        mut_on = 0;
        return;
    }
    if (!mut_on) {
        mut_on = 1;
        mut_six0 = six_n;
        mut_bar = 0;
    }
    bar = (six_n - mut_six0) / 16u;
    if (bar == mut_bar || bar % 8u)
        return;
    mut_bar = bar;
    for (t = 0; t < NTRACK; t++) {
        int nb[2], n;
        sound_t kept;
        if (snd[t].role != R_MUTABLE || (masc_asleep >> t & 1u) || !(n = near_list(t, nb, 1)))
            continue;
        kept = snd[t];
        g_rng = seed_for(t);
        if (!gen_cross(&snd[t], &snd[nb[g_r(n)]]))
            continue;
        {                                /* the sound before, to the history */
            sound_t child = snd[t];
            snd[t] = kept;
            hist_push(t);
            snd[t] = child;
        }
        sound_apply(t);
        mut_count++;
        masc[t].hit_until = plat_ms() + 400u;
        if (t == ui.track)
            say_sound("MUTATES");
        ui.redraw = 1;
    }
}
