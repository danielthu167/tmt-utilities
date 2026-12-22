// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "RecRecorder.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include "rec_size.h"

#include <math.h>

@implementation RecTarget
@end

@interface RecRecorder () <SCStreamOutput, SCStreamDelegate, AVCaptureAudioDataOutputSampleBufferDelegate>
@end

@implementation RecRecorder {
    RecTarget *_target;
    NSURL *_url;
    BOOL _hevc, _systemAudio, _microphone;
    NSArray<NSNumber *> *_excludeIDs;

    dispatch_queue_t _queue;   // every sample handler and every writer call

    SCStream *_stream;
    AVCaptureSession *_micSession;
    AVCaptureAudioDataOutput *_micOutput;

    // Touched on _queue only.
    AVAssetWriter *_writer;
    AVAssetWriterInput *_videoInput, *_audioInput, *_micInput;
    BOOL _sessionStarted;
    BOOL _stopping;
    CMTime _sessionStart;

    // Main thread only.
    BOOL _stopRequested;
    BOOL _failed;
}

- (instancetype)initWithTarget:(RecTarget *)target
                           url:(NSURL *)url
                          hevc:(BOOL)hevc
                   systemAudio:(BOOL)systemAudio
                    microphone:(BOOL)microphone
                excludeWindows:(NSArray<NSNumber *> *)windowIDs
{
    if ((self = [super init])) {
        _target = target;
        _url = url;
        _hevc = hevc;
        _systemAudio = systemAudio;
        _microphone = microphone;
        _excludeIDs = [windowIDs copy];
        _queue = dispatch_queue_create("com.tmt.utilities.rec", DISPATCH_QUEUE_SERIAL);
        _sessionStart = kCMTimeInvalid;
    }
    return self;
}

#pragma mark - Permission

+ (void)requestMicrophoneAccess:(void (^)(BOOL granted))completion
{
    AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    if (status == AVAuthorizationStatusAuthorized) {
        completion(YES);
        return;
    }
    if (status != AVAuthorizationStatusNotDetermined) {
        completion(NO);
        return;
    }
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
        dispatch_async(dispatch_get_main_queue(), ^{ completion(granted); });
    }];
}

#pragma mark - Start

- (void)failOnMain:(nullable NSString *)detail
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (self->_failed || self->_stopRequested)
            return;
        self->_failed = YES;
        if (self.onFailure)
            self.onFailure(detail);
    });
}

- (void)start
{
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent *content, NSError *error) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self->_stopRequested)
                return;
            if (!content) {
                [self failOnMain:error.localizedDescription];
                return;
            }
            [self startWithContent:content];
        });
    }];
}

- (nullable SCDisplay *)displayIn:(SCShareableContent *)content
{
    for (SCDisplay *display in content.displays) {
        if (display.displayID == _target.displayID)
            return display;
    }
    return nil;
}

- (void)startWithContent:(SCShareableContent *)content
{
    CGFloat scale = _target.scale > 0 ? _target.scale : 1;
    SCContentFilter *filter = nil;
    CGSize points = CGSizeZero;
    BOOL useSourceRect = NO;

    if (_target.kind == RecTargetWindow) {
        SCWindow *window = nil;
        for (SCWindow *each in content.windows) {
            if (each.windowID == _target.windowID) {
                window = each;
                break;
            }
        }
        if (!window) {
            [self failOnMain:nil];
            return;
        }
        filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:window];
        points = window.frame.size;
    } else {
        SCDisplay *display = [self displayIn:content];
        if (!display) {
            [self failOnMain:nil];
            return;
        }
        NSMutableArray<SCWindow *> *excluded = [NSMutableArray array];
        for (SCWindow *each in content.windows) {
            if ([_excludeIDs containsObject:@(each.windowID)])
                [excluded addObject:each];
        }
        filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:excluded];
        if (_target.kind == RecTargetArea) {
            points = _target.areaPoints.size;
            useSourceRect = YES;
        } else {
            points = CGSizeMake(display.width, display.height);
        }
    }

    RecSize fit = rec_fit_size((uint32_t)llround(points.width * scale), (uint32_t)llround(points.height * scale),
                               _hevc ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
    if (fit.width == 0 || fit.height == 0) {
        [self failOnMain:nil];
        return;
    }

    SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
    config.width = fit.width;
    config.height = fit.height;
    if (useSourceRect)
        config.sourceRect = _target.areaPoints;
    config.minimumFrameInterval = CMTimeMake(1, 60);
    config.pixelFormat = kCVPixelFormatType_32BGRA;
    config.showsCursor = YES;
    config.queueDepth = 6;
    config.capturesAudio = _systemAudio;
    config.excludesCurrentProcessAudio = YES;
    config.sampleRate = 48000;
    config.channelCount = 2;

    NSError *writerError = nil;
    if (![self makeWriterWidth:fit.width height:fit.height error:&writerError]) {
        [self failOnMain:writerError.localizedDescription];
        return;
    }

    _stream = [[SCStream alloc] initWithFilter:filter configuration:config delegate:self];
    NSError *addError = nil;
    if (![_stream addStreamOutput:self type:SCStreamOutputTypeScreen sampleHandlerQueue:_queue error:&addError]) {
        [self failOnMain:addError.localizedDescription];
        return;
    }
    if (_systemAudio &&
        ![_stream addStreamOutput:self type:SCStreamOutputTypeAudio sampleHandlerQueue:_queue error:&addError]) {
        [self failOnMain:addError.localizedDescription];
        return;
    }
    if (_microphone)
        [self startMicrophone];

    [_stream startCaptureWithCompletionHandler:^(NSError *error) {
        if (error)
            [self failOnMain:error.localizedDescription];
    }];
}

