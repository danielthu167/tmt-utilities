// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermConsoleView.h"

#import "TMTTheme.h"

#include "term_hex.h"

enum {
    kMaxLines = 5000,
    kTrimTo = 4500,        // trim in steps so a busy port does not re-layout the top every batch
    kHexRow = 16,
    kMixedChunk = 256,     // term_hex_mixed input per call; output ≤ 4 chars per byte
};

@implementation TermConsoleView {
    NSTextView *_text;
    NSDictionary<NSAttributedStringKey, id> *_rxAttrs, *_txAttrs, *_tsAttrs;
    NSDateFormatter *_timeFormat;
    NSDate *_anchorDate;
    uint64_t _anchorNs;

    // Stream state across batches.
    NSMutableAttributedString *_batch;
    NSMutableData *_run;           // ASCII bytes not yet turned into text
    BOOL _atLineStart;
    BOOL _lastCR;
    size_t _hexCol;
    uint64_t _batchNs;
    NSUInteger _lines;
}

- (instancetype)initWithFrame:(NSRect)frameRect
{
    if ((self = [super initWithFrame:frameRect])) {
        self.hasVerticalScroller = YES;
        self.autohidesScrollers = YES;
        self.drawsBackground = YES;
        self.backgroundColor = TMTTheme.card;
        self.borderType = NSNoBorder;
        self.wantsLayer = YES;
        self.layer.cornerRadius = 8;

        _text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, frameRect.size.width, frameRect.size.height)];
        _text.editable = NO;
        _text.selectable = YES;
        _text.richText = NO;
        _text.drawsBackground = NO;
        _text.textContainerInset = NSMakeSize(6, 6);
        _text.verticallyResizable = YES;
        _text.horizontallyResizable = NO;
        _text.autoresizingMask = NSViewWidthSizable;
        _text.textContainer.widthTracksTextView = YES;
        _text.layoutManager.allowsNonContiguousLayout = YES;
        self.documentView = _text;

        NSFont *mono = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
        _rxAttrs = @{ NSFontAttributeName: mono, NSForegroundColorAttributeName: TMTTheme.textPrimary };
        _txAttrs = @{ NSFontAttributeName: mono, NSForegroundColorAttributeName: TMTTheme.accent };
        _tsAttrs = @{ NSFontAttributeName: mono, NSForegroundColorAttributeName: TMTTheme.textSecondary };

        _timeFormat = [[NSDateFormatter alloc] init];
        _timeFormat.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        _timeFormat.dateFormat = @"HH:mm:ss.SSS ";

        _batch = [[NSMutableAttributedString alloc] init];
        _run = [NSMutableData dataWithCapacity:4096];
        _atLineStart = YES;
    }
    return self;
}

- (void)setMode:(TermViewMode)mode
{
    if (_mode == mode)
        return;
    [self endLineIfOpen];
    [self commit];
    _mode = mode;
}

- (void)markOpenAtMonotonicNs:(uint64_t)ns
{
    _anchorDate = [NSDate date];
    _anchorNs = ns;
}

- (void)clear
{
    _text.string = @"";
    _lines = 0;
    _atLineStart = YES;
    _lastCR = NO;
    _hexCol = 0;
    _run.length = 0;
}

#pragma mark - Building a batch

- (void)append:(NSString *)s attrs:(NSDictionary *)attrs
{
    if (s.length)
        [_batch appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:attrs]];
}

- (void)appendBytes:(const char *)s length:(int)n attrs:(NSDictionary *)attrs
{
    if (n > 0)
        [self append:[[NSString alloc] initWithBytes:s length:(NSUInteger)n encoding:NSASCIIStringEncoding] attrs:attrs];
}

/// Timestamp at the start of each line, when enabled.
- (void)beginLine
{
    if (!_atLineStart)
        return;
    _atLineStart = NO;
    if (!_timestamps)
        return;
    NSDate *date = _anchorDate ? [_anchorDate dateByAddingTimeInterval:(double)(_batchNs - _anchorNs) / 1e9]
                               : [NSDate date];
    [self append:[_timeFormat stringFromDate:date] attrs:_tsAttrs];
}

- (void)newline:(NSDictionary *)attrs
{
    [self append:@"\n" attrs:attrs];
    _atLineStart = YES;
    _lines++;
}

- (void)endLineIfOpen
{
    [self flushRun];
    if (!_atLineStart)
        [self newline:_rxAttrs];
    _hexCol = 0;
}

/// Length of a UTF-8 character at the end of p that is still missing bytes.
static NSUInteger partial_utf8_tail(const unsigned char *p, NSUInteger n)
{
    for (NSUInteger back = 1; back <= 3 && back <= n; back++) {
        unsigned char c = p[n - back];
        if ((c & 0xC0) == 0x80)
            continue;   // a continuation byte: the lead byte is further back
        NSUInteger need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        return need > back ? back : 0;
    }
    return 0;
}

/// flushRun at the end of a delivery: a character cut by the delivery boundary waits for its
/// remaining bytes, or the whole run would fail to decode and show as Latin-1.
- (void)flushRunKeepingPartial
{
    NSUInteger tail = partial_utf8_tail(_run.bytes, _run.length);
    unsigned char keep[3];
    if (tail)
        memcpy(keep, (const unsigned char *)_run.bytes + _run.length - tail, tail);
    _run.length -= tail;
    [self flushRun];
    if (tail)
        [_run appendBytes:keep length:tail];
}

