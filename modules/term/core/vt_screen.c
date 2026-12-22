// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "vt_screen.h"
#include "vt_parser.h"
#include "vt_utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { VT_REPLY_MAX = 256, VT_TAB = 8 };

typedef struct VtSaved {
    int row, col, wrap_pending;
    VtCell pen;
} VtSaved;

struct VtScreen {
    int rows, cols;
    VtCell *prim, *alt, *grid; /* grid points at prim or alt */
    uint8_t *dirty;

    /* Scrollback ring: sb_cap rows of cols cells; sb_head = next slot to write. */
    VtCell *sb;
    int sb_cap, sb_head, sb_count;
    uint64_t sb_total; /* rows ever pushed off the primary top (monotonic, survives ED 3) */

    int cr, cc, wrap_pending;
    int top, bot; /* scroll region, inclusive */
    VtCell pen;   /* cp unused; fg/bg/attr applied to printed cells */
    VtSaved saved_prim, saved_alt;

    int app_cursor, bracketed, cursor_visible, autowrap, insert;

    unsigned char reply[VT_REPLY_MAX];
    size_t reply_len;

    VtParser *parser;
};

/* ---- cell helpers ------------------------------------------------------ */

static VtCell blank(const VtScreen *s)
{
    VtCell c;
    c.cp = ' ';
    c.fg = 0;
    c.bg = s->pen.bg; /* background colour erase, like xterm */
    c.attr = 0;
    return c;
}

static VtCell *row_ptr(VtScreen *s, int r)
{
    return s->grid + (size_t)r * (size_t)s->cols;
}

static void mark(VtScreen *s, int from, int to)
{
    if (from < 0) {
        from = 0;
    }
    if (to >= s->rows) {
        to = s->rows - 1;
    }
    for (int r = from; r <= to; r++) {
        s->dirty[r] = 1;
    }
}

static void fill_cells(VtCell *cells, size_t n, VtCell v)
{
    for (size_t i = 0; i < n; i++) {
        cells[i] = v;
    }
}

static void clear_grid(VtScreen *s, VtCell *g)
{
    VtCell b = blank(s);
    fill_cells(g, (size_t)s->rows * (size_t)s->cols, b);
}

static void break_wide(VtScreen *s, int r, int c);

/* Erase cols [c0, c1) of row r. */
static void erase_cols(VtScreen *s, int r, int c0, int c1)
{
    if (c0 < 0) {
        c0 = 0;
    }
    if (c1 > s->cols) {
        c1 = s->cols;
    }
    if (c0 >= c1) {
        return;
    }
    /* Do not leave half of a wide pair outside the erased span. */
    break_wide(s, r, c0);
    break_wide(s, r, c1 - 1);
    fill_cells(row_ptr(s, r) + c0, (size_t)(c1 - c0), blank(s));
    s->dirty[r] = 1;
}

static void erase_rows(VtScreen *s, int r0, int r1)
{
    for (int r = r0; r <= r1; r++) {
        erase_cols(s, r, 0, s->cols);
    }
}

/* ---- scrolling --------------------------------------------------------- */

static void sb_push(VtScreen *s, const VtCell *row)
{
    s->sb_total++;
    if (s->sb_cap <= 0) {
        return;
    }
    memcpy(s->sb + (size_t)s->sb_head * (size_t)s->cols, row, sizeof(VtCell) * (size_t)s->cols);
    s->sb_head = (s->sb_head + 1) % s->sb_cap;
    if (s->sb_count < s->sb_cap) {
        s->sb_count++;
    }
}

/* Scroll rows [top, bot] up by n. Lines leaving the top of the primary screen
 * go to scrollback when to_sb is set (real scrolls, not DL). */
static void scroll_up(VtScreen *s, int top, int bot, int n, int to_sb)
{
    int h = bot - top + 1;
    if (n > h) {
        n = h;
    }
    if (n <= 0) {
        return;
    }
    if (to_sb && top == 0 && s->grid == s->prim) {
        for (int i = 0; i < n; i++) {
            sb_push(s, row_ptr(s, top + i));
        }
    }
    size_t w = (size_t)s->cols;
    memmove(row_ptr(s, top), row_ptr(s, top + n), sizeof(VtCell) * w * (size_t)(h - n));
    erase_rows(s, bot - n + 1, bot);
    mark(s, top, bot);
}

