// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Terminal apps paste the clipboard as text, and VS Code's integrated terminal reads nothing
/// else: a pick of several images made for one also lists its images as files (clip_terminal.h).
@interface ClipTerminalPaste : NSObject
/// YES for terminal apps and code editors with a built-in terminal, by exact bundle id.
/// SSH clients are not hosts: a local path means nothing on a remote shell.
+ (BOOL)isTerminalHost:(nullable NSString *)bundleID;
/// One item per PNG, in order: the PNG and the file URL of its copy written as
/// `<directory>/clip-<n>.png` (n from 1); the first item also carries every copy's path as one
/// line of text (clip_terminal_paths_line). nil when `pngs` is empty, a copy cannot be written
/// or the line cannot be built. Clip's marker is left to the caller.
+ (nullable NSArray<NSPasteboardItem *> *)itemsForImagePNGs:(NSArray<NSData *> *)pngs
                                                   directory:(NSString *)directory;
/// One item for a pick mixing images and text (clip_pick_is_mixed), parts in pick order: an
/// NSString is a text card, an NSData a PNG copied to `<directory>/clip-<n>.png` (n counts the
/// images from 1). The item carries RTFD, with each image as an attachment, and a plain text
/// line per part, each image given as its escaped path (clip_terminal_paths_line). nil when
/// `parts` is empty or a copy or path cannot be written. Marker and concealment are left to
/// the caller.
+ (nullable NSPasteboardItem *)itemForMixedParts:(NSArray *)parts directory:(NSString *)directory;
/// The same parts for a terminal, one paste per run (clip_paste_runs): images as one line of
/// their copies' paths, text joined by "\n". nil unless images and text, or on a write failure.
+ (nullable NSArray<NSString *> *)terminalPastesForMixedParts:(NSArray *)parts directory:(NSString *)directory;
/// The same runs as pasteboard items for apps that drop RTFD: one string item per text run, one
/// PNG item per image (plus its copy's file URL when the run has several).
+ (nullable NSArray<NSArray<NSPasteboardItem *> *> *)pastesForMixedParts:(NSArray *)parts
                                                                directory:(NSString *)directory;
@end

NS_ASSUME_NONNULL_END
