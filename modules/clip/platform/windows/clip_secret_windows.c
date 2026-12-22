// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_secret_windows.h"

#include <windows.h>
#include <wincrypt.h>
#include <string.h>

static int copy_out(DATA_BLOB *blob, unsigned char *out, size_t cap, size_t *out_len, int wipe)
{
    int ok = blob->cbData <= cap;
    if (ok) {
        memcpy(out, blob->pbData, blob->cbData);
        *out_len = blob->cbData;
    }
    if (wipe)
        SecureZeroMemory(blob->pbData, blob->cbData);
    LocalFree(blob->pbData);
    return ok ? 0 : -1;
}

int clip_secret_protect(const unsigned char *in, size_t len, unsigned char *out, size_t cap, size_t *out_len)
{
    DATA_BLOB src, dst;
    if (len > 0xffffffffu)
        return -1;
    src.cbData = (DWORD)len;
    src.pbData = (BYTE *)in;
    if (!CryptProtectData(&src, L"TMT Clip", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &dst))
        return -1;
    return copy_out(&dst, out, cap, out_len, 0);
}

int clip_secret_unprotect(const unsigned char *in, size_t len, unsigned char *out, size_t cap, size_t *out_len)
{
    DATA_BLOB src, dst;
    if (len > 0xffffffffu)
        return -1;
    src.cbData = (DWORD)len;
    src.pbData = (BYTE *)in;
    if (!CryptUnprotectData(&src, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &dst))
        return -1;
    return copy_out(&dst, out, cap, out_len, 1);
}
