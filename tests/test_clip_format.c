// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_format.h"
#include "test_util.h"

int main(void)
{
    uint32_t v = 99;
    char buf[16], tiny[4];

    CHECK(clip_format_age(1000, 1000, &v) == CLIP_AGE_NOW && v == 0);
    CHECK(clip_format_age(1000, 1059, &v) == CLIP_AGE_NOW && v == 0);
    CHECK(clip_format_age(1000, 900, &v) == CLIP_AGE_NOW && v == 0);   /* clock moved back */
    CHECK(clip_format_age(1000, 1060, &v) == CLIP_AGE_MINUTES && v == 1);
    CHECK(clip_format_age(0, 3599, &v) == CLIP_AGE_MINUTES && v == 59);
    CHECK(clip_format_age(0, 3600, &v) == CLIP_AGE_HOURS && v == 1);
    CHECK(clip_format_age(0, 24 * 3600 - 1, &v) == CLIP_AGE_HOURS && v == 23);
    CHECK(clip_format_age(0, 24 * 3600, &v) == CLIP_AGE_DAYS && v == 1);
    CHECK(clip_format_age(0, 30 * 24 * 3600 + 5, &v) == CLIP_AGE_DAYS && v == 30);
    CHECK(clip_format_age(0, 3600, NULL) == CLIP_AGE_HOURS);

    CHECK(clip_format_bytes(0, buf, sizeof(buf)) == 3);
    CHECK_STR(buf, "0 B");
    clip_format_bytes(1023, buf, sizeof(buf));
    CHECK_STR(buf, "1023 B");
    clip_format_bytes(1024, buf, sizeof(buf));
    CHECK_STR(buf, "1.0 KB");
    clip_format_bytes(1536, buf, sizeof(buf));
    CHECK_STR(buf, "1.5 KB");
    clip_format_bytes(13 * 1024 + 900, buf, sizeof(buf));
    CHECK_STR(buf, "13 KB");
    clip_format_bytes(1258291, buf, sizeof(buf));   /* 1.19 MB: rounded down */
    CHECK_STR(buf, "1.1 MB");
    clip_format_bytes(1572864, buf, sizeof(buf));
    CHECK_STR(buf, "1.5 MB");
    clip_format_bytes(10u * 1024u * 1024u, buf, sizeof(buf));
    CHECK_STR(buf, "10 MB");
    clip_format_bytes(5ull * 1024 * 1024 * 1024 * 1024, buf, sizeof(buf));   /* stays in GB */
    CHECK_STR(buf, "5120 GB");
    CHECK(clip_format_bytes(1536, tiny, sizeof(tiny)) == 0 && tiny[0] == '\0');
    return TEST_RESULT();
}
