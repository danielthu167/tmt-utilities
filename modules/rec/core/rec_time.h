// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Elapsed recording time as locale-neutral text: "MM:SS", or "H:MM:SS" from one hour. */
#ifndef TMT_REC_TIME_H
#define TMT_REC_TIME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0 on success; -1 when buf is too small (buf is then ""). */
int rec_format_elapsed(uint64_t ms, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
