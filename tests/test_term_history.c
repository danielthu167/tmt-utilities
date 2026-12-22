// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_history.h"
#include "test_util.h"
#include <stdio.h>

int main(void)
{
    TermHistory h;
    term_history_init(&h);

    term_history_push(&h, "a");
    term_history_push(&h, "b");
    term_history_push(&h, "b"); /* repeat of newest: skipped */
    term_history_push(&h, ""); /* empty: skipped */
    CHECK(h.count == 2);

    CHECK_STR(term_history_prev(&h), "b");
    CHECK_STR(term_history_prev(&h), "a");
    CHECK(term_history_prev(&h) == NULL);
    CHECK_STR(term_history_next(&h), "b");
    CHECK_STR(term_history_next(&h), "");

    term_history_init(&h);
    {
        int i;
        char line[16];
        for (i = 0; i < 60; i++) {
            snprintf(line, sizeof line, "%d", i);
            term_history_push(&h, line);
        }
    }
    CHECK(h.count == 50);

    /* Walk from newest back to oldest: oldest kept must be item "10". */
    {
        const char *last = NULL;
        const char *v;
        while ((v = term_history_prev(&h)) != NULL) {
            last = v;
        }
        CHECK_STR(last, "10");
    }

    return TEST_RESULT();
}
