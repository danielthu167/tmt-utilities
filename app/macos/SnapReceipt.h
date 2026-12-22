// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Snap's receipt frame from outside the app: the command line (`TMT Snap receipt …`, run by
/// main before anything starts) and the URL `<scheme>://receipt` (a web page that put a bill
/// image on the clipboard). Both frame the image (snap_image_receipt), save a PNG and copy it.

/// A new screenshot file name on the Desktop (snap.file.prefix …), nil when none is free.
NSString *_Nullable SnapNewDesktopPath(void);

/// When argv is a Snap command line (snap_cli_parse): runs it, prints to stdout/stderr and
/// returns its exit code. -1 when argv is an ordinary app launch.
int SnapReceiptHandleCommandLine(int argc, const char *_Nonnull const argv[_Nonnull]);

/// The URL action: the clipboard image framed, saved to the Desktop and copied back. The saved
/// path, or nil with *error set to a localized reason.
NSString *_Nullable SnapReceiptFromClipboard(NSString *_Nullable *_Nullable error);

NS_ASSUME_NONNULL_END
