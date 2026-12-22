// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_session.h"
#include "test_util.h"

int main(void)
{
    RecSession s;
    rec_session_init(&s, 3000);
    CHECK(s.state == REC_IDLE);
    CHECK(rec_session_stop(&s) == -1);

    CHECK(rec_session_arm(&s, 1000) == 0);
    CHECK(s.state == REC_COUNTDOWN);
    CHECK(rec_session_arm(&s, 1000) == -1);
    CHECK(rec_session_countdown_left(&s, 1000) == 3);
    CHECK(rec_session_countdown_left(&s, 1999) == 3);
    CHECK(rec_session_countdown_left(&s, 2000) == 2);
    CHECK(rec_session_countdown_left(&s, 3999) == 1);
    CHECK(rec_session_tick(&s, 3999) == 0);
    CHECK(rec_session_tick(&s, 4000) == 1);
    CHECK(s.state == REC_RECORDING);
    CHECK(rec_session_tick(&s, 4100) == 0);          /* fires once */
    CHECK(rec_session_countdown_left(&s, 4100) == 0);

    CHECK(rec_session_elapsed_ms(&s, 5000) == 0);    /* not started yet */
    CHECK(rec_session_started(&s, 4200) == 0);
    CHECK(rec_session_elapsed_ms(&s, 87200) == 83000);

    CHECK(rec_session_stop(&s) == 1);
    CHECK(s.state == REC_FINISHING);
    CHECK(rec_session_stop(&s) == -1);               /* double stop ignored */
    rec_session_finished(&s);
    CHECK(s.state == REC_IDLE);

    /* Cancel during countdown. */
    CHECK(rec_session_arm(&s, 10000) == 0);
    CHECK(rec_session_stop(&s) == 0);
    CHECK(s.state == REC_IDLE);
    CHECK(rec_session_tick(&s, 20000) == 0);

    /* No countdown: straight to recording. */
    rec_session_init(&s, 0);
    CHECK(rec_session_arm(&s, 0) == 0);
    CHECK(s.state == REC_RECORDING);
    CHECK(rec_session_started(&s, 0) == 0);
    CHECK(rec_session_started(&s, 5) == -1);         /* only the first frame counts */
    /* Arm now: skips the configured countdown for this run only. */
    rec_session_init(&s, 3000);
    CHECK(rec_session_arm_now(&s, 100) == 0);
    CHECK(s.state == REC_RECORDING);
    CHECK(s.countdown_ms == 3000);
    CHECK(rec_session_arm_now(&s, 100) == -1);       /* not idle */
    CHECK(rec_session_stop(&s) == 1);
    rec_session_finished(&s);
    CHECK(rec_session_arm(&s, 200) == 0);            /* next normal arm still counts down */
    CHECK(s.state == REC_COUNTDOWN);
    return TEST_RESULT();
}
