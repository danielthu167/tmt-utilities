// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_plot.h"
#include <math.h>
#include <string.h>
#include <ctype.h>

void term_plot_ring_init(TermPlotRing *r)
{
    r->head = 0;
    r->count = 0;
}

void term_plot_ring_push(TermPlotRing *r, const double *values, int n)
{
    size_t idx;
    int i;

    if (n < 0) {
        n = 0;
    }
    if (n > TERM_PLOT_SERIES) {
        n = TERM_PLOT_SERIES;
    }

    if (r->count < TERM_PLOT_POINTS) {
        idx = (r->head + r->count) % TERM_PLOT_POINTS;
        r->count++;
    } else {
        idx = r->head;
        r->head = (r->head + 1) % TERM_PLOT_POINTS;
    }

    for (i = 0; i < n; i++) {
        r->v[idx][i] = values[i];
    }
    r->n[idx] = n;
}

size_t term_plot_ring_count(const TermPlotRing *r)
{
    return r->count;
}

double term_plot_ring_at(const TermPlotRing *r, size_t i, int series)
{
    size_t phys;

    if (i >= r->count || series < 0 || series >= TERM_PLOT_SERIES) {
        return NAN;
    }
    phys = (r->head + i) % TERM_PLOT_POINTS;
    if (series >= r->n[phys]) {
        return NAN;
    }
    return r->v[phys][series];
}

int term_plot_ring_range(const TermPlotRing *r, double *min, double *max)
{
    size_t i;
    int have = 0;
    double lo = 0.0, hi = 0.0;

    for (i = 0; i < r->count; i++) {
        size_t phys = (r->head + i) % TERM_PLOT_POINTS;
        int s;
        for (s = 0; s < r->n[phys]; s++) {
            double val = r->v[phys][s];
            if (!have) {
                lo = hi = val;
                have = 1;
            } else {
                if (val < lo) lo = val;
                if (val > hi) hi = val;
            }
        }
    }

    if (!have) {
        return 0;
    }
    *min = lo;
    *max = hi;
    return 1;
}

/* Hand-rolled locale-independent parser: sign, digits, optional .digits,
 * optional e[+-]digits. Returns 1 on success (consuming the whole token). */
static int parse_number(const char *s, double *out)
{
    const char *p = s;
    double sign = 1.0;
    double value = 0.0;
    int any_digits = 0;

    if (*p == '+' || *p == '-') {
        if (*p == '-') {
            sign = -1.0;
        }
        p++;
    }

    while (isdigit((unsigned char)*p)) {
        value = value * 10.0 + (double)(*p - '0');
        p++;
        any_digits = 1;
    }

    if (*p == '.') {
        double frac = 0.1;
        p++;
        while (isdigit((unsigned char)*p)) {
            value += (double)(*p - '0') * frac;
            frac *= 0.1;
            p++;
            any_digits = 1;
        }
    }

    if (!any_digits) {
        return 0;
    }

    if (*p == 'e' || *p == 'E') {
        const char *exp_start = p;
        double exp_sign = 1.0;
        int exp_value = 0;
        int exp_digits = 0;
        p++;
        if (*p == '+' || *p == '-') {
            if (*p == '-') {
                exp_sign = -1.0;
            }
            p++;
        }
        while (isdigit((unsigned char)*p)) {
            if (exp_value < 1000) { /* beyond any double's range already; no int overflow */
                exp_value = exp_value * 10 + (*p - '0');
            }
            p++;
            exp_digits = 1;
        }
        if (!exp_digits) {
            /* No digits after e/e+/e-: not a valid exponent. Rewind so the 'e' is seen as
             * trailing garbage below, which rejects the whole token (no partial value). */
            p = exp_start;
        } else {
            value *= pow(10.0, exp_sign * (double)exp_value);
        }
    }

    if (*p != '\0') {
        return 0; /* trailing garbage */
    }

    *out = sign * value;
    return 1;
}

int term_plot_parse(const char *line, size_t len, double out[TERM_PLOT_SERIES])
{
    char buf[256];
    size_t copy_len = len < 255 ? len : 255;
    size_t i;
    size_t token_start;
    int count = 0;

    memcpy(buf, line, copy_len);
    buf[copy_len] = '\0';

    token_start = 0;
    for (i = 0; i <= copy_len; i++) {
        /* A line cut at 255 bytes: its last token may be cut mid-number ("12345" -> "12"),
         * so the end of the copy only ends a token when the whole line fit. */
        int is_sep = (i == copy_len && len <= copy_len) || buf[i] == ',' || buf[i] == ' ' ||
                     buf[i] == '\t' || buf[i] == ';';
        if (is_sep) {
            if (i > token_start && count < TERM_PLOT_SERIES) {
                char token[256];
                size_t tlen = i - token_start;
                const char *value_text;
                size_t j;
                const char *colon = NULL;

                memcpy(token, buf + token_start, tlen);
                token[tlen] = '\0';

                /* "label:value": split on the LAST ':' so a label containing ':' still works. */
                for (j = 0; j < tlen; j++) {
                    if (token[j] == ':') {
                        colon = token + j;
                    }
                }
                value_text = colon ? colon + 1 : token;

                {
                    double value;
                    if (value_text[0] != '\0' && parse_number(value_text, &value)) {
                        out[count++] = value;
                    }
                }
            }
            token_start = i + 1;
        }
    }

    return count;
}
