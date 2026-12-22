// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_win_util.h"

#include <errno.h>
#include <string.h>

int term_win_errno(unsigned long e)
{
    switch (e) {
    case 2: case 3:         return ENOENT;  /* FILE/PATH_NOT_FOUND */
    case 5:                 return EACCES;  /* ACCESS_DENIED */
    case 6:                 return EBADF;   /* INVALID_HANDLE */
    case 32: case 170: case 231: return EBUSY; /* SHARING_VIOLATION, BUSY, PIPE_BUSY */
    case 50: case 120: case 127: return ENOSYS; /* NOT_SUPPORTED, CALL_NOT_IMPLEMENTED, PROC_NOT_FOUND */
    case 87:                return EINVAL;  /* INVALID_PARAMETER */
    case 109: case 232: case 233: return EPIPE; /* BROKEN_PIPE, NO_DATA, PIPE_NOT_CONNECTED */
    default:                return EIO;
    }
}

typedef struct Out {
    char *p;
    size_t cap, len;
    int over;
} Out;

static void out_ch(Out *o, char c)
{
    if (o->len + 1 < o->cap) o->p[o->len] = c;
    else o->over = 1;
    o->len++;
}

static void out_rep(Out *o, char c, size_t n)
{
    while (n--) out_ch(o, c);
}

static void quote_arg(Out *o, const char *a)
{
    int quote = (*a == '\0');
    for (const char *s = a; *s; s++)
        if (*s == ' ' || *s == '\t' || *s == '"') quote = 1;
    if (!quote) {
        for (; *a; a++) out_ch(o, *a);
        return;
    }
    out_ch(o, '"');
    for (;;) {
        size_t bs = 0;
        while (*a == '\\') { a++; bs++; }
        if (*a == '\0') { out_rep(o, '\\', bs * 2); break; }
        if (*a == '"') { out_rep(o, '\\', bs * 2 + 1); out_ch(o, '"'); }
        else { out_rep(o, '\\', bs); out_ch(o, *a); }
        a++;
    }
    out_ch(o, '"');
}

int term_win_quote_cmdline(const char *const argv[], char *out, size_t cap)
{
    Out o = { out, cap, 0, 0 };
    if (!argv || !argv[0] || !out || cap == 0) return -EINVAL;
    for (int i = 0; argv[i]; i++) {
        if (i) out_ch(&o, ' ');
        quote_arg(&o, argv[i]);
    }
    if (o.over) { out[0] = '\0'; return -ERANGE; }
    out[o.len] = '\0';
    return 0;
}

long term_win_env_block(char *const envp[], char *out, size_t cap)
{
    size_t len = 0;
    if (!envp || !out) return -EINVAL;
    for (int i = 0; envp[i]; i++) {
        size_t n = strlen(envp[i]);
        if (n == 0) continue;
        if (len + n + 3 > cap) return -ERANGE;
        memcpy(out + len, envp[i], n + 1);
        len += n + 1;
    }
    if (len == 0) {
        if (cap < 2) return -ERANGE;
        out[len++] = '\0'; /* empty block still needs two NULs */
    }
    if (len + 1 > cap) return -ERANGE;
    out[len] = '\0';
    return (long)len;
}

int term_win_com_path(const char *name, char *out, size_t cap)
{
    static const char prefix[] = "\\\\.\\";
    size_t n;
    int is_com;
    if (!name || !out || cap == 0) return -ERANGE;
    is_com = (name[0] == 'C' || name[0] == 'c') && (name[1] == 'O' || name[1] == 'o') &&
             (name[2] == 'M' || name[2] == 'm') && name[3] >= '0' && name[3] <= '9';
    n = strlen(name);
    if (!is_com) {
        if (n + 1 > cap) return -ERANGE;
        memcpy(out, name, n + 1);
        return 0;
    }
    if (sizeof(prefix) - 1 + n + 1 > cap) return -ERANGE;
    memcpy(out, prefix, sizeof(prefix) - 1);
    memcpy(out + sizeof(prefix) - 1, name, n + 1);
    return 0;
}

int term_win_dcb_fields(const TermSerialConfig *c, TermWinDcb *d)
{
    if (!c || !d || !term_config_valid(c)) return -EINVAL;
    memset(d, 0, sizeof(*d));
    d->baud = c->baud;
    d->byte_size = c->data_bits;
    d->parity = c->parity == TERM_PARITY_ODD ? 1 : c->parity == TERM_PARITY_EVEN ? 2 : 0;
    d->stop_bits = c->stop_bits == 2 ? 2 : 0;
    if (c->flow == TERM_FLOW_RTSCTS) { d->out_cts = 1; d->rts_control = 2; }
    if (c->flow == TERM_FLOW_XONXOFF) { d->out_x = 1; d->in_x = 1; }
    return 0;
}

int term_win_table_add(TermWinTable *t, void *item)
{
    if (!t || !item) return -EINVAL;
    for (int i = 0; i < TERM_WIN_TABLE_SIZE; i++) {
        if (t->slot[i]) continue;
        if (t->next_id < 1) t->next_id = 1;
        t->slot[i] = item;
        t->id[i] = t->next_id++;
        return t->id[i];
    }
    return -EMFILE;
}

void *term_win_table_get(const TermWinTable *t, int id)
{
    if (!t || id < 1) return NULL;
    for (int i = 0; i < TERM_WIN_TABLE_SIZE; i++)
        if (t->slot[i] && t->id[i] == id) return t->slot[i];
    return NULL;
}

void *term_win_table_remove(TermWinTable *t, int id)
{
    if (!t || id < 1) return NULL;
    for (int i = 0; i < TERM_WIN_TABLE_SIZE; i++)
        if (t->slot[i] && t->id[i] == id) {
            void *it = t->slot[i];
            t->slot[i] = NULL;
            return it;
        }
    return NULL;
}
