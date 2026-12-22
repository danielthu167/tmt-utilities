// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulseStatusRenderer.h"

static const CGFloat kEdgePadding = 3.0;
/// One column per status item: macOS already spaces items apart, so keep only a small inset.
static const CGFloat kSingleColumnEdgePadding = 2.0;
static const CGFloat kColumnGap = 6.0;
static const CGFloat kFontSize = 9.0;
static const CGFloat kArrowGap = 3.0;

@implementation PulseStatusRenderer {
    NSString *_memory, *_cpu, *_temperature, *_upload, *_download;
    NSString *_memoryLabel, *_cpuLabel, *_temperatureLabel, *_noneLabel;
    BOOL _showMemory, _showCPU, _showTemperature, _showNetwork;
    NSDictionary<NSAttributedStringKey, id> *_labelAttributes;
    NSDictionary<NSAttributedStringKey, id> *_valueAttributes;
    CGFloat _percentWidth, _temperatureWidth, _arrowWidth, _rateWidth, _lineHeight;
}

- (instancetype)init
{
    if ((self = [super init])) {
        NSFont *labelFont = [NSFont monospacedDigitSystemFontOfSize:kFontSize weight:NSFontWeightMedium];
        NSFont *valueFont = [NSFont monospacedDigitSystemFontOfSize:kFontSize weight:NSFontWeightBold];

        // Template image: only alpha matters, the system picks the color.
        _labelAttributes = @{ NSFontAttributeName: labelFont,
                              NSForegroundColorAttributeName: NSColor.blackColor };
        _valueAttributes = @{ NSFontAttributeName: valueFont,
                              NSForegroundColorAttributeName: NSColor.blackColor };
        _lineHeight = ceil(valueFont.ascender - valueFont.descender);

        _memoryLabel = NSLocalizedString(@"status.memory", nil);
        _cpuLabel = NSLocalizedString(@"status.cpu", nil);
        _temperatureLabel = NSLocalizedString(@"status.temperature", nil);
        _noneLabel = NSLocalizedString(@"status.none", nil);

        _memory = _cpu = @"--%";
        _temperature = @"--°";
        _upload = _download = @"--";
        _showMemory = _showCPU = _showTemperature = _showNetwork = YES;

        _percentWidth = MAX(MAX([self widthOf:_memoryLabel attrs:_labelAttributes],
                                [self widthOf:_cpuLabel attrs:_labelAttributes]),
                            [self widthOf:@"100%" attrs:_valueAttributes]);
        _temperatureWidth = MAX([self widthOf:_temperatureLabel attrs:_labelAttributes],
                                [self widthOf:@"100°" attrs:_valueAttributes]);
        // Network column = fixed arrow slot + right-aligned rate, so the arrows
        // stay aligned whatever the rate width is.
        _arrowWidth = MAX([self widthOf:@"↑" attrs:_valueAttributes],
                          [self widthOf:@"↓" attrs:_valueAttributes]) + kArrowGap;
        _rateWidth = 0;
        for (NSString *sample in @[ @"999 KB/s", @"999 MB/s", @"9.9 GB/s", @"999 B/s" ])
            _rateWidth = MAX(_rateWidth, [self widthOf:sample attrs:_valueAttributes]);
    }
    return self;
}

- (CGFloat)widthOf:(NSString *)string attrs:(NSDictionary *)attrs
{
    return ceil([string sizeWithAttributes:attrs].width);
}

- (BOOL)setMemory:(NSString *)memory
              cpu:(NSString *)cpu
      temperature:(NSString *)temperature
           upload:(NSString *)upload
         download:(NSString *)download
{
    BOOL changed = ![_memory isEqualToString:memory] || ![_cpu isEqualToString:cpu] ||
                   ![_temperature isEqualToString:temperature] ||
                   ![_upload isEqualToString:upload] || ![_download isEqualToString:download];
    if (!changed)
        return NO;
    _memory = [memory copy];
    _cpu = [cpu copy];
    _temperature = [temperature copy];
    _upload = [upload copy];
    _download = [download copy];
    return YES;
}

- (void)setShowMemory:(BOOL)memory cpu:(BOOL)cpu temperature:(BOOL)temperature network:(BOOL)network
{
    _showMemory = memory;
    _showCPU = cpu;
    _showTemperature = temperature;
    _showNetwork = network;
}

- (NSUInteger)visibleColumnCount
{
    return (NSUInteger)_showMemory + (NSUInteger)_showCPU + (NSUInteger)_showTemperature + (NSUInteger)_showNetwork;
}

