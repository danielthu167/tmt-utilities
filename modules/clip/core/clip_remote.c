// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_remote.h"

int clip_remote_should_add_image_data(int from_other_device, int is_image, int has_image_data)
{
    return from_other_device && is_image && !has_image_data;
}

int clip_remote_source_fits(uint64_t bytes)
{
    return bytes > 0 && bytes <= CLIP_REMOTE_MAX_SOURCE_BYTES;
}

int clip_remote_tiff_fits(uint32_t width, uint32_t height)
{
    uint64_t pixels = (uint64_t)width * (uint64_t)height;
    return pixels > 0 && pixels <= CLIP_REMOTE_TIFF_MAX_PIXELS;
}
