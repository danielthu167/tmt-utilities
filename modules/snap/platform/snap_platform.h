// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Screen capture for Snap. One implementation per OS under platform/<os>/.
 * Neutral C: no OS types. Images are opaque and owned by the caller once
 * returned (release with snap_image_release).
 */
#ifndef TMT_SNAP_PLATFORM_H
#define TMT_SNAP_PLATFORM_H

#include "snap_geometry.h"
#include "snap_output.h"
#include "snap_receipt.h"
#include "snap_window.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SNAP_OK = 0,
    SNAP_ERR_UNSUPPORTED = -1,   /* OS too old for capture */
    SNAP_ERR_NO_DISPLAY = -2,    /* display id not found (disconnected) */
    SNAP_ERR_CAPTURE = -3,       /* OS capture call failed */
    SNAP_ERR_IO = -4,            /* file could not be written */
    SNAP_ERR_INVALID = -5        /* bad argument */
} SnapStatus;

typedef struct SnapImage SnapImage;

/* Called once on the UI thread. image is owned by the callee (NULL on error);
 * detail is an OS-provided description or NULL, valid only during the call. */
typedef void (*SnapCaptureCallback)(SnapImage *image, int status, const char *detail, void *ctx);

int snap_platform_supported(void);
/* 1 when screen capture is already allowed; never prompts. */
int snap_permission_granted(void);
/* Asks the OS (prompts at most once per app); 1 when allowed afterwards. */
int snap_permission_request(void);

/* Captures one display at width_px x height_px without the cursor. Everything
 * on screen is kept, this app's own windows (status item, Clip picker) too. */
void snap_capture_display(uint32_t display_id, uint32_t width_px, uint32_t height_px,
                          SnapCaptureCallback cb, void *ctx);

/* Captures the live region source (points, display-local, origin top-left; see
 * snap_capture_rect_for) of one display at width_px x height_px, without the
 * cursor and without the exclude_count OS window ids in exclude_window_ids
 * (the selection overlays). */
void snap_capture_display_rect(uint32_t display_id, SnapRect source, uint32_t width_px, uint32_t height_px,
                               const uint32_t *exclude_window_ids, size_t exclude_count,
                               SnapCaptureCallback cb, void *ctx);

/* Live view of a small display region (the Dynamic-mode loupe). */
typedef struct SnapLiveView SnapLiveView;

/* Called on the UI thread for every new frame. frame is the OS frame handle
 * (macOS: IOSurfaceRef; Windows: a SnapImage); its pixels stay valid until the next callback or
 * stop, retain it to keep the handle longer. source is the region this frame
 * was captured from (it lags snap_live_view_move by a few frames). */
typedef void (*SnapLiveFrameCallback)(void *frame, SnapRect source, void *ctx);

/* Streams source (points, display-local, origin top-left) of one display at
 * width_px x height_px, without the cursor and without the exclude_count OS
 * window ids. NULL when unsupported or out of memory; frames may start later
 * (or never, e.g. without permission). */
SnapLiveView *snap_live_view_start(uint32_t display_id, SnapRect source, uint32_t width_px, uint32_t height_px,
                                   const uint32_t *exclude_window_ids, size_t exclude_count,
                                   SnapLiveFrameCallback cb, void *ctx);

/* Follows a new source of the same size. Coalesced: while an update is in
 * flight only the latest source is kept. */
void snap_live_view_move(SnapLiveView *view, SnapRect source);

/* 1 once the stream could not start or stopped on an error; the caller then
 * stops it and starts a new one. */
int snap_live_view_failed(const SnapLiveView *view);

/* Stops and frees view; no callback runs after this returns. NULL is ignored. */
void snap_live_view_stop(SnapLiveView *view);

/* On-screen windows front to back, frames in global top-left points: app
 * windows, menu bar or taskbar, Dock, open menus/popovers, this app's windows. Skips
 * fully transparent or empty windows, desktop elements, anything at or above
 * the screen-saver level, and the exclude_count ids. The pinned_count ids in
 * pinned_window_ids (app-supplied, e.g. a fullscreen view at screen-saver
 * level) bypass the level and screen-sized system layer rules. Returns how
 * many were written (at most capacity). Reads window metadata only. */
size_t snap_list_windows(SnapWindowInfo *out, size_t capacity,
                         const uint32_t *exclude_window_ids, size_t exclude_count,
                         const uint32_t *pinned_window_ids, size_t pinned_count);

/* Captures one window by id on its own: parts covered by other windows
 * included, no shadow, transparent outside its shape, at scale pixels per
 * point. cb on the UI thread as for snap_capture_display. */
void snap_capture_window(uint32_t window_id, double scale, SnapCaptureCallback cb, void *ctx);

/* Region under global (top-left points) inside process pid's window whose
 * frame is window (see snap_element_pick; floating = SNAP_WINDOW_FLOATING
 * set). 1 with *out (global top-left points) when a region smaller than the
 * window was found; 0 for the whole window, no answer or no permission.
 * Blocks up to ~50 ms per OS query: call it off the UI thread. */
int snap_element_at(int32_t pid, SnapPoint global, SnapRect window, int floating, SnapRect *out);

/* NULL when rect is empty or outside the image. */
SnapImage *snap_image_crop(const SnapImage *image, SnapPixelRect rect);
/* width x height copy of image, high-quality (Lanczos) resampling. NULL on a
 * bad size (0 or above SNAP_OUTPUT_MAX_SIDE) or failure. */
SnapImage *snap_image_scale(const SnapImage *image, uint32_t width, uint32_t height);
uint32_t snap_image_width(const SnapImage *image);
uint32_t snap_image_height(const SnapImage *image);
/* PNG at path; scale sets the DPI (72 * scale) so viewers show point size. */
int snap_image_write_png(const SnapImage *image, const char *path, double scale);
/* PNG + TIFF on the clipboard, plus file_path's file URL when not NULL (Photos
 * and Finder paste files, not image data); scale sets the point size (pixels / scale). */
int snap_image_copy_to_clipboard(const SnapImage *image, double scale, const char *file_path);
/* image on a receipt: torn zig-zag top and bottom edges, soft shadow, neutral
 * margin (snap_receipt.h). NULL when image is NULL, too small or too large. */
SnapImage *snap_image_receipt(const SnapImage *image);
/* Image file (PNG, JPEG, TIFF...) at path; *scale (when not NULL) gets its
 * pixels per point from the file's DPI, 1 when it has none. NULL on error. */
SnapImage *snap_image_read(const char *path, double *scale);
/* Image on the clipboard (PNG or TIFF), *scale as for snap_image_read. NULL
 * when the clipboard holds no image. */
SnapImage *snap_image_from_clipboard(double *scale);
void snap_image_release(SnapImage *image);

#ifdef __cplusplus
}
#endif

#endif
