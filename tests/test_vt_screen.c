// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "vt_screen.h"
#include "test_util.h"

#include <stdlib.h>
#include <string.h>

/* Row text with trailing spaces trimmed; wide tails skipped; ASCII-only output
 * (non-ASCII codepoints become '?'). */
static const char *row_text(const VtScreen *s, int r, char *buf)
{
    const VtCell *row = vt_screen_row(s, r);
    int cols = vt_screen_cols(s);
    int n = 0;
    int last = 0;
    buf[0] = '\0';
    if (row == NULL) {
        return buf;
    }
    for (int c = 0; c < cols; c++) {
        if (row[c].attr & VT_ATTR_WIDE_TAIL) {
            continue;
        }
        uint32_t cp = row[c].cp;
        buf[n++] = (char)(cp == 0 ? ' ' : (cp < 128 ? (char)cp : '?'));
        if (cp != 0 && cp != ' ') {
            last = n;
        }
    }
    buf[last] = '\0';
    return buf;
}

static void feed(VtScreen *s, const char *str)
{
    vt_screen_feed(s, (const unsigned char *)str, strlen(str));
}

static int starts_with(const char *s, const char *p)
{
    return strncmp(s, p, strlen(p)) == 0;
}

static size_t load_fixture(const char *name, unsigned char *buf, size_t max)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", VT_FIXTURES, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    size_t n = fread(buf, 1, max, f);
    fclose(f);
    return n;
}

static void check_fixture(const char *name, const char *row1_prefix)
{
    static unsigned char data[16384];
    char buf[512];
    size_t n = load_fixture(name, data, sizeof(data));
    CHECK(n > 0);
    VtScreen *s = vt_screen_create(24, 80, 100);
    feed(s, "primary line");
    vt_screen_feed(s, data, n);
    CHECK(vt_screen_mode(s, VT_MODE_ALT) == 1);
    CHECK(starts_with(row_text(s, 0, buf), "hello fixture"));
    if (row1_prefix != NULL) {
        CHECK(starts_with(row_text(s, 1, buf), row1_prefix));
    }
    feed(s, "\x1b[?1049l");
    CHECK(vt_screen_mode(s, VT_MODE_ALT) == 0);
    CHECK_STR(row_text(s, 0, buf), "primary line");
    vt_screen_destroy(s);
}

