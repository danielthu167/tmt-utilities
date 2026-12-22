// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "vt_parser.h"
#include "test_util.h"

#include <string.h>

typedef struct {
    VtAction actions[32];
    char osc_buf[32][256];
    int count;
} Recorder;

static void record(void *ctx, const VtAction *a)
{
    Recorder *r = (Recorder *)ctx;
    if (r->count >= 32) {
        return;
    }
    r->actions[r->count] = *a;
    if (a->kind == VT_OSC && a->osc != NULL) {
        size_t len = a->osc_len < sizeof(r->osc_buf[0]) - 1 ? a->osc_len : sizeof(r->osc_buf[0]) - 1;
        memcpy(r->osc_buf[r->count], a->osc, len);
        r->osc_buf[r->count][len] = '\0';
        r->actions[r->count].osc = r->osc_buf[r->count];
        r->actions[r->count].osc_len = len;
    }
    r->count++;
}

static void feed(VtParser *p, const char *s)
{
    vt_parser_feed(p, (const unsigned char *)s, strlen(s));
}

int main(void)
{
    Recorder r;
    memset(&r, 0, sizeof(r));
    VtParser *p = vt_parser_create(record, &r);
    CHECK(p != NULL);

    feed(p, "\x1b[1;31mX");
    feed(p, "\x1b[");
    feed(p, "?25");
    feed(p, "l");
    feed(p, "\x1b[;5H");
    feed(p, "\x1b]0;title\x07");
    feed(p, "\r\n");
    feed(p, "\x1b" "7");
    feed(p, "\x1b[1;2;3;4;5;6;7;8;9;10;11;12;13;14;15;16;17;18m");
    feed(p, "\xE4\xB8");
    feed(p, "\xAD");

    int i = 0;

    /* CSI final 'm' params {1,31}, then PRINT 'X' */
    CHECK(r.actions[i].kind == VT_CSI);
    CHECK(r.actions[i].final == 'm');
    CHECK(r.actions[i].nparams == 2);
    CHECK(r.actions[i].params[0] == 1);
    CHECK(r.actions[i].params[1] == 31);
    i++;
    CHECK(r.actions[i].kind == VT_PRINT);
    CHECK(r.actions[i].cp == (uint32_t)'X');
    i++;

    /* split: one CSI priv '?' final 'l' params {25} */
    CHECK(r.actions[i].kind == VT_CSI);
    CHECK(r.actions[i].final == 'l');
    CHECK(r.actions[i].priv == '?');
    CHECK(r.actions[i].nparams == 1);
    CHECK(r.actions[i].params[0] == 25);
    i++;

    /* params {-1,5} */
    CHECK(r.actions[i].kind == VT_CSI);
    CHECK(r.actions[i].final == 'H');
    CHECK(r.actions[i].nparams == 2);
    CHECK(r.actions[i].params[0] == -1);
    CHECK(r.actions[i].params[1] == 5);
    i++;

    /* OSC "0;title" */
    CHECK(r.actions[i].kind == VT_OSC);
    CHECK_STR(r.actions[i].osc, "0;title");
    i++;

    /* EXECUTE 0x0D, 0x0A */
    CHECK(r.actions[i].kind == VT_EXECUTE);
    CHECK(r.actions[i].cp == 0x0D);
    i++;
    CHECK(r.actions[i].kind == VT_EXECUTE);
    CHECK(r.actions[i].cp == 0x0A);
    i++;

    /* ESC final '7' */
    CHECK(r.actions[i].kind == VT_ESC);
    CHECK(r.actions[i].final == '7');
    i++;

    /* nparams == 16 (extras dropped) */
    CHECK(r.actions[i].kind == VT_CSI);
    CHECK(r.actions[i].final == 'm');
    CHECK(r.actions[i].nparams == VT_MAX_PARAMS);
    i++;

    /* PRINT 0x4E2D across chunks */
    CHECK(r.actions[i].kind == VT_PRINT);
    CHECK(r.actions[i].cp == 0x4E2Du);
    i++;

    CHECK(r.count == i);

    /* CAN/SUB in ground are ignored: no action, no UTF-8 decode. */
    int before = r.count;
    feed(p, "\x18");
    feed(p, "\x1a");
    CHECK(r.count == before);
    feed(p, "A");
    CHECK(r.count == before + 1);
    CHECK(r.actions[before].kind == VT_PRINT);
    CHECK(r.actions[before].cp == (uint32_t)'A');
    i = before + 1;

    /* DCS passthrough swallows C0 (including BEL) and everything until ST. */
    before = r.count;
    feed(p, "\x1b" "P");
    feed(p, "\x07");
    feed(p, "\x1b\\");
    CHECK(r.count == before);
    i = r.count;

    CHECK(r.count == i);

    /* ESC is an anywhere-transition out of CSI states: an ESC arriving mid-CSI
     * abandons the old sequence and starts a fresh one, instead of the old
     * sequence's '[' being consumed as a (wrong) final byte. */
    before = r.count;
    feed(p, "\x1b[1;\x1b[2m");
    CHECK(r.count == before + 1);
    CHECK(r.actions[before].kind == VT_CSI);
    CHECK(r.actions[before].final == 'm');
    CHECK(r.actions[before].nparams == 1);
    CHECK(r.actions[before].params[0] == 2);
    i = r.count;

    /* Same, but ESC arrives while in csi_intermediate. */
    before = r.count;
    feed(p, "\x1b[ \x1b[3m");
    CHECK(r.count == before + 1);
    CHECK(r.actions[before].kind == VT_CSI);
    CHECK(r.actions[before].final == 'm');
    CHECK(r.actions[before].nparams == 1);
    CHECK(r.actions[before].params[0] == 3);
    i = r.count;

    CHECK(r.count == i);

    /* Huge params saturate at VT_PARAM_MAX instead of overflowing. */
    r.count = 0;
    feed(p, "\x1b[123456789012;5X");
    CHECK(r.count == 1);
    CHECK(r.actions[0].params[0] == 65535);
    CHECK(r.actions[0].params[1] == 5);

    vt_parser_destroy(p);
    return TEST_RESULT();
}
