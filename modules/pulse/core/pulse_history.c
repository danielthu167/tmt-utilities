// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_history.h"

#include <math.h>
#include <string.h>

unsigned pulse_history_capacity_for(unsigned interval_sec, unsigned window_sec)
{
    unsigned n;

    if (interval_sec == 0)
        interval_sec = 1;

    /* Ceiling division. */
    n = (window_sec + interval_sec - 1) / interval_sec;

    if (n < 2)
        n = 2;
    if (n > PULSE_HISTORY_MAX)
        n = PULSE_HISTORY_MAX;
    return n;
}

void pulse_history_init(PulseHistory *h, unsigned capacity)
{
    if (capacity < 2)
        capacity = 2;
    if (capacity > PULSE_HISTORY_MAX)
        capacity = PULSE_HISTORY_MAX;

    memset(h, 0, sizeof(*h));
    h->capacity = capacity;
}

void pulse_history_push(PulseHistory *h, double value)
{
    h->values[h->head] = value;
    h->head = (h->head + 1) % h->capacity;
    if (h->count < h->capacity)
        h->count++;
}

unsigned pulse_history_count(const PulseHistory *h)
{
    return h->count;
}

double pulse_history_at(const PulseHistory *h, unsigned i)
{
    unsigned oldest;

    if (i >= h->count)
        return NAN;

    /* When the buffer is not yet full, `head` is the index right after the
     * last write and the oldest sample is at index 0. Once full, `head` is
     * the index that is about to be overwritten, i.e. the oldest sample. */
    oldest = (h->count < h->capacity) ? 0 : h->head;
    return h->values[(oldest + i) % h->capacity];
}

double pulse_history_max(const PulseHistory *h)
{
    double max = 0.0;
    int have_max = 0;
    unsigned i;

    for (i = 0; i < h->count; i++) {
        double v = pulse_history_at(h, i);
        if (isnan(v))
            continue;
        if (!have_max || v > max) {
            max = v;
            have_max = 1;
        }
    }
    return max;
}
