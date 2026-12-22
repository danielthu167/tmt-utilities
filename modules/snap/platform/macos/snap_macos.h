// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* macOS-only bridge between SnapImage and CoreGraphics; app/macos uses it to draw frozen frames. */
#ifndef TMT_SNAP_MACOS_H
#define TMT_SNAP_MACOS_H

#include "snap_platform.h"

#include <CoreGraphics/CoreGraphics.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Retains image; NULL when image is NULL. */
SnapImage *snap_image_create_with_cgimage(CGImageRef image);
/* Borrowed reference, valid until snap_image_release. */
CGImageRef snap_image_cgimage(const SnapImage *image);
/* PNG bytes as copied to the clipboard, DPI 72 * scale. Caller releases; NULL on error. */
CFDataRef snap_image_png_data(const SnapImage *image, double scale);
/* snap_image_from_clipboard from the named pasteboard; NULL name = the general one. */
SnapImage *snap_image_from_pasteboard(const char *pasteboard_name, double *scale);
/* snap_image_copy_to_clipboard onto the named pasteboard; NULL name = the general one. */
int snap_image_copy_to_pasteboard(const SnapImage *image, double scale, const char *file_path,
                                  const char *pasteboard_name);

#ifdef __cplusplus
}
#endif

#endif
