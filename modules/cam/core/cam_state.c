// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cam_state.h"

int cam_usage_active(uint64_t start, uint64_t stop)
{
    return start != 0 && (stop == 0 || start > stop);
}

int cam_any_running(const int *running, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (running[i])
            return 1;
    return 0;
}

static int equals_ignore_case(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char y = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (x != y)
            return 0;
    }
    return *a == *b;
}

int cam_consent_parse(const char *value)
{
    if (!value)
        return CAM_CONSENT_UNKNOWN;
    if (equals_ignore_case(value, "allow"))
        return CAM_CONSENT_ALLOW;
    if (equals_ignore_case(value, "deny"))
        return CAM_CONSENT_DENY;
    return CAM_CONSENT_UNKNOWN;
}

const char *cam_consent_string(int blocked)
{
    return blocked ? "Deny" : "Allow";
}