static void scroll_down(VtScreen *s, int top, int bot, int n)
{
    int h = bot - top + 1;
    if (n > h) {
        n = h;
    }
    if (n <= 0) {
        return;
    }
    size_t w = (size_t)s->cols;
    memmove(row_ptr(s, top + n), row_ptr(s, top), sizeof(VtCell) * w * (size_t)(h - n));
    erase_rows(s, top, top + n - 1);
    mark(s, top, bot);
}

static void linefeed(VtScreen *s)
{
    if (s->cr == s->bot) {
        scroll_up(s, s->top, s->bot, 1, 1);
    } else if (s->cr < s->rows - 1) {
        s->cr++;
    }
}

static void reverse_index(VtScreen *s)
{
    if (s->cr == s->top) {
        scroll_down(s, s->top, s->bot, 1);
    } else if (s->cr > 0) {
        s->cr--;
    }
}

/* ---- cursor ------------------------------------------------------------ */

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void move_to(VtScreen *s, int r, int c)
{
    s->cr = clampi(r, 0, s->rows - 1);
    s->cc = clampi(c, 0, s->cols - 1);
    s->wrap_pending = 0;
}

static void save_cursor(VtScreen *s)
{
    VtSaved *v = s->grid == s->alt ? &s->saved_alt : &s->saved_prim;
    v->row = s->cr;
    v->col = s->cc;
    v->wrap_pending = s->wrap_pending;
    v->pen = s->pen;
}

static void restore_cursor(VtScreen *s)
{
    const VtSaved *v = s->grid == s->alt ? &s->saved_alt : &s->saved_prim;
    move_to(s, v->row, v->col);
    s->wrap_pending = v->wrap_pending;
    s->pen = v->pen;
}

/* ---- printing ---------------------------------------------------------- */

/* Before overwriting cell (r, c), break any wide pair it belongs to. */
static void break_wide(VtScreen *s, int r, int c)
{
    VtCell *row = row_ptr(s, r);
    VtCell b = blank(s);
    if ((row[c].attr & VT_ATTR_WIDE_TAIL) && c > 0) {
        row[c - 1] = b;
    }
    if ((row[c].attr & VT_ATTR_WIDE) && c + 1 < s->cols) {
        row[c + 1] = b;
    }
}

static void insert_blanks(VtScreen *s, int n)
{
    VtCell *row = row_ptr(s, s->cr);
    int c = s->cc;
    if (n > s->cols - c) {
        n = s->cols - c;
    }
    if (n <= 0) {
        return;
    }
    break_wide(s, s->cr, c);
    memmove(row + c + n, row + c, sizeof(VtCell) * (size_t)(s->cols - c - n));
    fill_cells(row + c, (size_t)n, blank(s));
    /* A head pushed to the last column lost its tail. */
    if (row[s->cols - 1].attr & VT_ATTR_WIDE) {
        row[s->cols - 1] = blank(s);
    }
    s->dirty[s->cr] = 1;
}

static void put_char(VtScreen *s, uint32_t cp)
{
    /* Width-0 (combining) codepoints are dropped for now; no combining support.
     * Width -1 (C0/C1) never gets here: the parser delivers those as EXECUTE. */
    int w = vt_wcwidth(cp);
    if (w <= 0 || (w == 2 && s->cols < 2)) {
        return;
    }
    if (s->wrap_pending && s->autowrap) {
        s->cc = 0;
        linefeed(s);
    }
    s->wrap_pending = 0;
    if (w == 2 && s->cc == s->cols - 1) {
        if (!s->autowrap) {
            return;
        }
        break_wide(s, s->cr, s->cc);
        row_ptr(s, s->cr)[s->cc] = blank(s);
        s->cc = 0;
        linefeed(s);
    }
    if (s->insert) {
        insert_blanks(s, w);
    }
    VtCell *row = row_ptr(s, s->cr);
    break_wide(s, s->cr, s->cc);
    VtCell cell = s->pen;
    cell.cp = cp;
    cell.attr = (uint8_t)(s->pen.attr & ~(VT_ATTR_WIDE | VT_ATTR_WIDE_TAIL));
    if (w == 2) {
        break_wide(s, s->cr, s->cc + 1);
        cell.attr |= VT_ATTR_WIDE;
        row[s->cc] = cell;
        cell.cp = 0;
        cell.attr = (uint8_t)((cell.attr & ~VT_ATTR_WIDE) | VT_ATTR_WIDE_TAIL);
        row[s->cc + 1] = cell;
    } else {
        row[s->cc] = cell;
    }
    s->dirty[s->cr] = 1;
    if (s->cc + w >= s->cols) {
        s->cc = s->cols - 1;
        s->wrap_pending = s->autowrap;
    } else {
        s->cc += w;
    }
}

