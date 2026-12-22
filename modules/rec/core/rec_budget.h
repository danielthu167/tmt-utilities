// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Encoder bit rate for a frame size and rate, and the disk space a recording needs. */
#ifndef TMT_REC_BUDGET_H
#define TMT_REC_BUDGET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define REC_VIDEO_BITRATE_MIN 2000000u
#define REC_VIDEO_BITRATE_MAX 60000000u
/* Always left free on the volume, whatever the recording needs. */
#define REC_SPACE_RESERVE_BYTES (64ull * 1024ull * 1024ull)
/* Free space wanted before a recording starts / while it runs, as seconds of recording. */
#define REC_SPACE_START_SECONDS 60u
#define REC_SPACE_RUN_SECONDS 10u

/* H.264 bits per second for screen content: 0.1 bit per pixel per frame, kept within
 * REC_VIDEO_BITRATE_MIN..MAX. 0 when a side or fps is 0. */
uint32_t rec_video_bitrate(uint32_t width, uint32_t height, uint32_t fps);

/* Bytes `seconds` of recording at these bit rates take, plus REC_SPACE_RESERVE_BYTES. */
uint64_t rec_space_needed(uint32_t video_bps, uint32_t audio_bps, uint32_t seconds);

/* 1 when free_bytes covers rec_space_needed(...). */
int rec_space_enough(uint64_t free_bytes, uint32_t video_bps, uint32_t audio_bps, uint32_t seconds);

#ifdef __cplusplus
}
#endif

#endif
