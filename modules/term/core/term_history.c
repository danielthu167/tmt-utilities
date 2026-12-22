// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_history.h"
#include <string.h>

static size_t phys_index(const TermHistory *h, size_t logical)
{
    return (h->head + logical) % TERM_HISTORY_MAX;
}

void term_history_init(TermHistory *h)
{
    h->count = 0;
    h->head = 0;
    h->cursor = 0;
}

void term_history_push(TermHistory *h, const char *line)
{
    size_t idx;

    if (line[0] == '\0') {
        return;
    }
    if (h->count > 0) {
        const char *newest = h->items[phys_index(h, h->count - 1)];
        if (strcmp(newest, line) == 0) {
            return;
        }
    }

    if (h->count < TERM_HISTORY_MAX) {
        idx = phys_index(h, h->count);
        h->count++;
    } else {
        idx = h->head;
        h->head = (h->head + 1) % TERM_HISTORY_MAX;
    }

    /* Lines longer than TERM_HISTORY_LEN - 1 are silently truncated. */
    strncpy(h->items[idx], line, TERM_HISTORY_LEN - 1);
    h->items[idx][TERM_HISTORY_LEN - 1] = '\0';

    h->cursor = (int)h->count;
}

const char *term_history_prev(TermHistory *h)
{
    if (h->cursor <= 0) {
        return NULL;
    }
    h->cursor--;
    return h->items[phys_index(h, (size_t)h->cursor)];
}

const char *term_history_next(TermHistory *h)
{
    if (h->cursor >= (int)h->count) {
        return "";
    }
    h->cursor++;
    if (h->cursor >= (int)h->count) {
        return "";
    }
    return h->items[phys_index(h, (size_t)h->cursor)];
}