/* ---- replies ----------------------------------------------------------- */

static void reply(VtScreen *s, const char *str)
{
    size_t n = strlen(str);
    if (s->reply_len + n > VT_REPLY_MAX) {
        return; /* host is not draining; drop */
    }
    memcpy(s->reply + s->reply_len, str, n);
    s->reply_len += n;
}

/* ---- modes ------------------------------------------------------------- */

static void set_alt(VtScreen *s, int on, int clear_on_enter)
{
    VtCell *target = on ? s->alt : s->prim;
    if (s->grid == target) {
        return;
    }
    s->grid = target;
    if (on && clear_on_enter) {
        clear_grid(s, s->alt);
    }
    mark(s, 0, s->rows - 1);
}

static void set_private_mode(VtScreen *s, int mode, int on)
{
    switch (mode) {
    case 1: s->app_cursor = on; break;
    case 7: s->autowrap = on; if (!on) { s->wrap_pending = 0; } break;
    case 25: s->cursor_visible = on; break;
    case 47: set_alt(s, on, 0); break;
    case 1047: set_alt(s, on, 1); break;
    case 1049:
        if (on) {
            if (s->grid == s->prim) {
                save_cursor(s);
            }
            set_alt(s, 1, 1);
        } else if (s->grid == s->alt) {
            set_alt(s, 0, 0);
            restore_cursor(s);
        }
        break;
    case 2004: s->bracketed = on; break;
    default: break;
    }
}

/* ---- SGR --------------------------------------------------------------- */

static int param(const VtAction *a, int i, int def)
{
    if (i >= a->nparams || a->params[i] < 0) {
        return def;
    }
    return a->params[i];
}

static int cparam(const VtAction *a, int i, int def, int lim)
{
    int v = param(a, i, def);
    return v > lim ? lim : v;
}

/* Parses an extended colour (38/48) starting at params[*i]; returns the encoded
 * colour or -1 if malformed. Advances *i past consumed parameters. */
static long ext_color(const VtAction *a, int *i)
{
    int kind = param(a, *i + 1, -1);
    if (kind == 5 && *i + 2 < a->nparams) {
        long v = 0x01000000L | (param(a, *i + 2, 0) & 0xFF);
        *i += 2;
        return v;
    }
    if (kind == 2 && *i + 4 < a->nparams) {
        long r = param(a, *i + 2, 0) & 0xFF;
        long g = param(a, *i + 3, 0) & 0xFF;
        long b = param(a, *i + 4, 0) & 0xFF;
        *i += 4;
        return 0x02000000L | (r << 16) | (g << 8) | b;
    }
    *i = a->nparams; /* malformed: stop parsing */
    return -1;
}

static void sgr(VtScreen *s, const VtAction *a)
{
    int n = a->nparams > 0 ? a->nparams : 1;
    for (int i = 0; i < n; i++) {
        int p = param(a, i, 0);
        if (p == 0) {
            s->pen.fg = 0;
            s->pen.bg = 0;
            s->pen.attr = 0;
        } else if (p == 1) {
            s->pen.attr |= VT_ATTR_BOLD;
        } else if (p == 3) {
            s->pen.attr |= VT_ATTR_ITALIC;
        } else if (p == 4) {
            s->pen.attr |= VT_ATTR_UNDERLINE;
        } else if (p == 7) {
            s->pen.attr |= VT_ATTR_INVERSE;
        } else if (p == 22) {
            s->pen.attr &= (uint8_t)~VT_ATTR_BOLD;
        } else if (p == 23) {
            s->pen.attr &= (uint8_t)~VT_ATTR_ITALIC;
        } else if (p == 24) {
            s->pen.attr &= (uint8_t)~VT_ATTR_UNDERLINE;
        } else if (p == 27) {
            s->pen.attr &= (uint8_t)~VT_ATTR_INVERSE;
        } else if (p >= 30 && p <= 37) {
            s->pen.fg = 0x01000000u | (uint32_t)(p - 30);
        } else if (p == 38) {
            long v = ext_color(a, &i);
            if (v >= 0) {
                s->pen.fg = (uint32_t)v;
            }
        } else if (p == 39) {
            s->pen.fg = 0;
        } else if (p >= 40 && p <= 47) {
            s->pen.bg = 0x01000000u | (uint32_t)(p - 40);
        } else if (p == 48) {
            long v = ext_color(a, &i);
            if (v >= 0) {
                s->pen.bg = (uint32_t)v;
            }
        } else if (p == 49) {
            s->pen.bg = 0;
        } else if (p >= 90 && p <= 97) {
            s->pen.fg = 0x01000000u | (uint32_t)(p - 90 + 8);
        } else if (p >= 100 && p <= 107) {
            s->pen.bg = 0x01000000u | (uint32_t)(p - 100 + 8);
        }
    }
}

