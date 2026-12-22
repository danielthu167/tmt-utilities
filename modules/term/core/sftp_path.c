// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_path.h"
#include "sftp_codec.h"
#include <string.h>

int sftp_name_safe(const unsigned char *name, size_t len)
{
    if (!name || len == 0 || len > 255)
        return 0;
    if (len == 1 && name[0] == '.')
        return 0;
    if (len == 2 && name[0] == '.' && name[1] == '.')
        return 0;
    for (size_t i = 0; i < len; i++)
        if (name[i] == '/' || name[i] == '\0')
            return 0;
    return 1;
}

int sftp_path_join(const char *dir, const unsigned char *name, size_t name_len, char *out, size_t out_len)
{
    if (!dir || !out || out_len == 0 || !sftp_name_safe(name, name_len))
        return -1;
    size_t d = strlen(dir);
    if (d == 0)
        return -1;
    int slash = dir[d - 1] != '/';
    size_t total = d + (size_t)slash + name_len;
    if (total > SFTP_MAX_PATH || total > out_len - 1)
        return -1;
    memcpy(out, dir, d);
    if (slash)
        out[d] = '/';
    memcpy(out + d + slash, name, name_len);
    out[total] = '\0';
    return (int)total;
}

int sftp_path_parent(const char *path, char *out, size_t out_len)
{
    if (!path || path[0] != '/' || !out)
        return -1;
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/')          /* trailing slashes */
        n--;
    while (n > 0 && path[n - 1] != '/')          /* last component */
        n--;
    while (n > 1 && path[n - 1] == '/')          /* the slashes before it */
        n--;
    if (n == 0)
        n = 1;
    if (out_len < n + 1)
        return -1;
    memcpy(out, path, n);
    out[n] = '\0';
    return (int)n;
}
