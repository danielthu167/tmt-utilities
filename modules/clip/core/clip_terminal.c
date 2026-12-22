// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_terminal.h"

#include <string.h>

int clip_terminal_wants_paths(size_t image_count, size_t other_count, int target_is_terminal)
{
    return image_count >= 2 && other_count == 0 && target_is_terminal ? 1 : 0;
}

int clip_pick_is_mixed(size_t image_count, size_t text_count, size_t file_count)
{
    return image_count >= 1 && text_count >= 1 && file_count == 0 ? 1 : 0;
}

static const char k_shell_special[] = " !\"#$&'()*,;<=>?[\\]^`{|}~";

static size_t fail(char *out, size_t cap)
{
    if (out && cap > 0)
        out[0] = '\0';
    return 0;
}

size_t clip_terminal_paths_line(const char *const *paths, size_t count, char *out, size_t cap)
{
    size_t len = 0;
    size_t i;

    if (!paths || count == 0 || !out || cap == 0)
        return fail(out, cap);
    for (i = 0; i < count; i++) {
        const unsigned char *p = (const unsigned char *)paths[i];
        if (!p || *p == '\0')
            return fail(out, cap);
        if (i > 0) {
            if (len + 1 >= cap)
                return fail(out, cap);
            out[len++] = ' ';
        }
        for (; *p; p++) {
            if (*p < 0x20 || *p == 0x7F)
                return fail(out, cap);
            if (strchr(k_shell_special, (char)*p)) {
                if (len + 1 >= cap)
                    return fail(out, cap);
                out[len++] = '\\';
            }
            if (len + 1 >= cap)
                return fail(out, cap);
            out[len++] = (char)*p;
        }
    }
    out[len] = '\0';
    return len;
}