/* ---- CSI / ESC / C0 ---------------------------------------------------- */

static void csi(VtScreen *s, const VtAction *a)
{
    /* Counts and positions are clamped to rows + cols so no add below can overflow. */
    int lim = s->rows + s->cols;
    int n1 = cparam(a, 0, 1, lim);
    if (n1 < 1) {
        n1 = 1;
    }
    if (a->priv == '?') {
        if (a->final == 'h' || a->final == 'l') {
            for (int i = 0; i < a->nparams; i++) {
                set_private_mode(s, param(a, i, 0), a->final == 'h');
            }
        }
        return;
    }
    if (a->priv != 0 || a->inter != 0) {
        return; /* '>' / '=' queries and intermediates are not supported */
    }
    switch (a->final) {
    case '@': insert_blanks(s, n1); break;
    case 'A': move_to(s, s->cr - n1 < s->top && s->cr >= s->top ? s->top : s->cr - n1, s->cc); break;
    case 'B': move_to(s, s->cr + n1 > s->bot && s->cr <= s->bot ? s->bot : s->cr + n1, s->cc); break;
    case 'C': move_to(s, s->cr, s->cc + n1); break;
    case 'D': move_to(s, s->cr, s->cc - n1); break;
    case 'E': move_to(s, s->cr + n1, 0); break;
    case 'F': move_to(s, s->cr - n1, 0); break;
    case 'G': move_to(s, s->cr, n1 - 1); break;
    case 'd': move_to(s, n1 - 1, s->cc); break;
    case 'H':
    case 'f': {
        int c = cparam(a, 1, 1, lim);
        move_to(s, n1 - 1, (c < 1 ? 1 : c) - 1);
        break;
    }
    case 'J': {
        int m = param(a, 0, 0);
        if (m == 0) {
            erase_cols(s, s->cr, s->cc, s->cols);
            erase_rows(s, s->cr + 1, s->rows - 1);
        } else if (m == 1) {
            erase_rows(s, 0, s->cr - 1);
            erase_cols(s, s->cr, 0, s->cc + 1);
        } else if (m == 2) {
            erase_rows(s, 0, s->rows - 1);
        } else if (m == 3) {
            s->sb_count = 0;
            s->sb_head = 0;
            mark(s, 0, s->rows - 1);
        }
        break;
    }
    case 'K': {
        int m = param(a, 0, 0);
        if (m == 0) {
            erase_cols(s, s->cr, s->cc, s->cols);
        } else if (m == 1) {
            erase_cols(s, s->cr, 0, s->cc + 1);
        } else if (m == 2) {
            erase_cols(s, s->cr, 0, s->cols);
        }
        break;
    }
    case 'L':
        if (s->cr >= s->top && s->cr <= s->bot) {
            scroll_down(s, s->cr, s->bot, n1);
            s->cc = 0;
            s->wrap_pending = 0;
        }
        break;
    case 'M':
        if (s->cr >= s->top && s->cr <= s->bot) {
            scroll_up(s, s->cr, s->bot, n1, 0);
            s->cc = 0;
            s->wrap_pending = 0;
        }
        break;
    case 'P': {
        VtCell *row = row_ptr(s, s->cr);
        int c = s->cc;
        int n = n1 > s->cols - c ? s->cols - c : n1;
        break_wide(s, s->cr, c);
        break_wide(s, s->cr, c + n - 1);
        memmove(row + c, row + c + n, sizeof(VtCell) * (size_t)(s->cols - c - n));
        fill_cells(row + s->cols - n, (size_t)n, blank(s));
        s->dirty[s->cr] = 1;
        s->wrap_pending = 0;
        break;
    }
    case 'S': scroll_up(s, s->top, s->bot, n1, 1); break;
    case 'T':
        if (a->nparams <= 1) {
            scroll_down(s, s->top, s->bot, n1);
        }
        break;
    case 'X': erase_cols(s, s->cr, s->cc, s->cc + n1); s->wrap_pending = 0; break;
    case 'h':
    case 'l':
        for (int i = 0; i < a->nparams; i++) {
            if (param(a, i, 0) == 4) {
                s->insert = a->final == 'h';
            }
        }
        break;
    case 'm': sgr(s, a); break;
    case 'n': {
        int m = param(a, 0, 0);
        if (m == 5) {
            reply(s, "\x1b[0n");
        } else if (m == 6) {
            char buf[32];
            snprintf(buf, sizeof(buf), "\x1b[%d;%dR", s->cr + 1, s->cc + 1);
            reply(s, buf);
        }
        break;
    }
    case 'r': {
        int t = cparam(a, 0, 1, lim);
        int b = cparam(a, 1, s->rows, lim);
        if (t < 1) {
            t = 1;
        }
        if (b < 1 || b > s->rows) {
            b = s->rows;
        }
        if (t < b) {
            s->top = t - 1;
            s->bot = b - 1;
            move_to(s, 0, 0);
        }
        break;
    }
    case 's': save_cursor(s); break;
    case 'u': restore_cursor(s); break;
    case 'c':
        if (param(a, 0, 0) == 0) {
            reply(s, "\x1b[?62;22c");
        }
        break;
    default: break;
    }
}