- (CGFloat)edgePadding
{
    return [self visibleColumnCount] == 1 ? kSingleColumnEdgePadding : kEdgePadding;
}

- (CGFloat)width
{
    NSUInteger columns = [self visibleColumnCount];
    CGFloat width = 0;

    if (columns == 0)
        return [self widthOf:_noneLabel attrs:_valueAttributes] + 2 * kEdgePadding;

    if (_showMemory) width += _percentWidth;
    if (_showCPU) width += _percentWidth;
    if (_showTemperature) width += _temperatureWidth;
    if (_showNetwork) width += _arrowWidth + _rateWidth;
    return width + (columns - 1) * kColumnGap + 2 * [self edgePadding];
}

- (void)drawCentered:(NSString *)string x:(CGFloat)x width:(CGFloat)width y:(CGFloat)y attrs:(NSDictionary *)attrs
{
    CGFloat w = [string sizeWithAttributes:attrs].width;
    [string drawAtPoint:NSMakePoint(round(x + (width - w) / 2.0), y) withAttributes:attrs];
}

- (void)drawRight:(NSString *)string x:(CGFloat)x width:(CGFloat)width y:(CGFloat)y attrs:(NSDictionary *)attrs
{
    CGFloat w = [string sizeWithAttributes:attrs].width;
    [string drawAtPoint:NSMakePoint(round(x + width - w), y) withAttributes:attrs];
}

- (void)drawInHeight:(CGFloat)h width:(CGFloat)totalWidth
{
    CGFloat bottomY = floor((h - 2 * _lineHeight) / 2.0);
    CGFloat topY = bottomY + _lineHeight;
    CGFloat x = [self edgePadding];

    if ([self visibleColumnCount] == 0) {
        [self drawCentered:_noneLabel x:0 width:totalWidth y:floor((h - _lineHeight) / 2.0) attrs:_valueAttributes];
        return;
    }

    if (_showMemory) {
        [self drawCentered:_memoryLabel x:x width:_percentWidth y:topY attrs:_labelAttributes];
        [self drawCentered:_memory x:x width:_percentWidth y:bottomY attrs:_valueAttributes];
        x += _percentWidth + kColumnGap;
    }
    if (_showCPU) {
        [self drawCentered:_cpuLabel x:x width:_percentWidth y:topY attrs:_labelAttributes];
        [self drawCentered:_cpu x:x width:_percentWidth y:bottomY attrs:_valueAttributes];
        x += _percentWidth + kColumnGap;
    }
    if (_showTemperature) {
        [self drawCentered:_temperatureLabel x:x width:_temperatureWidth y:topY attrs:_labelAttributes];
        [self drawCentered:_temperature x:x width:_temperatureWidth y:bottomY attrs:_valueAttributes];
        x += _temperatureWidth + kColumnGap;
    }
    if (_showNetwork) {
        [@"↑" drawAtPoint:NSMakePoint(x, topY) withAttributes:_valueAttributes];
        [@"↓" drawAtPoint:NSMakePoint(x, bottomY) withAttributes:_valueAttributes];
        [self drawRight:_upload x:x + _arrowWidth width:_rateWidth y:topY attrs:_valueAttributes];
        [self drawRight:_download x:x + _arrowWidth width:_rateWidth y:bottomY attrs:_valueAttributes];
    }
}

- (NSImage *)imageForHeight:(CGFloat)height
{
    CGFloat width = [self width];
    CGFloat scale = 1.0;
    for (NSScreen *screen in NSScreen.screens)
        scale = MAX(scale, screen.backingScaleFactor);

    // Rasterize once at the highest backing scale; the image is then reused
    // by every menu bar replica without calling back into this code.
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:NULL
                      pixelsWide:(NSInteger)ceil(width * scale)
                      pixelsHigh:(NSInteger)ceil(height * scale)
                   bitsPerSample:8
                 samplesPerPixel:4
                        hasAlpha:YES
                        isPlanar:NO
                  colorSpaceName:NSCalibratedRGBColorSpace
                     bytesPerRow:0
                    bitsPerPixel:0];
    rep.size = NSMakeSize(width, height);

    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    [self drawInHeight:height width:width];
    [NSGraphicsContext restoreGraphicsState];

    NSImage *image = [[NSImage alloc] initWithSize:rep.size];
    [image addRepresentation:rep];
    image.template = YES;
    return image;
}

@end
