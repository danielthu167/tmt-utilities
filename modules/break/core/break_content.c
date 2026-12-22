// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_content.h"

uint64_t break_eye_rest_left_ms(uint64_t elapsed_ms)
{
    return elapsed_ms < BREAK_EYE_REST_MS ? BREAK_EYE_REST_MS - elapsed_ms : 0;
}

unsigned break_tip_index(uint32_t day, uint32_t breaks_today, unsigned count)
{
    if (count == 0)
        return 0;
    return (unsigned)(((uint64_t)day + breaks_today) % count);
}
