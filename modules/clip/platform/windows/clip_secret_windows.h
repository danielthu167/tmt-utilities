// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* DPAPI wrapper for Password-kind items (CLIP_ITEM_ENCRYPTED). Bound to the Windows user. */
#ifndef TMT_CLIP_SECRET_WINDOWS_H
#define TMT_CLIP_SECRET_WINDOWS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Both return 0 on success and set *out_len; -1 on failure or when out (cap bytes) is too small. */
int clip_secret_protect(const unsigned char *in, size_t len, unsigned char *out, size_t cap, size_t *out_len);
int clip_secret_unprotect(const unsigned char *in, size_t len, unsigned char *out, size_t cap, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif
