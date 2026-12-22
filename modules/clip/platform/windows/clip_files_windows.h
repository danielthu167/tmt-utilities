// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_CLIP_FILES_WINDOWS_H
#define TMT_CLIP_FILES_WINDOWS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* UTF-8 path of the history folder, %LOCALAPPDATA%\<bundle id>, for clip_platform_files_init
 * (an existing %APPDATA% folder of an earlier version is moved there).
 * 0 on success. */
int clip_platform_windows_default_dir(char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
