// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_budget.h"

uint32_t rec_video_bitrate(uint32_t width, uint32_t height, uint32_t fps)
{
    uint64_t bits;
    if (width == 0 || height == 0 || fps == 0)
        return 0;
    bits = (uint64_t)width * height * fps / 10u;
    if (bits < REC_VIDEO_BITRATE_MIN)
        bits = REC_VIDEO_BITRATE_MIN;
    if (bits > REC_VIDEO_BITRATE_MAX)
        bits = REC_VIDEO_BITRATE_MAX;
    return (uint32_t)bits;
}

uint64_t rec_space_needed(uint32_t video_bps, uint32_t audio_bps, uint32_t seconds)
{
    uint64_t bits_per_second = (uint64_t)video_bps + audio_bps;
    return bits_per_second / 8u * seconds + REC_SPACE_RESERVE_BYTES;
}

int rec_space_enough(uint64_t free_bytes, uint32_t video_bps, uint32_t audio_bps, uint32_t seconds)
{
    return free_bytes >= rec_space_needed(video_bps, audio_bps, seconds) ? 1 : 0;
}
