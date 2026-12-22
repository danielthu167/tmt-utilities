// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_quick.h"

RecQuickAction rec_quick_toggle(RecState state, int quick_run, int requester_frontmost, int display_ok)
{
    if (!requester_frontmost || !display_ok)
        return REC_QUICK_IGNORE;
    if (state == REC_IDLE)
        return REC_QUICK_START;
    if (state == REC_RECORDING && quick_run)
        return REC_QUICK_STOP;
    return REC_QUICK_IGNORE;
}

RecQuickAction rec_quick_stop(RecState state, int quick_run)
{
    return state == REC_RECORDING && quick_run ? REC_QUICK_STOP : REC_QUICK_IGNORE;
}

/* Reads digits up to `end` (a ',' or the NUL). Returns the end, or NULL on a bad number. */
static const char *parse_number(const char *text, uint64_t *out)
{
    uint64_t value = 0;
    const char *p = text;
    for (; *p >= '0' && *p <= '9'; p++) {
        uint64_t digit = (uint64_t)(*p - '0');
        if (value > (UINT64_MAX - digit) / 10)
            return NULL;
        value = value * 10 + digit;
    }
    if (p == text)
        return NULL;
    *out = value;
    return p;
}

int rec_quick_parse_id(const char *text, uint64_t *out)
{
    uint64_t value = 0;
    if (!text || !out)
        return -1;
    const char *end = parse_number(text, &value);
    if (!end || *end != '\0')
        return -1;
    *out = value;
    return 0;
}

int rec_quick_parse_ids(const char *text, uint64_t *out, size_t max)
{
    size_t count = 0;
    if (!text || (!out && max > 0))
        return -1;
    if (*text == '\0')
        return 0;
    for (;;) {
        uint64_t value = 0;
        const char *end = parse_number(text, &value);
        if (!end || (*end != ',' && *end != '\0'))
            return -1;
        if (count < max)
            out[count++] = value;
        if (*end == '\0')
            break;
        text = end + 1;
    }
    return (int)count;
}