static void reset(VtScreen *s)
{
    s->pen.cp = ' ';
    s->pen.fg = 0;
    s->pen.bg = 0;
    s->pen.attr = 0;
    s->grid = s->prim;
    clear_grid(s, s->prim);
    clear_grid(s, s->alt);
    s->cr = s->cc = s->wrap_pending = 0;
    s->top = 0;
    s->bot = s->rows - 1;
    s->app_cursor = s->bracketed = s->insert = 0;
    s->cursor_visible = s->autowrap = 1;
    save_cursor(s);
    s->saved_alt = s->saved_prim;
    mark(s, 0, s->rows - 1);
}

static void esc(VtScreen *s, const VtAction *a)
{
    if (a->inter != 0) {
        return; /* charset designation etc. */
    }
    switch (a->final) {
    case '7': save_cursor(s); break;
    case '8': restore_cursor(s); break;
    case 'D': s->wrap_pending = 0; linefeed(s); break;
    case 'E': s->wrap_pending = 0; s->cc = 0; linefeed(s); break;
    case 'M': s->wrap_pending = 0; reverse_index(s); break;
    case 'c': reset(s); break;
    default: break;
    }
}

static void execute(VtScreen *s, uint32_t c)
{
    switch (c) {
    case 8:
        if (s->cc > 0) {
            s->cc--;
        }
        s->wrap_pending = 0;
        break;
    case 9: {
        int next = (s->cc / VT_TAB + 1) * VT_TAB;
        s->cc = next > s->cols - 1 ? s->cols - 1 : next;
        s->wrap_pending = 0;
        break;
    }
    case 10:
    case 11:
    case 12:
        s->wrap_pending = 0;
        linefeed(s);
        break;
    case 13:
        s->cc = 0;
        s->wrap_pending = 0;
        break;
    default: break; /* BEL and others: nothing to draw */
    }
}

static void sink(void *ctx, const VtAction *a)
{
    VtScreen *s = (VtScreen *)ctx;
    switch (a->kind) {
    case VT_PRINT: put_char(s, a->cp); break;
    case VT_EXECUTE: execute(s, a->cp); break;
    case VT_CSI: csi(s, a); break;
    case VT_ESC: esc(s, a); break;
    case VT_OSC: break; /* title etc. handled by later tasks */
    }
}

/* ---- lifecycle --------------------------------------------------------- */

typedef struct VtBuffers {
    VtCell *prim, *alt, *sb;
    uint8_t *dirty;
} VtBuffers;

