// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - fixed-capacity ring buffer of samples for chart history.
 *
 * Pure C99, no allocation: storage is a fixed-size array sized for the
 * largest supported window. NAN marks an unavailable sample (a gap in the
 * chart) and is skipped by pulse_history_max.
 */
#ifndef TMT_PULSE_HISTORY_H
#define TMT_PULSE_HISTORY_H

#ifdef __cplusplus
extern "C" {
#endif

#define PULSE_HISTORY_MAX 120

typedef struct {
    double values[PULSE_HISTORY_MAX];
    unsigned capacity;   /* 2..PULSE_HISTORY_MAX (clamped by init) */
    unsigned count;      /* 0..capacity */
    unsigned head;       /* index of the next write */
} PulseHistory;

/* Samples needed to cover window_sec at interval_sec (ceil), clamped to
 * [2, PULSE_HISTORY_MAX]. interval_sec of 0 is treated as 1. */
unsigned pulse_history_capacity_for(unsigned interval_sec, unsigned window_sec);

/* Clears the buffer; capacity is clamped to [2, PULSE_HISTORY_MAX]. */
void pulse_history_init(PulseHistory *h, unsigned capacity);

void pulse_history_push(PulseHistory *h, double value);

unsigned pulse_history_count(const PulseHistory *h);

/* 0 = oldest sample; NAN if i >= count. */
double pulse_history_at(const PulseHistory *h, unsigned i);

/* Ignores NAN samples; 0 when there are none (or the buffer is empty). */
double pulse_history_max(const PulseHistory *h);

#ifdef __cplusplus
}
#endif

#endif
