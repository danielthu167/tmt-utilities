// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Clipboard listener side of Clip on Windows. No Win32 types: the owner window is a
 * void * so the C++ controller can pass its HWND.
 */
#ifndef TMT_CLIP_WATCHER_WINDOWS_H
#define TMT_CLIP_WATCHER_WINDOWS_H

#include "clip_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CLIP_WATCH_TEXT = 1,    /* buf holds UTF-8 text */
    CLIP_WATCH_FILES = 2,   /* buf holds UTF-8 paths, one per line; count = paths */
    CLIP_WATCH_IMAGE = 3    /* buf holds a PNG; width and height = pixels */
} ClipWatchKind;

typedef struct {
    ClipWatchKind kind;
    size_t len;
    uint32_t count;
    uint32_t width;
    uint32_t height;
    char source[CLIP_SOURCE_MAX];   /* executable name of the clipboard owner, may be empty */
} ClipWatchRead;

/* Starts / stops WM_CLIPBOARDUPDATE delivery to the window. start returns 0 on success. */
int clip_watch_start(void *window);
void clip_watch_stop(void *window);

/* Reads the current clipboard into buf (cap bytes, NUL-terminated; give CLIP_MAX_ITEM_BYTES + 1).
 * A file list wins over text and text over an image (spreadsheets put text plus a rendered
 * picture on the clipboard, and the text is what was copied). An image is taken from the "PNG"
 * format as it is, else from CF_DIBV5 / CF_DIB encoded as PNG; COM must be initialised.
 * Returns 1 when there is something to record; 0 for nothing, an unsupported format, an item
 * over CLIP_MAX_ITEM_BYTES, an item flagged ExcludeClipboardContentFromMonitorProcessing or
 * CanIncludeInClipboardHistory=0, or Clip's own write (clip_watch_write_*). */
int clip_watch_read(ClipWatchRead *r, char *buf, size_t cap);

/* Puts an item back on the clipboard, tagged with a private marker so the listener skips it.
 * 0 on success. */
int clip_watch_write_text(void *window, const char *utf8, size_t len);
int clip_watch_write_files(void *window, const char *lines, size_t len);
/* Writes the PNG under the "PNG" format plus a 32-bit CF_DIB for programs that read only that. */
int clip_watch_write_image(void *window, const void *png, size_t len);

#ifdef __cplusplus
}
#endif

#endif
