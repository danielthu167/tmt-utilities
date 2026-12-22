// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_HISTORY_H
#define TMT_TERM_HISTORY_H

#include <stddef.h>

/* term_history.h — send-box history, fixed ring, no malloc. */

#define TERM_HISTORY_MAX 50
#define TERM_HISTORY_LEN 256

typedef struct TermHistory {
    char items[TERM_HISTORY_MAX][TERM_HISTORY_LEN];
    size_t count;
    size_t head;
    int cursor;
} TermHistory;

void term_history_init(TermHistory *h);

/* Skips empty and an exact repeat of the newest. */
void term_history_push(TermHistory *h, const char *line);

const char *term_history_prev(TermHistory *h); /* older; NULL at oldest */
const char *term_history_next(TermHistory *h); /* newer; "" after newest */

#endif
