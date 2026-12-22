// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_quick.h"
#include "test_util.h"

int main(void)
{
    /* The requester must be in front and name the display it is on. */
    CHECK(rec_quick_toggle(REC_IDLE, 0, 0, 1) == REC_QUICK_IGNORE);
    CHECK(rec_quick_toggle(REC_IDLE, 0, 1, 0) == REC_QUICK_IGNORE);
    CHECK(rec_quick_toggle(REC_RECORDING, 1, 0, 1) == REC_QUICK_IGNORE);
    CHECK(rec_quick_toggle(REC_RECORDING, 1, 1, 0) == REC_QUICK_IGNORE);

    CHECK(rec_quick_toggle(REC_IDLE, 0, 1, 1) == REC_QUICK_START);
    CHECK(rec_quick_toggle(REC_IDLE, 1, 1, 1) == REC_QUICK_START);   /* a stale flag does not matter */
    CHECK(rec_quick_toggle(REC_RECORDING, 1, 1, 1) == REC_QUICK_STOP);
    /* A recording started from Rec's own panel is not the requester's to stop. */
    CHECK(rec_quick_toggle(REC_RECORDING, 0, 1, 1) == REC_QUICK_IGNORE);
    CHECK(rec_quick_toggle(REC_COUNTDOWN, 0, 1, 1) == REC_QUICK_IGNORE);
    CHECK(rec_quick_toggle(REC_FINISHING, 1, 1, 1) == REC_QUICK_IGNORE);

    CHECK(rec_quick_stop(REC_RECORDING, 1) == REC_QUICK_STOP);
    CHECK(rec_quick_stop(REC_RECORDING, 0) == REC_QUICK_IGNORE);
    CHECK(rec_quick_stop(REC_IDLE, 1) == REC_QUICK_IGNORE);
    CHECK(rec_quick_stop(REC_COUNTDOWN, 1) == REC_QUICK_IGNORE);
    CHECK(rec_quick_stop(REC_FINISHING, 1) == REC_QUICK_IGNORE);

    uint64_t id = 7;
    CHECK(rec_quick_parse_id("0", &id) == 0 && id == 0);
    CHECK(rec_quick_parse_id("65537", &id) == 0 && id == 65537);
    CHECK(rec_quick_parse_id("18446744073709551615", &id) == 0 && id == UINT64_MAX);
    id = 7;
    CHECK(rec_quick_parse_id("18446744073709551616", &id) == -1 && id == 7);   /* overflow */
    CHECK(rec_quick_parse_id("", &id) == -1);
    CHECK(rec_quick_parse_id("-1", &id) == -1);
    CHECK(rec_quick_parse_id("+1", &id) == -1);
    CHECK(rec_quick_parse_id(" 1", &id) == -1);
    CHECK(rec_quick_parse_id("1 ", &id) == -1);
    CHECK(rec_quick_parse_id("12,3", &id) == -1);
    CHECK(rec_quick_parse_id("0x10", &id) == -1);
    CHECK(rec_quick_parse_id(NULL, &id) == -1);
    CHECK(rec_quick_parse_id("1", NULL) == -1);

    uint64_t ids[3] = { 9, 9, 9 };
    CHECK(rec_quick_parse_ids("", ids, 3) == 0 && ids[0] == 9);
    CHECK(rec_quick_parse_ids("42", ids, 3) == 1 && ids[0] == 42);
    CHECK(rec_quick_parse_ids("1,2,3", ids, 3) == 3 && ids[0] == 1 && ids[1] == 2 && ids[2] == 3);
    /* Ids past the capacity are ignored, but must still be numbers. */
    ids[0] = ids[1] = ids[2] = 9;
    CHECK(rec_quick_parse_ids("5,6,7,8", ids, 2) == 2 && ids[0] == 5 && ids[1] == 6 && ids[2] == 9);
    CHECK(rec_quick_parse_ids("5,6,x", ids, 2) == -1);
    CHECK(rec_quick_parse_ids("1,2", NULL, 0) == 0);
    CHECK(rec_quick_parse_ids("1,2", NULL, 1) == -1);
    CHECK(rec_quick_parse_ids(",", ids, 3) == -1);
    CHECK(rec_quick_parse_ids("1,", ids, 3) == -1);
    CHECK(rec_quick_parse_ids(",1", ids, 3) == -1);
    CHECK(rec_quick_parse_ids("1,,2", ids, 3) == -1);
    CHECK(rec_quick_parse_ids("1;2", ids, 3) == -1);
    CHECK(rec_quick_parse_ids(NULL, ids, 3) == -1);

    return TEST_RESULT();
}
