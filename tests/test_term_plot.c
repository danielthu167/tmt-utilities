// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_plot.h"
#include "test_util.h"
#include <string.h>
#include <math.h>

int main(void)
{
    double out[TERM_PLOT_SERIES];
    int n;

    n = term_plot_parse("1.5,2,-3", strlen("1.5,2,-3"), out);
    CHECK(n == 3);
    CHECK_NEAR(out[0], 1.5, 1e-9);
    CHECK_NEAR(out[1], 2.0, 1e-9);
    CHECK_NEAR(out[2], -3.0, 1e-9);

    n = term_plot_parse("t:20.5 h:61", strlen("t:20.5 h:61"), out);
    CHECK(n == 2);
    CHECK_NEAR(out[0], 20.5, 1e-9);
    CHECK_NEAR(out[1], 61.0, 1e-9);

    n = term_plot_parse("hello", strlen("hello"), out);
    CHECK(n == 0);

    n = term_plot_parse("1 2 3 4 5 6 7 8 9 10 11 12", strlen("1 2 3 4 5 6 7 8 9 10 11 12"), out);
    CHECK(n == 8);

    /* Non-NUL-terminated slice: build a buffer without a trailing NUL right after the text. */
    {
        char buf[32];
        memset(buf, 'X', sizeof buf);
        memcpy(buf, "3.25", 4);
        n = term_plot_parse(buf, 4, out);
        CHECK(n == 1);
        CHECK_NEAR(out[0], 3.25, 1e-9);
    }

    {
        TermPlotRing r;
        double a, b, c;
        double lo, hi;

        term_plot_ring_init(&r);
        a = 1.0; b = 2.0; c = 3.0;
        term_plot_ring_push(&r, &a, 1);
        term_plot_ring_push(&r, &b, 1);
        term_plot_ring_push(&r, &c, 1);
        CHECK(term_plot_ring_count(&r) == 3);
        CHECK_NEAR(term_plot_ring_at(&r, 0, 0), 1.0, 1e-9);

        term_plot_ring_init(&r);
        {
            int i;
            for (i = 0; i < 605; i++) {
                double v = (double)i;
                term_plot_ring_push(&r, &v, 1);
            }
        }
        CHECK(term_plot_ring_count(&r) == 600);
        CHECK_NEAR(term_plot_ring_at(&r, 0, 0), 5.0, 1e-9);
        CHECK_NEAR(term_plot_ring_at(&r, 599, 0), 604.0, 1e-9);
        CHECK(isnan(term_plot_ring_at(&r, 600, 0)));
        CHECK(isnan(term_plot_ring_at(&r, 0, 7)));

        CHECK(term_plot_ring_range(&r, &lo, &hi) == 1);
        CHECK_NEAR(lo, 5.0, 1e-9);
        CHECK_NEAR(hi, 604.0, 1e-9);
    }

    {
        TermPlotRing empty;
        double lo, hi;
        term_plot_ring_init(&empty);
        CHECK(term_plot_ring_range(&empty, &lo, &hi) == 0);
    }

    {
        /* A line longer than the parse copy: the number cut at the end is dropped, not misread. */
        char longline[300];
        double v[TERM_PLOT_SERIES];
        memset(longline, ' ', sizeof longline);
        memcpy(longline, "7", 1);
        memcpy(longline + 250, "12345", 5);
        CHECK(term_plot_parse(longline, sizeof longline, v) == 1 && v[0] == 7);
        /* A huge exponent is out of range, never an integer overflow. */
        CHECK(term_plot_parse("1e99999999999", 13, v) == 1 && isinf(v[0]));
    }

    return TEST_RESULT();
}
