// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermViewMode) {
    TermViewModeASCII,
    TermViewModeHex,     // 16 bytes per row: "48 65 0D …"
    TermViewModeMixed,   // printable ASCII as-is, everything else as "<0D>"
};

/// Serial output: a read-only monospace text view. Received bytes are appended in the
/// chosen mode with optional timestamps; sent bytes (local echo) in a secondary colour.
/// Keeps at most 5 000 lines, dropping from the top.
@interface TermConsoleView : NSScrollView

@property (nonatomic) TermViewMode mode;
@property (nonatomic) BOOL timestamps;

/// Wall-clock anchor for timestamps: taken when the port opens.
- (void)markOpenAtMonotonicNs:(uint64_t)ns;
- (void)appendReceived:(const unsigned char *)bytes length:(size_t)n monotonicNs:(uint64_t)ns;
- (void)appendSent:(NSData *)data;
- (void)clear;

@end

NS_ASSUME_NONNULL_END
