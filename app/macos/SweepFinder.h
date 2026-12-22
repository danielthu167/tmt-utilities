// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, SweepFinderResult) {
    SweepFinderTrashed,
    SweepFinderCancelled,   // the user cancelled Finder's password prompt
    SweepFinderDenied,      // Automation of Finder is not allowed
    SweepFinderFailed,
};

/// YES when the bundle at url is not ours to rename (another owner, or no write access to it
/// or its folder): only Finder, with its own admin prompt, can move it to the Trash.
BOOL SweepBundleNeedsFinder(NSURL *url);

/// YES for errors of a move to the Trash that Finder may get past: EACCES / EPERM.
BOOL SweepErrorIsPermission(NSError *_Nullable error);

/// Blocking, off the main thread. Checks Automation of Finder first (macOS shows its own
/// prompt when it was never asked; no alert of ours in that step), then sends Finder the
/// delete event (core/delo) for url and waits; Finder asks for an admin password if needed.
/// When Finder is not running (procNotFound) it is launched once and the event sent again.
/// *code (optional) gets the Apple Event / OS error. Trashed exactly when url no longer exists
/// afterwards (also after a timeout or another error, once Finder did move it).
SweepFinderResult SweepFinderTrash(NSURL *url, OSStatus *_Nullable code);

NS_ASSUME_NONNULL_END
