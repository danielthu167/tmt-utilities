// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include "snap_platform.h"

#include <stdlib.h>

/// Owns one SCStream of a small region. Main-thread API; frames arrive on a
/// serial queue and are handed to the main queue.
API_AVAILABLE(macos(14.0))
@interface SnapLiveStream : NSObject <SCStreamOutput, SCStreamDelegate>
@property (nonatomic) BOOL stopped;
@property (nonatomic) BOOL failed;   // main thread; the owner restarts the stream
@end

API_AVAILABLE(macos(14.0))
@implementation SnapLiveStream {
    SnapLiveFrameCallback _cb;
    void *_ctx;
    SCStream *_stream;
    SCStreamConfiguration *_config;
    dispatch_queue_t _queue;
    BOOL _updating;
    BOOL _hasPending;
    SnapRect _pending;
    SnapRect _applied;             // source of the configuration now producing frames
    CMSampleBufferRef _shown;      // keeps the shown frame's surface out of the pool
}

- (void)dealloc
{
    if (_shown)
        CFRelease(_shown);
}

- (instancetype)initWithCallback:(SnapLiveFrameCallback)cb ctx:(void *)ctx
{
    if ((self = [super init])) {
        _cb = cb;
        _ctx = ctx;
        _queue = dispatch_queue_create("com.tmt.utilities.snap.loupe", DISPATCH_QUEUE_SERIAL);
    }
    return self;
}

- (void)startOnDisplay:(uint32_t)displayID
                source:(SnapRect)source
                 width:(uint32_t)width
                height:(uint32_t)height
               exclude:(NSSet<NSNumber *> *)excludeIDs
{
    SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
    config.sourceRect = CGRectMake(source.x, source.y, source.w, source.h);
    config.width = width;
    config.height = height;
    config.showsCursor = NO;
    config.minimumFrameInterval = CMTimeMake(1, 60);
    config.queueDepth = 3;
    config.pixelFormat = kCVPixelFormatType_32BGRA;
    config.captureResolution = SCCaptureResolutionBest;   // true pixels, not a 1x resample
    _config = config;
    _applied = source;

    __weak SnapLiveStream *weakSelf = self;
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent *content, NSError *error) {
        (void)error;
        dispatch_async(dispatch_get_main_queue(), ^{
            SnapLiveStream *strongSelf = weakSelf;
            if (!strongSelf || strongSelf.stopped)
                return;
            SCDisplay *display = nil;
            for (SCDisplay *candidate in content.displays) {
                if (candidate.displayID == displayID)
                    display = candidate;
            }
            if (!display) {
                strongSelf.failed = YES;
                return;
            }
            // Only the selection overlays are left out (they dim the screen
            // and hold the loupe itself); everything else stays.
            NSMutableArray<SCWindow *> *excluded = [NSMutableArray array];
            for (SCWindow *window in content.windows) {
                if ([excludeIDs containsObject:@(window.windowID)])
                    [excluded addObject:window];
            }
            SCContentFilter *filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:excluded];
            [strongSelf openWithFilter:filter];
        });
    }];
}

- (void)openWithFilter:(SCContentFilter *)filter
{
    _stream = [[SCStream alloc] initWithFilter:filter configuration:_config delegate:self];
    NSError *error = nil;
    if (![_stream addStreamOutput:self type:SCStreamOutputTypeScreen sampleHandlerQueue:_queue error:&error]) {
        NSLog(@"Snap: loupe stream output failed: %@", error);
        _stream = nil;
        self.failed = YES;
        return;
    }
    __weak SnapLiveStream *weakSelf = self;
    [_stream startCaptureWithCompletionHandler:^(NSError *startError) {
        if (!startError)
            return;
        NSLog(@"Snap: loupe stream did not start: %@", startError);
        dispatch_async(dispatch_get_main_queue(), ^{ weakSelf.failed = YES; });
    }];
    if (_hasPending)
        [self applyPending];
}

- (void)moveTo:(SnapRect)source
{
    _pending = source;
    _hasPending = YES;
    if (_stream && !_updating)
        [self applyPending];
}

