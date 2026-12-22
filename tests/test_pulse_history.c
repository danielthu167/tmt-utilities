// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_history.h"
#include "test_util.h"

int main(void)
{
    PulseHistory h;
    PulseHistory empty;

    /* pulse_history_capacity_for */
    CHECK(pulse_history_capacity_for(1, 60) == 60);
    CHECK(pulse_history_capacity_for(2, 60) == 30);
    CHECK(pulse_history_capacity_for(5, 60) == 12);
    CHECK(pulse_history_capacity_for(0, 60) == 60);   /* interval 0 treated as 1 */
    CHECK(pulse_history_capacity_for(1, 1000) == PULSE_HISTORY_MAX);

    /* init + push, no wrap yet */
    pulse_history_init(&h, 3);
    pulse_history_push(&h, 1.0);
    pulse_history_push(&h, 2.0);
    CHECK(pulse_history_count(&h) == 2);
    CHECK_NEAR(pulse_history_at(&h, 0), 1.0, 1e-9);
    CHECK_NEAR(pulse_history_at(&h, 1), 2.0, 1e-9);
    CHECK(isnan(pulse_history_at(&h, 2)));

    /* push past capacity: wraps */
    pulse_history_push(&h, 3.0);
    pulse_history_push(&h, 4.0);
    CHECK(pulse_history_count(&h) == 3);
    CHECK_NEAR(pulse_history_at(&h, 0), 2.0, 1e-9);
    CHECK_NEAR(pulse_history_at(&h, 2), 4.0, 1e-9);

    /* NAN samples are gaps, ignored by max */
    pulse_history_push(&h, NAN);
    CHECK_NEAR(pulse_history_max(&h), 4.0, 1e-9);

    /* max of an empty history is 0 */
    pulse_history_init(&empty, 4);
    CHECK_NEAR(pulse_history_max(&empty), 0.0, 1e-9);

    /* capacity clamping */
    pulse_history_init(&h, 0);
    CHECK(h.capacity == 2);
    pulse_history_init(&h, 1000);
    CHECK(h.capacity == PULSE_HISTORY_MAX);

    return TEST_RESULT();
}