static int alloc_buffers(VtBuffers *b, int rows, int cols, int sb_cap)
{
    size_t cells = (size_t)rows * (size_t)cols;
    b->prim = (VtCell *)malloc(sizeof(VtCell) * cells);
    b->alt = (VtCell *)malloc(sizeof(VtCell) * cells);
    b->sb = sb_cap > 0 ? (VtCell *)malloc(sizeof(VtCell) * (size_t)sb_cap * (size_t)cols) : NULL;
    b->dirty = (uint8_t *)calloc((size_t)rows, 1);
    if (!b->prim || !b->alt || !b->dirty || (sb_cap > 0 && !b->sb)) {
        free(b->prim);
        free(b->alt);
        free(b->sb);
        free(b->dirty);
        return -1;
    }
    return 0;
}

VtScreen *vt_screen_create(int rows, int cols, int scrollback_lines)
{
    if (rows <= 0 || cols <= 0 || rows > VT_SCREEN_MAX_DIM || cols > VT_SCREEN_MAX_DIM
        || scrollback_lines < 0) {
        return NULL;
    }
    if (scrollback_lines > VT_SCREEN_MAX_SCROLLBACK) {
        scrollback_lines = VT_SCREEN_MAX_SCROLLBACK;
    }
    VtScreen *s = (VtScreen *)calloc(1, sizeof(VtScreen));
    if (s == NULL) {
        return NULL;
    }
    VtBuffers b;
    if (alloc_buffers(&b, rows, cols, scrollback_lines) != 0) {
        free(s);
        return NULL;
    }
    s->parser = vt_parser_create(sink, s);
    if (s->parser == NULL) {
        free(b.prim);
        free(b.alt);
        free(b.sb);
        free(b.dirty);
        free(s);
        return NULL;
    }
    s->rows = rows;
    s->cols = cols;
    s->prim = b.prim;
    s->alt = b.alt;
    s->sb = b.sb;
    s->dirty = b.dirty;
    s->sb_cap = scrollback_lines;
    reset(s);
    return s;
}

void vt_screen_destroy(VtScreen *s)
{
    if (s == NULL) {
        return;
    }
    vt_parser_destroy(s->parser);
    free(s->prim);
    free(s->alt);
    free(s->sb);
    free(s->dirty);
    free(s);
}

void vt_screen_feed(VtScreen *s, const unsigned char *buf, size_t n)
{
    if (s != NULL && buf != NULL) {
        vt_parser_feed(s->parser, buf, n);
    }
}

/* Copy a row of old_cols cells into new_cols cells, truncating or padding. */
static void copy_row(VtCell *dst, int new_cols, const VtCell *src, int old_cols, VtCell pad)
{
    int n = old_cols < new_cols ? old_cols : new_cols;
    memcpy(dst, src, sizeof(VtCell) * (size_t)n);
    fill_cells(dst + n, new_cols - n, pad);
    /* A wide head cut off at the new right edge would lose its tail. */
    if (n == new_cols && n > 0 && (dst[n - 1].attr & VT_ATTR_WIDE)) {
        dst[n - 1] = pad;
    }
}