/// One update in flight at a time; the latest source wins.
- (void)applyPending
{
    _hasPending = NO;
    _updating = YES;
    SnapRect next = _pending;
    _config.sourceRect = CGRectMake(next.x, next.y, next.w, next.h);
    __weak SnapLiveStream *weakSelf = self;
    [_stream updateConfiguration:_config completionHandler:^(NSError *error) {
        dispatch_async(dispatch_get_main_queue(), ^{
            SnapLiveStream *strongSelf = weakSelf;
            if (!strongSelf || strongSelf.stopped)
                return;
            if (!error)
                strongSelf->_applied = next;
            strongSelf->_updating = NO;
            if (strongSelf->_hasPending)
                [strongSelf applyPending];
        });
    }];
}

- (void)stop
{
    self.stopped = YES;
    [_stream stopCaptureWithCompletionHandler:^(NSError *error) { (void)error; }];
    _stream = nil;
    if (_shown) {
        CFRelease(_shown);
        _shown = NULL;
    }
}

- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer ofType:(SCStreamOutputType)type
{
    (void)stream;
    if (type != SCStreamOutputTypeScreen)
        return;
    // Idle/blank frames carry no new pixels.
    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, false);
    if (attachments && CFArrayGetCount(attachments) > 0) {
        NSDictionary *info = (__bridge NSDictionary *)CFArrayGetValueAtIndex(attachments, 0);
        NSNumber *status = info[SCStreamFrameInfoStatus];
        if (status && status.integerValue != SCFrameStatusComplete)
            return;
    }
    CVPixelBufferRef pixels = CMSampleBufferGetImageBuffer(sampleBuffer);
    IOSurfaceRef surface = pixels ? CVPixelBufferGetIOSurface(pixels) : NULL;
    if (!surface)
        return;
    CFRetain(sampleBuffer);
    dispatch_async(dispatch_get_main_queue(), ^{
        if (self.stopped) {
            CFRelease(sampleBuffer);
            return;
        }
        // The previous frame goes back to the pool only once this one is shown.
        CMSampleBufferRef previous = self->_shown;
        self->_shown = sampleBuffer;
        self->_cb((void *)surface, self->_applied, self->_ctx);
        if (previous)
            CFRelease(previous);
    });
}

- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error
{
    (void)stream;
    NSLog(@"Snap: loupe stream stopped: %@", error);
    __weak SnapLiveStream *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ weakSelf.failed = YES; });
}

@end

struct SnapLiveView {
    void *stream;   // SnapLiveStream, retained
};

SnapLiveView *snap_live_view_start(uint32_t display_id, SnapRect source, uint32_t width_px, uint32_t height_px,
                                   const uint32_t *exclude_window_ids, size_t exclude_count,
                                   SnapLiveFrameCallback cb, void *ctx)
{
    if (@available(macOS 14.0, *)) {
        if (!cb || width_px == 0 || height_px == 0)
            return NULL;
        SnapLiveView *view = calloc(1, sizeof(*view));
        if (!view)
            return NULL;
        NSMutableSet<NSNumber *> *excludeIDs = [NSMutableSet setWithCapacity:exclude_count];
        for (size_t i = 0; i < exclude_count; i++)
            [excludeIDs addObject:@(exclude_window_ids[i])];
        SnapLiveStream *stream = [[SnapLiveStream alloc] initWithCallback:cb ctx:ctx];
        [stream startOnDisplay:display_id source:source width:width_px height:height_px exclude:excludeIDs];
        view->stream = (__bridge_retained void *)stream;
        return view;
    }
    return NULL;
}

void snap_live_view_move(SnapLiveView *view, SnapRect source)
{
    if (!view)
        return;
    if (@available(macOS 14.0, *))
        [(__bridge SnapLiveStream *)view->stream moveTo:source];
}

int snap_live_view_failed(const SnapLiveView *view)
{
    if (!view)
        return 0;
    if (@available(macOS 14.0, *))
        return ((__bridge SnapLiveStream *)view->stream).failed ? 1 : 0;
    return 1;
}

void snap_live_view_stop(SnapLiveView *view)
{
    if (!view)
        return;
    if (@available(macOS 14.0, *)) {
        SnapLiveStream *stream = (__bridge_transfer SnapLiveStream *)view->stream;
        [stream stop];
    }
    free(view);
}
