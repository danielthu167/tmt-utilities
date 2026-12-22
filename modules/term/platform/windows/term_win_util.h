// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_WIN_UTIL_H
#define TMT_TERM_WIN_UTIL_H

#include <stddef.h>

#include "term_config.h"

/* Portable helpers behind the Windows Term backends: pure C99, no Win32 headers. */

/* Maps a GetLastError() value to a positive errno (EIO when unknown). */
int term_win_errno(unsigned long win_error);

/* UTF-8 CreateProcessW command line from argv (MS argv rules). 0, -ERANGE or -EINVAL. */
int term_win_quote_cmdline(const char *const argv[], char *out, size_t cap);

/* Double-NUL-terminated UTF-8 environment block from envp. Length, or -ERANGE / -EINVAL. */
long term_win_env_block(char *const envp[], char *out, size_t cap);

/* "COM10" -> "\\.\COM10"; other names pass through. 0, or -ERANGE. */
int term_win_com_path(const char *name, char *out, size_t cap);

/* DCB field values as plain ints (serial_windows.c copies them into a DCB). */
typedef struct TermWinDcb {
    unsigned long baud;
    int byte_size;   /* 5..8 */
    int parity;      /* 0 none, 1 odd, 2 even */
    int stop_bits;   /* 0 = one, 2 = two */
    int out_cts;     /* fOutxCtsFlow */
    int rts_control; /* 0 disable, 2 handshake */
    int out_x, in_x; /* fOutX / fInX */
} TermWinDcb;

int term_win_dcb_fields(const TermSerialConfig *c, TermWinDcb *d);

/* Fixed id -> pointer table; ids start at 1 and are never reused. */
#define TERM_WIN_TABLE_SIZE 16
typedef struct TermWinTable {
    void *slot[TERM_WIN_TABLE_SIZE];
    int id[TERM_WIN_TABLE_SIZE];
    int next_id;
} TermWinTable;

/* New id (>= 1), -EINVAL for NULL, -EMFILE when full. */
int term_win_table_add(TermWinTable *t, void *item);
void *term_win_table_get(const TermWinTable *t, int id);
void *term_win_table_remove(TermWinTable *t, int id);

#endif
