/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: the companion's files (fm1-base docs/COMPANION.md; the Warehouser Companion app, companion/). A computer
 * or a phone lists them, reads them and sends them back:
 *   the store's objects (app.h APP_FILE_OBJS): project.wprj, bank1..4.wbank, song.wform, scenes1..2.wscn
 *   then these (APP_FILES), in this order:
 *     track1..4.wsnd    the sound each track plays now (a sound_t); written while playing too: heard at once
 *     recipes.wrcp      the dice's recipes (gen.h recipes_t), kept in the data area
 *     song1..8.wsong    the SONG BANK's songs (songbank.h), as the bank keeps them, its sum checked
 *     sample1..8.wsmp   the user's sample slots (dsp/smp.h: smp_head_t then signed 8-bit frames)
 *     mascot1..4.wsp    the tracks' mascots (WSP, tools/make_art.py), the built-in one when empty
 * Main loop only (the platform calls these where it reads the USB). Part of app.c's unity build. */

_Static_assert(sizeof(sound_t) == 368, "APP_COMPANION_EXTRAS tells the sound's size");
_Static_assert(sizeof(bankobj_t) <= APP_FILE_OBJ_MAX && sizeof(scn_buf) <= APP_FILE_OBJ_MAX &&
                   sizeof(project_t) <= APP_FILE_OBJ_MAX && sizeof(song) <= APP_FILE_OBJ_MAX,
               "a store object fits a write's buffer");

enum { CF_TRACK0 = 0, CF_RCP = CF_TRACK0 + NTRACK, CF_SONG0, CF_SMP0 = CF_SONG0 + SB_N, CF_MASC0 = CF_SMP0 + SMP_USER,
       CF_N = CF_MASC0 + NTRACK };

static const plat_file_t RCP_FILE = {0xF5000u, 0xF6000u, 0x1000u};   /* XDATA1, after the song bank (0xE5000..0xF4FFF) */
_Static_assert(SB_BASE + SB_N * SB_SLOT <= 0xF5000u, "the recipes after the song bank");

static void rcp_load(void)
{
    int n = plat_file_size(&RCP_FILE);
    __builtin_memset(&g_rcps, 0, sizeof g_rcps);
    if (n <= 0 || n > (int)sizeof g_rcps || plat_file_read(&RCP_FILE, 0, &g_rcps, (uint32_t)n) ||
        !rcp_upgrade(&g_rcps, (uint32_t)n))   /* (a file of eighteen roles: STOCHASTIC's added, off) */
        __builtin_memset(&g_rcps, 0, sizeof g_rcps);
}
/* the recipes written from here (SC let into a group: HOME on MIX), as the computer would write them */
static uint32_t rcp_crc32(const uint8_t *p, uint32_t n)   /* zlib's CRC-32 */
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        int k;
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static int rcp_save(void)
{
    uint32_t n = sizeof g_rcps;
    if (plat_file_begin(&RCP_FILE, n) || plat_file_write(&RCP_FILE, 0, &g_rcps, n) ||
        plat_file_commit(&RCP_FILE, n, rcp_crc32((const uint8_t *)&g_rcps, n)))
        return -1;
    return 0;
}
static int rcp_count(void)               /* the roles a recipe steers */
{
    int r, n = 0;
    for (r = 0; r < NROLE; r++)
        n += g_rcps.magic == RCP_MAGIC && g_rcps.r[r].on;
    return n;
}

static char cf_names[CF_N][16];        /* (the platform keeps each name's pointer) */
static char *cf_name;
static sound_t cf_snd;                   /* a track's sound as it comes */
static uint8_t cf_open = 0xFF;           /* the file being written */

static void cf_numbered(const char *a, int k, const char *ext)
{
    char d[4];
    cf_name[0] = 0;
    text_cat(cf_name, a);
    int_text(k + 1, d);
    text_cat(cf_name, d);
    text_cat(cf_name, ext);
}

static uint32_t smp_slot_addr(int k) { return SMP_SLOT0 + (uint32_t)k * SMP_SLOT_BYTES; }
static uint32_t smp_file_size(int k)
{
    const smp_head_t *h = (const smp_head_t *)plat_data(smp_slot_addr(k));
    if (!h || h->magic != SMP_MAGIC || h->len > SMP_USER_FRAMES)
        return 0;
    return (uint32_t)sizeof(smp_head_t) + h->len;
}
static uint32_t masc_addr(int t) { return MASCOT_SLOT0 + (uint32_t)t * SPR_MAX_BYTES; }
static uint32_t masc_size(int t)
{
    spr_t s;
    const uint8_t *d = plat_data(masc_addr(t));
    if (!d || spr_open(&s, d, SPR_MAX_BYTES))
        return 0;
    return 40u + 12u * s.ntags + (uint32_t)s.nframes * s.w * s.h / 2u;
}
static uint32_t sb_file_size(int k)
{
    const sb_head_t *h = sb_head(k);
    return h && !sb_check(k) ? h->len : 0;
}