static NSData *channel_layout(AudioChannelLayoutTag tag)
{
    AudioChannelLayout layout;
    memset(&layout, 0, sizeof(layout));
    layout.mChannelLayoutTag = tag;
    return [NSData dataWithBytes:&layout length:sizeof(layout)];
}

- (BOOL)makeWriterWidth:(uint32_t)width height:(uint32_t)height error:(NSError **)error
{
    AVAssetWriter *writer = [[AVAssetWriter alloc] initWithURL:_url
                                                      fileType:_hevc ? AVFileTypeQuickTimeMovie : AVFileTypeMPEG4
                                                         error:error];
    if (!writer)
        return NO;

    NSDictionary *video = @{
        AVVideoCodecKey: _hevc ? AVVideoCodecTypeHEVC : AVVideoCodecTypeH264,
        AVVideoWidthKey: @(width),
        AVVideoHeightKey: @(height),
    };
    AVAssetWriterInput *videoInput = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo
                                                                        outputSettings:video];
    videoInput.expectsMediaDataInRealTime = YES;
    if (![writer canAddInput:videoInput])
        return NO;
    [writer addInput:videoInput];

    AVAssetWriterInput *audioInput = nil;
    if (_systemAudio) {
        NSDictionary *audio = @{
            AVFormatIDKey: @(kAudioFormatMPEG4AAC),
            AVSampleRateKey: @48000,
            AVNumberOfChannelsKey: @2,
            AVChannelLayoutKey: channel_layout(kAudioChannelLayoutTag_Stereo),
            AVEncoderBitRateKey: @160000,
        };
        audioInput = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:audio];
        audioInput.expectsMediaDataInRealTime = YES;
        if ([writer canAddInput:audioInput])
            [writer addInput:audioInput];
        else
            audioInput = nil;
    }

    AVAssetWriterInput *micInput = nil;
    if (_microphone) {
        NSDictionary *mic = @{
            AVFormatIDKey: @(kAudioFormatMPEG4AAC),
            AVSampleRateKey: @48000,
            AVNumberOfChannelsKey: @1,
            AVChannelLayoutKey: channel_layout(kAudioChannelLayoutTag_Mono),
            AVEncoderBitRateKey: @96000,
        };
        micInput = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:mic];
        micInput.expectsMediaDataInRealTime = YES;
        if ([writer canAddInput:micInput])
            [writer addInput:micInput];
        else
            micInput = nil;
    }

    dispatch_sync(_queue, ^{
        self->_writer = writer;
        self->_videoInput = videoInput;
        self->_audioInput = audioInput;
        self->_micInput = micInput;
    });
    return YES;
}

/// A missing device or a failed input records without the mic, never fails.
- (void)startMicrophone
{
    AVCaptureDevice *device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeAudio];
    if (!device)
        return;
    NSError *error = nil;
    AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
    AVCaptureSession *session = [[AVCaptureSession alloc] init];
    AVCaptureAudioDataOutput *output = [[AVCaptureAudioDataOutput alloc] init];
    if (!input || ![session canAddInput:input] || ![session canAddOutput:output])
        return;
    [session addInput:input];
    [session addOutput:output];
    [output setSampleBufferDelegate:self queue:_queue];
    _micSession = session;
    _micOutput = output;
    // startRunning blocks: keep it off the main thread.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ [session startRunning]; });
}

#pragma mark - Samples (on _queue)

