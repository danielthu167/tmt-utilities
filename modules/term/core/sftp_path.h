// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_SFTP_PATH_H
#define TMT_TERM_SFTP_PATH_H

/* sftp_path.h — remote POSIX paths and the rule every remote name must pass before it is shown
 * or used as a local or remote path component. */

#include <stddef.h>

/* 1 when name (len bytes) can be one path component: 1..255 bytes, no '/', no NUL, not "." or "..". */
int sftp_name_safe(const unsigned char *name, size_t len);
/* dir + '/' + name into out (NUL-terminated), no doubled '/'. Returns the length, or -1 when dir is
 * empty, the name is unsafe, or the result is longer than SFTP_MAX_PATH or out_len - 1. */
int sftp_path_join(const char *dir, const unsigned char *name, size_t name_len, char *out, size_t out_len);
/* Parent of an absolute path, trailing '/' ignored: "/a/b" -> "/a", "/a" -> "/", "/" -> "/".
 * Returns the length, or -1 for an empty or relative path or when out is too small. */
int sftp_path_parent(const char *path, char *out, size_t out_len);

#endif /* TMT_TERM_SFTP_PATH_H */
