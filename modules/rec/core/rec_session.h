// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Recording session: idle -> countdown -> recording -> finishing -> idle.
 * Pure state machine on caller-supplied monotonic milliseconds; no clock,
 * no allocation, no OS types.
 */
#ifndef TMT_REC_SESSION_H
#define TMT_REC_SESSION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { REC_IDLE = 0, REC_COUNTDOWN, REC_RECORDING, REC_FINISHING } RecState;

typedef struct {
    RecState state;
    uint64_t mark_ms;       /* countdown start */
    uint32_t countdown_ms;
    uint64_t started_ms;    /* first frame written; valid when has_started */
    int has_started;
} RecSession;

void rec_session_init(RecSession *s, uint32_t countdown_ms);
int rec_session_arm(RecSession *s, uint64_t now_ms);
/* Like rec_session_arm but straight to RECORDING, whatever countdown_ms is (kept for later arms). */
int rec_session_arm_now(RecSession *s, uint64_t now_ms);
unsigned rec_session_countdown_left(const RecSession *s, uint64_t now_ms);
int rec_session_tick(RecSession *s, uint64_t now_ms);
int rec_session_started(RecSession *s, uint64_t now_ms);
uint64_t rec_session_elapsed_ms(const RecSession *s, uint64_t now_ms);
int rec_session_stop(RecSession *s);
void rec_session_finished(RecSession *s);

#ifdef __cplusplus
}
#endif

#endif
