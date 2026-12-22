// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, BreakMusicKind) {
    BreakMusicKindNone,
    BreakMusicKindAudio,
    BreakMusicKindPlaylist,
    BreakMusicKindApp,
};

/// The break music: one local audio file, playlist file or app, kept as a bookmark in defaults
/// (break.music.bookmark) so it follows moves and renames; opened with NSWorkspace in the
/// background. Never streams, never controls playback.
@interface BreakMusic : NSObject

/// Audio, playlist, application bundle.
+ (NSArray<UTType *> *)allowedTypes;
/// From NSURLContentTypeKey; a non-file URL or any other type is None.
+ (BreakMusicKind)kindOfURL:(NSURL *)url;

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// break.music.enabled: open the music when a break starts.
@property (nonatomic) BOOL playOnBreak;

/// Stores url as the choice; NO (nothing stored) for a kind of None.
- (BOOL)chooseURL:(NSURL *)url;
/// nil when nothing is chosen or the item is gone.
- (nullable NSURL *)resolvedURL;
/// File name, or the app's name; nil when nothing resolves.
- (nullable NSString *)displayName;
/// A bookmark is stored (even if its item is gone).
- (BOOL)hasChoice;
- (void)clear;
/// Opens the item without activating it (an app is just launched); completion on the main queue.
- (void)openWithCompletion:(nullable void (^)(BOOL opened))completion;

@end

NS_ASSUME_NONNULL_END