int main(void)
{
    char buf[512];
    int r, c, v;

    /* plain text */
    VtScreen *s = vt_screen_create(24, 80, 100);
    CHECK(s != NULL);
    feed(s, "hello");
    CHECK_STR(row_text(s, 0, buf), "hello");
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r == 0 && c == 5 && v == 1);
    CHECK(vt_screen_mode(s, VT_MODE_CURSOR_VISIBLE) == 1);
    vt_screen_destroy(s);

    /* deferred wrap */
    s = vt_screen_create(24, 5, 10);
    feed(s, "abcde");
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r == 0 && c == 4);
    feed(s, "f");
    CHECK_STR(row_text(s, 0, buf), "abcde");
    CHECK_STR(row_text(s, 1, buf), "f");
    vt_screen_destroy(s);

    /* scrollback */
    s = vt_screen_create(3, 80, 10);
    feed(s, "1\r\n2\r\n3\r\n4");
    CHECK(vt_screen_scrollback_count(s) == 1);
    CHECK_STR(row_text(s, -1, buf), "1");
    CHECK_STR(row_text(s, 0, buf), "2");
    CHECK_STR(row_text(s, 2, buf), "4");
    CHECK(vt_screen_row(s, -2) == NULL);
    CHECK(vt_screen_row(s, 3) == NULL);
    vt_screen_destroy(s);

    /* scrollback ring wraps */
    s = vt_screen_create(2, 10, 3);
    feed(s, "a\r\nb\r\nc\r\nd\r\ne\r\nf");
    CHECK(vt_screen_scrollback_count(s) == 3);
    CHECK_STR(row_text(s, -1, buf), "d");
    CHECK_STR(row_text(s, -3, buf), "b");
    /* the total keeps counting once the ring is full, and survives ED 3 */
    CHECK(vt_screen_scrolled_total(s) == 4);
    feed(s, "\r\ng\x1b[3J");
    CHECK(vt_screen_scrollback_count(s) == 0);
    CHECK(vt_screen_scrolled_total(s) == 5);
    /* the alternate screen does not scroll into history */
    feed(s, "\x1b[?1049h\r\n\r\n\r\n");
    CHECK(vt_screen_scrolled_total(s) == 5);
    feed(s, "\x1b[?1049l");
    /* shrinking below the cursor pushes rows too */
    CHECK(vt_screen_resize(s, 1, 10) == 0);
    CHECK(vt_screen_scrolled_total(s) == 6);
    vt_screen_destroy(s);
    CHECK(vt_screen_scrolled_total(NULL) == 0);

    /* scroll region */
    s = vt_screen_create(4, 10, 10);
    feed(s, "A\r\nB\r\nC\r\nD");
    {
        uint8_t d[4];
        vt_screen_take_dirty(s, d);
        feed(s, "\x1b[2;3r\x1b[3;1H\n");
        CHECK(vt_screen_take_dirty(s, d) == 2);
        CHECK(d[0] == 0 && d[1] == 1 && d[2] == 1 && d[3] == 0);
        CHECK(vt_screen_take_dirty(s, d) == 0);
    }
    CHECK_STR(row_text(s, 0, buf), "A");
    CHECK_STR(row_text(s, 1, buf), "C");
    CHECK_STR(row_text(s, 2, buf), "");
    CHECK_STR(row_text(s, 3, buf), "D");
    CHECK(vt_screen_scrollback_count(s) == 0);
    vt_screen_destroy(s);

    /* SGR colours */
    s = vt_screen_create(24, 80, 10);
    feed(s, "\x1b[38;5;196mX\x1b[38;2;1;2;3mY\x1b[0mZ\x1b[1;31;44mW\x1b[22;39;49;97;7mV");
    {
        const VtCell *row = vt_screen_row(s, 0);
        CHECK(row[0].fg == 0x010000C4u);
        CHECK(row[1].fg == 0x02010203u);
        CHECK(row[2].fg == 0);
        CHECK(row[3].fg == 0x01000001u && row[3].bg == 0x01000004u && (row[3].attr & VT_ATTR_BOLD));
        CHECK(row[4].fg == 0x0100000Fu && row[4].bg == 0 && !(row[4].attr & VT_ATTR_BOLD)
              && (row[4].attr & VT_ATTR_INVERSE));
    }
    vt_screen_destroy(s);

    /* alt screen */
    s = vt_screen_create(24, 80, 10);
    feed(s, "\x1b[?1049hA");
    CHECK(vt_screen_mode(s, VT_MODE_ALT) == 1);
    CHECK_STR(row_text(s, 0, buf), "A");
    feed(s, "\x1b[?1049l");
    CHECK_STR(row_text(s, 0, buf), "");
    CHECK(vt_screen_mode(s, VT_MODE_ALT) == 0);
    vt_screen_destroy(s);

    /* alt screen does not add scrollback */
    s = vt_screen_create(2, 10, 10);
    feed(s, "\x1b[?1049h1\r\n2\r\n3\r\n4");
    CHECK(vt_screen_scrollback_count(s) == 0);
    vt_screen_destroy(s);

    /* wide char wraps at last column */
    s = vt_screen_create(24, 4, 10);
    feed(s, "abc\xe4\xb8\xad");
    {
        const VtCell *row1 = vt_screen_row(s, 1);
        CHECK(row1[0].cp == 0x4E2D && (row1[0].attr & VT_ATTR_WIDE));
        CHECK(row1[1].cp == 0 && (row1[1].attr & VT_ATTR_WIDE_TAIL));
        CHECK_STR(row_text(s, 0, buf), "abc");
        /* overwriting the tail clears the head */
        feed(s, "\x1b[2;2Hx");
        CHECK(row1[0].cp == ' ' && !(row1[0].attr & VT_ATTR_WIDE));
        CHECK(row1[1].cp == 'x' && !(row1[1].attr & VT_ATTR_WIDE_TAIL));
    }
    vt_screen_destroy(s);

    /* replies */
    s = vt_screen_create(24, 80, 10);
    {
        unsigned char out[64];
        CHECK(vt_screen_take_reply(s, out, sizeof(out)) == 0);
        feed(s, "\x1b[6n");
        size_t n = vt_screen_take_reply(s, out, sizeof(out));
        out[n] = 0;
        CHECK_STR((char *)out, "\x1b[1;1R");
        feed(s, "\x1b[c");
        n = vt_screen_take_reply(s, out, sizeof(out));
        out[n] = 0;
        CHECK_STR((char *)out, "\x1b[?62;22c");
    }
    /* modes */
    feed(s, "\x1b[?1h\x1b[?2004h\x1b[?25l");
    CHECK(vt_screen_mode(s, VT_MODE_APP_CURSOR) == 1);
    CHECK(vt_screen_mode(s, VT_MODE_BRACKETED_PASTE) == 1);
    CHECK(vt_screen_mode(s, VT_MODE_CURSOR_VISIBLE) == 0);
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(v == 0);

    /* erase / insert / delete */
    feed(s, "\x1b[H\x1b[2Jabcdef\x1b[1;3H\x1b[2P");
    CHECK_STR(row_text(s, 0, buf), "abef");
    feed(s, "\x1b[2@");
    CHECK_STR(row_text(s, 0, buf), "ab  ef");
    feed(s, "\x1b[1;5H\x1b[K");
    CHECK_STR(row_text(s, 0, buf), "ab");
    feed(s, "\x1b[5;7Hq\x1b[1K");
    CHECK_STR(row_text(s, 4, buf), "");
    feed(s, "\x1b[H\x1b[3X");
    CHECK_STR(row_text(s, 0, buf), "");

    /* resize keeps cursor inside */
    feed(s, "\x1b[20;70H");
    CHECK(vt_screen_resize(s, 10, 40) == 0);
    CHECK(vt_screen_rows(s) == 10 && vt_screen_cols(s) == 40);
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r < 10 && c < 40 && r >= 0 && c >= 0);
    CHECK(vt_screen_resize(s, 0, 40) == -1);
    CHECK(vt_screen_rows(s) == 10);
    feed(s, "\x1b[99;99Hz");
    vt_screen_destroy(s);

    /* huge CSI counts: no UB, cursor clamped */
    s = vt_screen_create(24, 80, 10);
    feed(s, "\x1b[2147483647X\x1b[99999999999B\x1b[99999999999;2147483647H");
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r == 23 && c == 79);
    feed(s, "\x1b[2147483647@\x1b[2147483647P\x1b[2147483647L\x1b[2147483647d\x1b[2147483647G");
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r == 23 && c == 79);
    vt_screen_destroy(s);

    /* size limits */
    CHECK(vt_screen_create(5000, 80, 10) == NULL);
    CHECK(vt_screen_create(24, VT_SCREEN_MAX_DIM + 1, 10) == NULL);
    /* scrollback is clamped to VT_SCREEN_MAX_SCROLLBACK, not allocated at 10M rows */
    s = vt_screen_create(2, 4, 10000000);
    CHECK(s != NULL);
    {
        static const unsigned char nl[64] = {
            '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n',
            '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n',
            '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n',
            '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n', '\n'};
        for (int i = 0; i < VT_SCREEN_MAX_SCROLLBACK / 64 + 16; i++)
            vt_screen_feed(s, nl, sizeof nl);
    }
    CHECK(vt_screen_scrollback_count(s) == VT_SCREEN_MAX_SCROLLBACK);
    vt_screen_destroy(s);
    s = vt_screen_create(24, 80, 10);
    feed(s, "keep\x1b[3;4H");
    CHECK(vt_screen_resize(s, 5000, 80) == -1);
    CHECK(vt_screen_resize(s, 1 << 30, 1 << 30) == -1);
    CHECK(vt_screen_rows(s) == 24 && vt_screen_cols(s) == 80);
    CHECK_STR(row_text(s, 0, buf), "keep");
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r == 2 && c == 3);
    vt_screen_destroy(s);

    /* ECH / ICH / DCH do not orphan wide halves */
    s = vt_screen_create(4, 6, 10);
    feed(s, "\xe4\xb8\xad\xe4\xb8\xad\x1b[1;2H\x1b[1X");
    {
        const VtCell *row0 = vt_screen_row(s, 0);
        for (int i = 0; i < 6; i++) {
            CHECK(!(row0[i].attr & VT_ATTR_WIDE_TAIL) || (i > 0 && (row0[i - 1].attr & VT_ATTR_WIDE)));
            CHECK(!(row0[i].attr & VT_ATTR_WIDE) || (i + 1 < 6 && (row0[i + 1].attr & VT_ATTR_WIDE_TAIL)));
        }
        CHECK(row0[0].cp == ' ' && row0[1].cp == ' ');
        CHECK(row0[2].cp == 0x4E2D);
        /* head pushed to the last column by ICH is blanked */
        feed(s, "\x1b[2;1Habcd\xe4\xb8\xad\x1b[2;1H\x1b[1@");
        const VtCell *row1 = vt_screen_row(s, 1);
        CHECK(!(row1[5].attr & VT_ATTR_WIDE));
        /* DCH starting on a tail blanks its head */
        feed(s, "\x1b[3;1H\xe4\xb8\xadxy\x1b[3;2H\x1b[1P");
        const VtCell *row2 = vt_screen_row(s, 2);
        CHECK(!(row2[0].attr & VT_ATTR_WIDE));
        CHECK(!(row2[1].attr & VT_ATTR_WIDE_TAIL));
    }
    vt_screen_destroy(s);

    /* DECRC after a shrinking resize follows the pushed rows */
    s = vt_screen_create(10, 20, 20);
    feed(s, "\x1b[8;5HS\x1b[8;5H\x1b" "7\x1b[10;1H");
    CHECK(vt_screen_resize(s, 5, 20) == 0);
    feed(s, "\x1b" "8");
    vt_screen_cursor(s, &r, &c, &v);
    CHECK(r == 2 && c == 4);
    CHECK(vt_screen_row(s, r)[c].cp == 'S');
    vt_screen_destroy(s);

    /* ED 3 dirties every row */
    s = vt_screen_create(4, 10, 10);
    {
        uint8_t d[4];
        vt_screen_take_dirty(s, d);
        feed(s, "\x1b[3J");
        CHECK(vt_screen_take_dirty(s, d) == 4);
    }
    vt_screen_destroy(s);

    /* NULL contract */
    {
        unsigned char out[8];
        uint8_t d[4];
        r = c = v = 7;
        vt_screen_cursor(NULL, &r, &c, &v);
        CHECK(r == 0 && c == 0 && v == 0);
        CHECK(vt_screen_take_dirty(NULL, d) == 0);
        CHECK(vt_screen_take_reply(NULL, out, sizeof(out)) == 0);
        CHECK(vt_screen_mode(NULL, VT_MODE_ALT) == 0);
        CHECK(vt_screen_row(NULL, 0) == NULL);
        CHECK(vt_screen_rows(NULL) == 0 && vt_screen_cols(NULL) == 0);
        CHECK(vt_screen_scrollback_count(NULL) == 0);
        CHECK(vt_screen_resize(NULL, 10, 10) == -1);
        vt_screen_feed(NULL, (const unsigned char *)"x", 1);
        vt_screen_destroy(NULL);
        s = vt_screen_create(4, 10, 10);
        feed(s, "\x1b[6n");
        CHECK(vt_screen_take_reply(s, NULL, 8) == 0);
        CHECK(vt_screen_take_reply(s, out, 0) == 0);
        CHECK(vt_screen_take_reply(s, out, sizeof(out)) == 6);
        vt_screen_destroy(s);
    }

    /* fixtures */
    check_fixture("vim_open.bin", "~");
    check_fixture("less_open.bin", NULL);

    return TEST_RESULT();
}
