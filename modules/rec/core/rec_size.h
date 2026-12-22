// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Encoder output size: aspect kept, never upscaled, capped per codec, even sides. */
#ifndef TMT_REC_SIZE_H
#define TMT_REC_SIZE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define REC_MAX_SIDE_H264 4096u
#define REC_MAX_SIDE_HEVC 8192u

typedef struct {
    uint32_t width, height;
} RecSize;

/* {0,0} when width, height or max_side is 0. Otherwise both sides are even and >= 2. */
RecSize rec_fit_size(uint32_t width, uint32_t height, uint32_t max_side);

#ifdef __cplusplus
}
#endif

#endif