int vt_screen_resize(VtScreen *s, int rows, int cols)
{
    if (s == NULL || rows <= 0 || cols <= 0 || rows > VT_SCREEN_MAX_DIM || cols > VT_SCREEN_MAX_DIM) {
        return -1;
    }
    if (rows == s->rows && cols == s->cols) {
        return 0;
    }
    VtBuffers b;
    if (alloc_buffers(&b, rows, cols, s->sb_cap) != 0) {
        return -1;
    }
    VtCell pad = { ' ', 0, 0, 0 };
    int on_alt = s->grid == s->alt;

    /* Scrollback: keep content, oldest first, re-laid at the new width. */
    int count = s->sb_count;
    for (int k = 0; k < count; k++) {
        int src = (s->sb_head - count + k + s->sb_cap) % s->sb_cap;
        copy_row(b.sb + (size_t)k * (size_t)cols, cols, s->sb + (size_t)src * (size_t)s->cols, s->cols, pad);
    }
    int head = s->sb_cap > 0 ? count % s->sb_cap : 0;

    /* Primary: when shrinking below the cursor, push the top rows to scrollback
     * so the cursor line stays visible. */
    int prim_cr = on_alt ? s->saved_prim.row : s->cr;
    int off = prim_cr + 1 - rows;
    if (off < 0) {
        off = 0;
    }
    s->sb_total += (uint64_t)off;
    for (int r = 0; r < off && s->sb_cap > 0; r++) {
        copy_row(b.sb + (size_t)head * (size_t)cols, cols, s->prim + (size_t)r * (size_t)s->cols, s->cols, pad);
        head = (head + 1) % s->sb_cap;
        if (count < s->sb_cap) {
            count++;
        }
    }
    for (int r = 0; r < rows; r++) {
        VtCell *dp = b.prim + (size_t)r * (size_t)cols;
        VtCell *da = b.alt + (size_t)r * (size_t)cols;
        if (r + off < s->rows) {
            copy_row(dp, cols, s->prim + (size_t)(r + off) * (size_t)s->cols, s->cols, pad);
        } else {
            fill_cells(dp, cols, pad);
        }
        if (r < s->rows) {
            copy_row(da, cols, s->alt + (size_t)r * (size_t)s->cols, s->cols, pad);
        } else {
            fill_cells(da, cols, pad);
        }
    }

    free(s->prim);
    free(s->alt);
    free(s->sb);
    free(s->dirty);
    s->prim = b.prim;
    s->alt = b.alt;
    s->sb = b.sb;
    s->dirty = b.dirty;
    s->grid = on_alt ? s->alt : s->prim;
    s->sb_head = head;
    s->sb_count = count;
    s->rows = rows;
    s->cols = cols;
    s->top = 0;
    s->bot = rows - 1;

    /* Rows pushed to scrollback shift the primary cursor and its DECSC copy. */
    s->saved_prim.row -= off;
    if (!on_alt) {
        s->cr -= off;
    }
    move_to(s, s->cr, s->cc);
    s->saved_prim.row = clampi(s->saved_prim.row, 0, rows - 1);
    s->saved_prim.col = clampi(s->saved_prim.col, 0, cols - 1);
    s->saved_alt.row = clampi(s->saved_alt.row, 0, rows - 1);
    s->saved_alt.col = clampi(s->saved_alt.col, 0, cols - 1);
    mark(s, 0, rows - 1);
    return 0;
}

/* ---- queries ----------------------------------------------------------- */

int vt_screen_rows(const VtScreen *s) { return s ? s->rows : 0; }
int vt_screen_cols(const VtScreen *s) { return s ? s->cols : 0; }

const VtCell *vt_screen_row(const VtScreen *s, int row)
{
    if (s == NULL || row >= s->rows) {
        return NULL;
    }
    if (row >= 0) {
        return s->grid + (size_t)row * (size_t)s->cols;
    }
    int k = -row;
    if (k > s->sb_count) {
        return NULL;
    }
    int idx = (s->sb_head - k + s->sb_cap) % s->sb_cap;
    return s->sb + (size_t)idx * (size_t)s->cols;
}

int vt_screen_scrollback_count(const VtScreen *s) { return s ? s->sb_count : 0; }
uint64_t vt_screen_scrolled_total(const VtScreen *s) { return s ? s->sb_total : 0; }

void vt_screen_cursor(const VtScreen *s, int *row, int *col, int *visible)
{
    if (row) {
        *row = s ? s->cr : 0;
    }
    if (col) {
        *col = s ? s->cc : 0;
    }
    if (visible) {
        *visible = s ? s->cursor_visible : 0;
    }
}

int vt_screen_take_dirty(VtScreen *s, uint8_t *rows_out)
{
    int count = 0;
    if (s == NULL || rows_out == NULL) {
        return 0;
    }
    for (int r = 0; r < s->rows; r++) {
        rows_out[r] = s->dirty[r];
        count += s->dirty[r];
        s->dirty[r] = 0;
    }
    return count;
}

int vt_screen_mode(const VtScreen *s, int mode)
{
    if (s == NULL) {
        return 0;
    }
    switch (mode) {
    case VT_MODE_APP_CURSOR: return s->app_cursor;
    case VT_MODE_BRACKETED_PASTE: return s->bracketed;
    case VT_MODE_ALT: return s->grid == s->alt;
    case VT_MODE_CURSOR_VISIBLE: return s->cursor_visible;
    default: return 0;
    }
}

size_t vt_screen_take_reply(VtScreen *s, unsigned char *out, size_t max)
{
    if (s == NULL || out == NULL || max == 0) {
        return 0;
    }
    size_t n = s->reply_len < max ? s->reply_len : max;
    memcpy(out, s->reply, n);
    memmove(s->reply, s->reply + n, s->reply_len - n);
    s->reply_len -= n;
    return n;
}
