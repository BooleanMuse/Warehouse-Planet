/* SPDX-License-Identifier: MPL-2.0
 * MOD MAKER cards in the browser (app/site/cards/): the reader (wpcode.c) and the sets (modcard.c) for a Web Worker,
 * built with Emscripten by app/tools/publish_site.sh. */
#include "wpcode.h"
#include "modcard.h"
#include <stdlib.h>
#include <string.h>

static mod_join_t J;
static wmod_t M;
static uint8_t card[8192];
static int have, last_idx = -1;

/* a grey frame: -1 no code, -2 a code but not a card, 0 a new card, 1 one already had, 2 the set is whole */
int wc_frame(const uint8_t *gray, int w, int h)
{
    int n = wpc_decode(gray, w, h, card, sizeof card, NULL);
    if (n < 0) return -1;
    int r = mod_join_add(&J, card, n);
    if (r < 0) return -2;
    last_idx = card[4];
    if (r == 2) {
        if (have) mod_free(&M);
        have = mod_unpack(J.buf, (int)J.total, &M) == 0;
        mod_join_reset(&J);
        return have ? 2 : -2;
    }
    return r;
}
int wc_count(void) { return J.count; }
int wc_got(int i) { return i >= 0 && i < MOD_MAXPARTS ? J.got[i] : 0; }
int wc_last(void) { return last_idx; }
int wc_kind(void) { return have ? M.kind : 0; }
const char *wc_name(void) { return have ? M.name : ""; }
const uint8_t *wc_file(void) { return have ? M.file : NULL; }
int wc_file_n(void) { return have ? M.n : 0; }
void wc_reset(void) { mod_join_reset(&J); }