/// Turns buffered ASCII bytes into text (UTF-8, Latin-1 when not valid UTF-8).
- (void)flushRun
{
    if (_run.length == 0)
        return;
    NSString *s = [[NSString alloc] initWithData:_run encoding:NSUTF8StringEncoding]
               ?: [[NSString alloc] initWithData:_run encoding:NSISOLatin1StringEncoding];
    [self append:s attrs:_rxAttrs];
    _run.length = 0;
}

- (void)feedASCII:(const unsigned char *)bytes length:(size_t)n
{
    for (size_t i = 0; i < n; i++) {
        unsigned char c = bytes[i];
        if (c == '\r' || c == '\n') {
            BOOL crlf = c == '\n' && _lastCR;
            _lastCR = c == '\r';
            if (crlf)
                continue;   // CRLF ends the line once
            [self flushRun];
            [self beginLine];
            [self newline:_rxAttrs];
            continue;
        }
        _lastCR = NO;
        if (c < 0x20 && c != '\t')
            continue;       // other control bytes: use HEX or Mixed to see them
        if (_run.length == 0)
            [self beginLine];
        [_run appendBytes:&c length:1];
    }
    [self flushRunKeepingPartial];
}

- (void)feedHex:(const unsigned char *)bytes length:(size_t)n
{
    char out[kHexRow * 3 + 1];
    size_t i = 0;
    while (i < n) {
        size_t take = MIN(kHexRow - _hexCol, n - i);
        if (_hexCol == 0)
            [self beginLine];
        else
            [self append:@" " attrs:_rxAttrs];
        [self appendBytes:out length:term_hex_format(bytes + i, take, out, sizeof out) attrs:_rxAttrs];
        _hexCol += take;
        i += take;
        if (_hexCol == kHexRow) {
            [self newline:_rxAttrs];
            _hexCol = 0;
        }
    }
}

- (void)feedMixed:(const unsigned char *)bytes length:(size_t)n
{
    char out[kMixedChunk * 4 + 1];
    size_t i = 0;
    while (i < n) {
        // One segment: up to and including the next LF, at most kMixedChunk bytes.
        size_t end = i;
        while (end < n && end - i < kMixedChunk && bytes[end] != '\n')
            end++;
        BOOL lineEnds = end < n && bytes[end] == '\n' && end - i < kMixedChunk;
        if (lineEnds)
            end++;
        [self beginLine];
        [self appendBytes:out length:term_hex_mixed(bytes + i, end - i, out, sizeof out) attrs:_rxAttrs];
        if (lineEnds)
            [self newline:_rxAttrs];
        i = end;
    }
}

#pragma mark - Public

- (void)appendReceived:(const unsigned char *)bytes length:(size_t)n monotonicNs:(uint64_t)ns
{
    _batchNs = ns;
    switch (_mode) {
    case TermViewModeASCII: [self feedASCII:bytes length:n]; break;
    case TermViewModeHex: [self feedHex:bytes length:n]; break;
    case TermViewModeMixed: [self feedMixed:bytes length:n]; break;
    }
    [self commit];
}

- (void)appendSent:(NSData *)data
{
    _batchNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    [self endLineIfOpen];
    _lastCR = NO;
    [self beginLine];
    const unsigned char *bytes = data.bytes;
    size_t n = data.length;
    if (_mode == TermViewModeASCII) {
        while (n > 0 && (bytes[n - 1] == '\r' || bytes[n - 1] == '\n'))
            n--;    // the line ending is implied by the new line
        NSString *s = [[NSString alloc] initWithBytes:bytes length:n encoding:NSUTF8StringEncoding]
                   ?: [[NSString alloc] initWithBytes:bytes length:n encoding:NSISOLatin1StringEncoding];
        [self append:s attrs:_txAttrs];
    } else {
        char out[kMixedChunk * 4 + 1];
        for (size_t i = 0; i < n; i += kHexRow * 4) {
            size_t take = MIN((size_t)kHexRow * 4, n - i);
            int len = _mode == TermViewModeHex ? term_hex_format(bytes + i, take, out, sizeof out)
                                               : term_hex_mixed(bytes + i, take, out, sizeof out);
            if (i > 0 && _mode == TermViewModeHex)
                [self append:@" " attrs:_txAttrs];
            [self appendBytes:out length:len attrs:_txAttrs];
        }
    }
    [self newline:_txAttrs];
    [self commit];
}

/// Appends the batch (only when there is new text) and keeps the view pinned to the
/// bottom unless the user scrolled up.
- (void)commit
{
    if (_batch.length == 0)
        return;
    NSRect visible = self.contentView.documentVisibleRect;
    BOOL atBottom = NSMaxY(visible) >= NSHeight(_text.frame) - 8;

    NSTextStorage *storage = _text.textStorage;
    [storage beginEditing];
    [storage appendAttributedString:_batch];
    if (_lines > kMaxLines) {
        NSString *s = storage.string;
        NSUInteger drop = _lines - kTrimTo, at = 0;
        for (NSUInteger k = 0; k < drop && at < s.length; k++) {
            NSRange nl = [s rangeOfString:@"\n" options:NSLiteralSearch range:NSMakeRange(at, s.length - at)];
            if (nl.location == NSNotFound)
                break;
            at = NSMaxRange(nl);
        }
        [storage deleteCharactersInRange:NSMakeRange(0, at)];
        _lines = kTrimTo;
    }
    [storage endEditing];
    [_batch deleteCharactersInRange:NSMakeRange(0, _batch.length)];
    if (atBottom)
        [_text scrollRangeToVisible:NSMakeRange(storage.length, 0)];
}

@end
