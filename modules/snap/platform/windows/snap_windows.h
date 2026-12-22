// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Windows-only helpers the Snap app layer needs beside snap_platform.h. No Win32 types. */
#ifndef TMT_SNAP_WINDOWS_H
#define TMT_SNAP_WINDOWS_H

#include "snap_overlay_logic.h"
#include "snap_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Makes the calling thread per-monitor DPI aware (V2), so window and screen coordinates are
 * physical pixels. Returns an opaque token for snap_windows_dpi_leave. */
void *snap_windows_dpi_enter(void);
void snap_windows_dpi_leave(void *token);

/* Fills monitors (virtual-screen pixels, id = display id for snap_capture_display*). Returns the count. */
size_t snap_windows_monitors(SnapMonitorInfo *out, size_t capacity);

/* The frame snap_capture_window captures (the window without its shadow), virtual-screen
 * pixels. 1 on success. */
int snap_windows_window_frame(uint32_t window_id, SnapRect *out);

/* The whole virtual screen as it is now, without the pointer: the frozen picture the area
 * picker works on. *frame gets its position and size in virtual-screen pixels. NULL on failure;
 * release with snap_image_release. */
SnapImage *snap_windows_grab_virtual_screen(SnapRect *frame);

/* Pixels per point of a monitor (its DPI / 96), 1 when unknown. */
double snap_windows_monitor_scale(uint32_t monitor_id);

#ifdef __cplusplus
}
#endif

#endif