static BOOL frame_is_complete(CMSampleBufferRef buffer)
{
    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(buffer, false);
    if (!attachments || CFArrayGetCount(attachments) == 0)
        return NO;
    // Plain CF lookups: no boxed objects per frame on the capture hot path.
    CFDictionaryRef info = (CFDictionaryRef)CFArrayGetValueAtIndex(attachments, 0);
    CFNumberRef status = info ? (CFNumberRef)CFDictionaryGetValue(info, (__bridge CFStringRef)SCStreamFrameInfoStatus) : NULL;
    long value = -1;
    if (!status || !CFNumberGetValue(status, kCFNumberLongType, &value))
        return NO;
    return value == SCFrameStatusComplete;
}

- (void)appendBuffer:(CMSampleBufferRef)buffer to:(AVAssetWriterInput *)input
{
    // The writer encodes and writes on its own: it can fail between two samples (disk full,
    // encoder error). Say so now instead of letting the timer run on with nothing written.
    if (_sessionStarted && !_stopping && _writer.status == AVAssetWriterStatusFailed) {
        [self failOnMain:_writer.error.localizedDescription];
        return;
    }
    if (!_sessionStarted || _stopping || !input || _writer.status != AVAssetWriterStatusWriting)
        return;
    CMTime pts = CMSampleBufferGetPresentationTimeStamp(buffer);
    if (CMTIME_IS_VALID(_sessionStart) && CMTimeCompare(pts, _sessionStart) < 0)
        return;
    if (input.readyForMoreMediaData && ![input appendSampleBuffer:buffer])
        [self failOnMain:_writer.error.localizedDescription];
}

- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer ofType:(SCStreamOutputType)type
{
    (void)stream;
    if (!CMSampleBufferIsValid(sampleBuffer) || _stopping)
        return;
    if (type == SCStreamOutputTypeScreen) {
        if (!frame_is_complete(sampleBuffer))
            return;
        if (!_sessionStarted) {
            if (!_writer || ![_writer startWriting]) {
                [self failOnMain:_writer.error.localizedDescription];
                _stopping = YES;
                return;
            }
            _sessionStart = CMSampleBufferGetPresentationTimeStamp(sampleBuffer);
            [_writer startSessionAtSourceTime:_sessionStart];
            _sessionStarted = YES;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (self.onFirstFrame && !self->_stopRequested)
                    self.onFirstFrame();
            });
        }
        [self appendBuffer:sampleBuffer to:_videoInput];
    } else if (type == SCStreamOutputTypeAudio) {
        [self appendBuffer:sampleBuffer to:_audioInput];
    }
}

- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
           fromConnection:(AVCaptureConnection *)connection
{
    (void)output;
    (void)connection;
    [self appendBuffer:sampleBuffer to:_micInput];
}

- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error
{
    (void)stream;
    [self failOnMain:error.localizedDescription];
}

#pragma mark - Stop

- (void)stopWithCompletion:(void (^)(NSURL *_Nullable savedURL, NSString *_Nullable error))completion
{
    if (_stopRequested) {
        // Already stopping: the first call's completion reports the file; this one learns nothing.
        dispatch_async(dispatch_get_main_queue(), ^{ completion(nil, nil); });
        return;
    }
    _stopRequested = YES;
    void (^finalize)(void) = ^{
        dispatch_async(self->_queue, ^{ [self finalizeWithCompletion:completion]; });
    };
    [_micSession stopRunning];
    if (_stream) {
        [_stream stopCaptureWithCompletionHandler:^(NSError *error) {
            (void)error;   // already stopped (e.g. after a failure): finalize anyway
            finalize();
        }];
    } else {
        finalize();
    }
}

/// On _queue.
- (void)finalizeWithCompletion:(void (^)(NSURL *_Nullable savedURL, NSString *_Nullable error))completion
{
    _stopping = YES;
    AVAssetWriter *writer = _writer;
    NSURL *url = _url;
    if (!writer || !_sessionStarted || writer.status != AVAssetWriterStatusWriting) {
        NSString *detail = writer.status == AVAssetWriterStatusFailed ? writer.error.localizedDescription : nil;
        if (writer.status == AVAssetWriterStatusWriting)
            [writer cancelWriting];
        [NSFileManager.defaultManager removeItemAtURL:url error:NULL];
        dispatch_async(dispatch_get_main_queue(), ^{ completion(nil, detail); });
        return;
    }
    [_videoInput markAsFinished];
    [_audioInput markAsFinished];
    [_micInput markAsFinished];
    [writer finishWritingWithCompletionHandler:^{
        BOOL ok = writer.status == AVAssetWriterStatusCompleted;
        NSString *detail = ok ? nil : writer.error.localizedDescription;
        dispatch_async(dispatch_get_main_queue(), ^{ completion(ok ? url : nil, detail); });
    }];
}

@end
