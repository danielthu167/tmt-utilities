// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* The live loupe is not implemented on Windows: starting a view reports "unavailable". */
#include "snap_platform.h"

SnapLiveView *snap_live_view_start(uint32_t display_id, SnapRect source, uint32_t width_px, uint32_t height_px,
                                   const uint32_t *exclude_window_ids, size_t exclude_count,
                                   SnapLiveFrameCallback cb, void *ctx)
{
    (void)display_id; (void)source; (void)width_px; (void)height_px;
    (void)exclude_window_ids; (void)exclude_count; (void)cb; (void)ctx;
    return NULL;
}

void snap_live_view_move(SnapLiveView *view, SnapRect source) { (void)view; (void)source; }

int snap_live_view_failed(const SnapLiveView *view)
{
    (void)view;
    return 1;
}

void snap_live_view_stop(SnapLiveView *view) { (void)view; }
