// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Platform file access for the Clip store. One implementation per OS under
 * platform/<os>/; the store only sees ClipFileOps.
 */
#ifndef TMT_CLIP_PLATFORM_H
#define TMT_CLIP_PLATFORM_H

#include "clip_store.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    ClipFileOps ops;     /* ops.ctx points back at this struct */
    char dir[1024];
} ClipPlatformFiles;

/* Creates dir (and parents, mode 0700) and binds ops to it. 0 on success. */
int clip_platform_files_init(ClipPlatformFiles *f, const char *dir);

/* Absolute path of a store file; 0 on success. */
int clip_platform_files_path(const ClipPlatformFiles *f, const char *name, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
