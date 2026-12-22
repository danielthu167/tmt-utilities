// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, RecTargetKind) { RecTargetDisplay, RecTargetWindow, RecTargetArea };

/// What to record. Area rects are display-local, top-left points (what the
/// ScreenCaptureKit sourceRect expects).
@interface RecTarget : NSObject
@property (nonatomic) RecTargetKind kind;
@property (nonatomic) uint32_t displayID;     // Display / Area
@property (nonatomic) uint32_t windowID;      // Window
@property (nonatomic) CGRect areaPoints;      // Area: display-local, top-left points
@property (nonatomic) CGFloat scale;          // backing scale of that display
@end

/// ScreenCaptureKit -> AVAssetWriter, with system audio and an optional
/// microphone track. One instance per recording.
@interface RecRecorder : NSObject

- (instancetype)initWithTarget:(RecTarget *)target
                           url:(NSURL *)url
                          hevc:(BOOL)hevc
                   systemAudio:(BOOL)systemAudio
                    microphone:(BOOL)microphone
                excludeWindows:(NSArray<NSNumber *> *)windowIDs NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Main-thread callbacks.
@property (nonatomic, copy, nullable) dispatch_block_t onFirstFrame;
@property (nonatomic, copy, nullable) void (^onFailure)(NSString *_Nullable detail);

/// Asynchronous; a failure is reported through onFailure.
- (void)start;
/// Stops capture and finalizes the file. savedURL is nil when nothing was
/// recorded or writing failed. Completion runs on the main thread, once per
/// call; a repeated call gets (nil, nil) since the first one owns the file.
- (void)stopWithCompletion:(void (^)(NSURL *_Nullable savedURL, NSString *_Nullable error))completion;

/// Asks for microphone access when not decided yet. Completion on the main thread.
+ (void)requestMicrophoneAccess:(void (^)(BOOL granted))completion;

@end

NS_ASSUME_NONNULL_END
