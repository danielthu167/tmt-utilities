// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * FNV-1a 64-bit hash used to detect identical consecutive copies.
 */
#ifndef TMT_CLIP_HASH_H
#define TMT_CLIP_HASH_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint64_t clip_hash_bytes(const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif
