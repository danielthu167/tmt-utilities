// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_PLOT_H
#define TMT_TERM_PLOT_H

#include <stddef.h>

/* term_plot.h — numeric values from one line: comma/space/tab/semicolon
 * separated, "label:value" allowed. */

#define TERM_PLOT_SERIES 8
#define TERM_PLOT_POINTS 600

/* The spec's core ring buffer: fixed per-series history for the plotter, no malloc. */
typedef struct TermPlotRing {
    double v[TERM_PLOT_POINTS][TERM_PLOT_SERIES];
    int n[TERM_PLOT_POINTS];
    size_t head;
    size_t count;
} TermPlotRing;

void term_plot_ring_init(TermPlotRing *r);

/* Overwrites the oldest when full. */
void term_plot_ring_push(TermPlotRing *r, const double *values, int n);

size_t term_plot_ring_count(const TermPlotRing *r);

/* i = 0 is the oldest kept sample; NAN when i is out of range or the sample had fewer series. */
double term_plot_ring_at(const TermPlotRing *r, size_t i, int series);

/* min/max over every kept value of all series; returns 0 when empty. */
int term_plot_ring_range(const TermPlotRing *r, double *min, double *max);

/* Returns number of values (0..TERM_PLOT_SERIES); non-numeric tokens are skipped. */
int term_plot_parse(const char *line, size_t len, double out[TERM_PLOT_SERIES]);

#endif
