// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_session.h"

void rec_session_init(RecSession *s, uint32_t countdown_ms)
{
    s->state = REC_IDLE;
    s->mark_ms = 0;
    s->countdown_ms = countdown_ms;
    s->started_ms = 0;
    s->has_started = 0;
}

int rec_session_arm(RecSession *s, uint64_t now_ms)
{
    if (s->state != REC_IDLE)
        return -1;
    s->mark_ms = now_ms;
    s->has_started = 0;
    s->started_ms = 0;
    s->state = s->countdown_ms ? REC_COUNTDOWN : REC_RECORDING;
    return 0;
}

int rec_session_arm_now(RecSession *s, uint64_t now_ms)
{
    if (rec_session_arm(s, now_ms) != 0)
        return -1;
    s->state = REC_RECORDING;
    return 0;
}

unsigned rec_session_countdown_left(const RecSession *s, uint64_t now_ms)
{
    uint64_t passed, left;
    if (s->state != REC_COUNTDOWN)
        return 0;
    passed = now_ms > s->mark_ms ? now_ms - s->mark_ms : 0;
    if (passed >= s->countdown_ms)
        return 0;
    left = s->countdown_ms - passed;
    return (unsigned)((left + 999u) / 1000u);
}

int rec_session_tick(RecSession *s, uint64_t now_ms)
{
    if (s->state != REC_COUNTDOWN || now_ms < s->mark_ms + s->countdown_ms)
        return 0;
    s->state = REC_RECORDING;
    return 1;
}

int rec_session_started(RecSession *s, uint64_t now_ms)
{
    if (s->state != REC_RECORDING || s->has_started)
        return -1;
    s->started_ms = now_ms;
    s->has_started = 1;
    return 0;
}

uint64_t rec_session_elapsed_ms(const RecSession *s, uint64_t now_ms)
{
    if (!s->has_started || now_ms < s->started_ms)
        return 0;
    return now_ms - s->started_ms;
}

int rec_session_stop(RecSession *s)
{
    if (s->state == REC_COUNTDOWN) {
        s->state = REC_IDLE;
        return 0;
    }
    if (s->state == REC_RECORDING) {
        s->state = REC_FINISHING;
        return 1;
    }
    return -1;
}

void rec_session_finished(RecSession *s)
{
    s->state = REC_IDLE;
    s->has_started = 0;
}
