// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_budget.h"
#include "test_util.h"

int main(void)
{
    CHECK(rec_video_bitrate(1920, 1080, 30) == 6220800u);
    CHECK(rec_video_bitrate(1920, 1080, 60) == 12441600u);
    CHECK(rec_video_bitrate(320, 200, 30) == REC_VIDEO_BITRATE_MIN);
    CHECK(rec_video_bitrate(4096, 4096, 60) == REC_VIDEO_BITRATE_MAX);
    CHECK(rec_video_bitrate(0, 1080, 30) == 0);
    CHECK(rec_video_bitrate(1920, 1080, 0) == 0);

    /* 8 Mbit/s video + 160 kbit/s audio for 60 s = 61.2 MB, plus the reserve. */
    CHECK(rec_space_needed(8000000u, 160000u, 60) == 61200000ull + REC_SPACE_RESERVE_BYTES);
    CHECK(rec_space_needed(0, 0, 60) == REC_SPACE_RESERVE_BYTES);
    CHECK(rec_space_enough(61200000ull + REC_SPACE_RESERVE_BYTES, 8000000u, 160000u, 60) == 1);
    CHECK(rec_space_enough(61200000ull + REC_SPACE_RESERVE_BYTES - 1, 8000000u, 160000u, 60) == 0);
    CHECK(rec_space_enough(0, 8000000u, 160000u, 60) == 0);
    /* The largest rates for a day do not overflow. */
    CHECK(rec_space_needed(0xFFFFFFFFu, 0xFFFFFFFFu, 86400u) > REC_SPACE_RESERVE_BYTES);
    return TEST_RESULT();
}