int app_file(uint32_t i, plat_file_info_t *f)
{
    if (i >= CF_N)
        return -1;
    cf_name = cf_names[i];
    f->flags = PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE;
    if (i < CF_RCP) {
        cf_numbered("track", (int)i, ".wsnd");
        f->kind = PLAT_FK_PRESET;
        f->flags = PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_PLAYING;
        f->size = f->room = sizeof(sound_t);
    } else if (i == CF_RCP) {
        __builtin_memcpy(cf_name, "recipes.wrcp", 13);
        f->kind = PLAT_FK_SETTINGS;
        f->size = plat_file_size(&RCP_FILE) > 0 ? (uint32_t)plat_file_size(&RCP_FILE) : 0u;
        f->room = RCP_FILE.n - PLAT_FILE_HEAD;
    } else if (i < CF_SMP0) {
        cf_numbered("song", (int)i - CF_SONG0, ".wsong");
        f->kind = PLAT_FK_PROJECT;
        f->size = sb_file_size((int)i - CF_SONG0);
        f->room = 2u * SB_USE;
    } else if (i < CF_MASC0) {
        cf_numbered("sample", (int)i - CF_SMP0, ".wsmp");
        f->kind = PLAT_FK_SAMPLE;
        f->size = smp_file_size((int)i - CF_SMP0);
        f->room = SMP_SLOT_BYTES;
    } else {
        cf_numbered("mascot", (int)i - CF_MASC0, ".wsp");
        f->kind = PLAT_FK_OTHER;
        f->size = masc_size((int)i - CF_MASC0);
        f->room = SPR_MAX_BYTES;
    }
    f->name = cf_name;
    return 0;
}

int app_file_read(uint32_t i, uint32_t off, uint8_t *dst, uint32_t n)
{
    const uint8_t *s;
    if (i < CF_RCP) {
        if (off + n > sizeof(sound_t))
            return -1;
        __builtin_memcpy(dst, (const uint8_t *)&snd[i] + off, n);
        return 0;
    }
    if (i == CF_RCP)
        return plat_file_read(&RCP_FILE, off, dst, n);
    if (i < CF_SMP0)
        return off + n <= sb_file_size((int)i - CF_SONG0) ? sb_read((int)i - CF_SONG0, dst, off, n) : -1;
    if (i < CF_MASC0) {
        if (off + n > smp_file_size((int)i - CF_SMP0) || !(s = plat_data(smp_slot_addr((int)i - CF_SMP0) + off)))
            return -1;
    } else if (i < CF_N) {
        if (off + n > masc_size((int)i - CF_MASC0) || !(s = plat_data(masc_addr((int)i - CF_MASC0) + off)))
            return -1;
    } else
        return -1;
    __builtin_memcpy(dst, s, n);
    return 0;
}

/* the sectors of a slot in the data area, erased whole (the sound stops a moment for each) */
static int cf_erase(uint32_t a, uint32_t n)
{
    uint32_t k;
    for (k = 0; k < n; k += 0x1000u)
        if (plat_data_erase(a + k))
            return -1;
    return 0;
}

int app_file_begin(uint32_t i, uint32_t size)
{
    cf_open = 0xFF;
    if (i < CF_RCP) {
        if (size != sizeof(sound_t))
            return -1;
    } else if (i == CF_RCP) {
        if ((size != sizeof(recipes_t) && size != RCP_SIZE7) || plat_file_begin(&RCP_FILE, size))
            return -1;
    } else if (i < CF_SMP0) {
        if (size < sizeof(sb_head_t) || size > 2u * SB_USE ||
            cf_erase(SB_BASE + (i - CF_SONG0) * SB_SLOT, SB_SLOT))
            return -1;
    } else if (i < CF_MASC0) {
        if (size < sizeof(smp_head_t) || size > SMP_SLOT_BYTES || cf_erase(smp_slot_addr((int)i - CF_SMP0), SMP_SLOT_BYTES))
            return -1;
    } else if (i < CF_N) {
        if (size < 40u || size > SPR_MAX_BYTES || cf_erase(masc_addr((int)i - CF_MASC0), SPR_MAX_BYTES))
            return -1;
    } else
        return -1;
    cf_open = (uint8_t)i;
    return 0;
}

