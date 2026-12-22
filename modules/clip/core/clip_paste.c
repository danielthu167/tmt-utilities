// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_paste.h"

#include <string.h>

static const char *const kFileTargets[] = {
    "com.apple.Photos",
    "com.apple.finder",
};

int clip_paste_target_wants_file(const char *bundle_id)
{
    size_t i;

    if (!bundle_id || !bundle_id[0])
        return 0;
    for (i = 0; i < sizeof(kFileTargets) / sizeof(kFileTargets[0]); i++)
        if (strcmp(bundle_id, kFileTargets[i]) == 0)
            return 1;
    return 0;
}

static const char *const kRtfdTargets[] = {
    "com.apple.Notes",
    "com.apple.TextEdit",
    "com.apple.mail",
    "com.apple.iWork.Pages",
    "com.apple.iWork.Keynote",
};

int clip_paste_target_reads_rtfd(const char *bundle_id)
{
    size_t i;

    if (!bundle_id || !bundle_id[0])
        return 0;
    for (i = 0; i < sizeof(kRtfdTargets) / sizeof(kRtfdTargets[0]); i++)
        if (strcmp(bundle_id, kRtfdTargets[i]) == 0)
            return 1;
    return 0;
}

size_t clip_paste_runs(const int *is_image, size_t count, size_t *run_ends, size_t cap)
{
    size_t i, runs = 0;

    if (!is_image || !run_ends || count == 0)
        return 0;
    for (i = 1; i <= count; i++) {
        if (i == count || (is_image[i] != 0) != (is_image[i - 1] != 0)) {
            if (runs < cap)
                run_ends[runs] = i;
            runs++;
        }
    }
    return runs;
}