int app_file_write(uint32_t i, uint32_t off, const uint8_t *src, uint32_t n)
{
    if (i != cf_open)
        return -1;
    if (i < CF_RCP) {
        if (off + n > sizeof(sound_t))
            return -1;
        __builtin_memcpy((uint8_t *)&cf_snd + off, src, n);
        return 0;
    }
    if (i == CF_RCP)
        return plat_file_write(&RCP_FILE, off, src, n);
    if (i < CF_SMP0) {                   /* a song: cut where a sector's room ends (songbank.h) */
        int k = (int)i - CF_SONG0;
        while (n) {
            uint32_t m = SB_USE - off % SB_USE;
            if (m > n)
                m = n;
            if (off + m > 2u * SB_USE || plat_data_write(sb_addr(k, off), src, m))
                return -1;
            src += m;
            off += m;
            n -= m;
        }
        return 0;
    }
    if (i < CF_MASC0)
        return off + n <= SMP_SLOT_BYTES ? plat_data_write(smp_slot_addr((int)i - CF_SMP0) + off, src, n) : -1;
    return off + n <= SPR_MAX_BYTES ? plat_data_write(masc_addr((int)i - CF_MASC0) + off, src, n) : -1;
}

static void cf_say(const char *what, int k)
{
    char d[4];
    int_text(k + 1, d);
    app_say(what, d);
    ui.redraw = 1;
}

int app_file_commit(uint32_t i, uint32_t size, uint32_t crc)
{
    int ok = 0;
    (void)crc;
    if (i != cf_open)
        return -1;
    cf_open = 0xFF;
    if (i < CF_RCP) {                    /* a sound for the track: heard at once, the one before in its history */
        int t = (int)i;
        if (cf_snd.role >= NROLE || size != sizeof(sound_t))
            return -1;
        cf_snd.p.name[11] = 0;
        hist_push(t);
        snd[t] = cf_snd;
        if (proj.role[t] != cf_snd.role) {
            proj.role[t] = cf_snd.role;
            ui.settings_at = plat_ms() | 1u;
        }
        sound_apply(t);
        if (t == ui.track)
            app_say("FROM THE COMPANION", snd[t].p.name);
        ui.redraw = 1;
        return 0;
    }
    if (i == CF_RCP) {
        if (plat_file_commit(&RCP_FILE, size, crc))
            return -1;
        rcp_load();
        cf_say("RECIPES", rcp_count() - 1);
        return 0;
    }
    if (i < CF_SMP0) {
        int k = (int)i - CF_SONG0;
        ok = !sb_check(k) && sb_head(k)->len == size;
        if (!ok)
            cf_erase(SB_BASE + (uint32_t)k * SB_SLOT, SB_SLOT);
        else
            cf_say("SONG IN BANK", k);
        return ok ? 0 : -1;
    }
    if (i < CF_MASC0) {
        int k = (int)i - CF_SMP0;
        ok = smp_file_size(k) == size;
        if (!ok)
            cf_erase(smp_slot_addr(k), SMP_SLOT_BYTES);
        smp_user_scan(k);
        if (ok)
            cf_say("SAMPLE IN SLOT", k);
        return ok ? 0 : -1;
    }
    {
        int t = (int)i - CF_MASC0;
        ok = masc_size(t) == size;
        if (!ok)
            cf_erase(masc_addr(t), SPR_MAX_BYTES);
        mascot_load(t);
        if (ok)
            cf_say("NEW MASCOT", t);
        return ok ? 0 : -1;
    }
}

int app_file_delete(uint32_t i)
{
    int rc = -1;
    if (i == CF_RCP) {
        rc = plat_file_delete(&RCP_FILE);
        rcp_load();
    } else if (i >= CF_SONG0 && i < CF_SMP0)
        rc = cf_erase(SB_BASE + (i - CF_SONG0) * SB_SLOT, SB_SLOT);
    else if (i >= CF_SMP0 && i < CF_MASC0) {
        rc = cf_erase(smp_slot_addr((int)i - CF_SMP0), SMP_SLOT_BYTES);
        smp_user_scan((int)i - CF_SMP0);
    } else if (i >= CF_MASC0 && i < CF_N) {
        rc = cf_erase(masc_addr((int)i - CF_MASC0), SPR_MAX_BYTES);
        mascot_load((int)i - CF_MASC0);
    }
    ui.redraw = 1;
    return rc;
}

int app_file_busy(void) { return running || take.on; }

/* a store object the computer wrote or emptied: taken as at power-on */
void app_file_changed(uint32_t obj)
{
    int t;
    if (obj == OBJ_PROJECT) {
        project_load();
        for (t = 0; t < NTRACK; t++)
            sound_apply(t);
    } else if (obj >= OBJ_BANK0 && obj <= OBJ_BANK3)
        bank_scan();
    else if (obj == OBJ_SONG || obj == OBJ_SCN0 || obj == OBJ_SCN1)
        song_load();
    ui.redraw = 1;
}
