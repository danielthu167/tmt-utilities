// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulseProcessListView.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "format.h"

#include <libproc.h>

enum { kRowCount = 8 };
static const CGFloat kRowHeight = 20.0;
static const CGFloat kIconSize = 16.0;
static const CGFloat kExtraWidthDefault = 36.0;
static const CGFloat kExtraWidthRate = 84.0;

@interface PulseProcessRow : NSObject
@property (nonatomic, strong) NSView *view;
@property (nonatomic, strong) NSImageView *icon;
@property (nonatomic, strong) NSTextField *name;
@property (nonatomic, strong) NSTextField *value;
@property (nonatomic, strong) NSTextField *extra;   // memory: % of total
@end

@implementation PulseProcessRow
@end

static NSTextField *make_label(NSFont *font, NSColor *color, NSTextAlignment alignment)
{
    NSTextField *label = [NSTextField labelWithString:@""];
    label.font = font;
    label.textColor = color;
    label.alignment = alignment;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    return label;
}

static void set_text(NSTextField *label, NSString *text)
{
    if (![label.stringValue isEqualToString:text])
        label.stringValue = text;
}

@implementation PulseProcessListView {
    NSArray<PulseProcessRow *> *_rows;
    NSMutableDictionary<NSNumber *, NSArray *> *_cache;   // pid → @[ name, icon ]
    NSImage *_genericIcon;
    NSLayoutConstraint *_heightConstraint;
    NSArray<NSLayoutConstraint *> *_extraWidths;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        _cache = [NSMutableDictionary dictionary];
        NSMutableArray<PulseProcessRow *> *rows = [NSMutableArray arrayWithCapacity:kRowCount];
        NSMutableArray<NSLayoutConstraint *> *extraWidths = [NSMutableArray arrayWithCapacity:kRowCount];
        NSFont *nameFont = [NSFont systemFontOfSize:12];
        NSFont *valueFont = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular];
        for (NSInteger i = 0; i < kRowCount; i++) {
            PulseProcessRow *row = [[PulseProcessRow alloc] init];
            row.view = [[NSView alloc] init];
            row.view.translatesAutoresizingMaskIntoConstraints = NO;
            row.icon = [[NSImageView alloc] init];
            row.icon.translatesAutoresizingMaskIntoConstraints = NO;
            row.icon.imageScaling = NSImageScaleProportionallyUpOrDown;
            row.name = make_label(nameFont, NSColor.labelColor, NSTextAlignmentLeft);
            row.value = make_label(valueFont, NSColor.labelColor, NSTextAlignmentRight);
            row.extra = make_label(valueFont, NSColor.secondaryLabelColor, NSTextAlignmentRight);
            [row.name setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                               forOrientation:NSLayoutConstraintOrientationHorizontal];
            [row.value setContentCompressionResistancePriority:NSLayoutPriorityRequired
                                                forOrientation:NSLayoutConstraintOrientationHorizontal];
            [row.value setContentHuggingPriority:NSLayoutPriorityRequired
                                  forOrientation:NSLayoutConstraintOrientationHorizontal];
            [row.view addSubview:row.icon];
            [row.view addSubview:row.name];
            [row.view addSubview:row.value];
            [row.view addSubview:row.extra];
            [self addSubview:row.view];
            NSLayoutConstraint *extraWidth = [row.extra.widthAnchor constraintEqualToConstant:36];
            [extraWidths addObject:extraWidth];
            [NSLayoutConstraint activateConstraints:@[
                [row.view.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
                [row.view.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
                [row.view.topAnchor constraintEqualToAnchor:self.topAnchor constant:kRowHeight * i],
                [row.view.heightAnchor constraintEqualToConstant:kRowHeight],
                [row.icon.leadingAnchor constraintEqualToAnchor:row.view.leadingAnchor],
                [row.icon.centerYAnchor constraintEqualToAnchor:row.view.centerYAnchor],
                [row.icon.widthAnchor constraintEqualToConstant:kIconSize],
                [row.icon.heightAnchor constraintEqualToConstant:kIconSize],
                [row.name.leadingAnchor constraintEqualToAnchor:row.icon.trailingAnchor constant:6],
                [row.name.centerYAnchor constraintEqualToAnchor:row.view.centerYAnchor],
                [row.value.leadingAnchor constraintGreaterThanOrEqualToAnchor:row.name.trailingAnchor constant:6],
                [row.value.centerYAnchor constraintEqualToAnchor:row.view.centerYAnchor],
                [row.value.trailingAnchor constraintEqualToAnchor:row.extra.leadingAnchor constant:-4],
                [row.extra.trailingAnchor constraintEqualToAnchor:row.view.trailingAnchor],
                [row.extra.centerYAnchor constraintEqualToAnchor:row.view.centerYAnchor],
                extraWidth,
            ]];
            [rows addObject:row];
        }
        _rows = rows;
        _extraWidths = extraWidths;
        _maxRows = kRowCount;
        _emptyText = @"--";
        _heightConstraint = [self.heightAnchor constraintEqualToConstant:kRowHeight * kRowCount];
        _heightConstraint.active = YES;
        [self setEntries:NULL count:0 valueKind:PULSE_PROC_SORT_CPU totalMemory:0];
    }
    return self;
}

- (BOOL)isFlipped
{
    return YES;
}

- (NSImage *)genericIcon
{
    if (!_genericIcon)
        _genericIcon = [NSWorkspace.sharedWorkspace iconForContentType:UTTypeUnixExecutable];
    return _genericIcon;
}

/// @[ name, icon ] for pid, resolved once per panel session.
- (NSArray *)infoForPid:(int32_t)pid
{
    NSNumber *key = @(pid);
    NSArray *info = _cache[key];
    if (info)
        return info;
    NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    NSString *name = app.localizedName;
    if (name.length == 0) {
        char buffer[2 * MAXCOMLEN + 1];
        buffer[0] = '\0';
        if (proc_name(pid, buffer, (uint32_t)sizeof(buffer)) > 0)
            name = [NSString stringWithUTF8String:buffer];
    }
    if (name.length == 0)
        name = [NSString stringWithFormat:@"%d", pid];   // locale-neutral pid fallback
    NSImage *icon = app.icon ?: [self genericIcon];
    info = @[ name, icon ];
    _cache[key] = info;
    return info;
}

- (void)setEntries:(const PulseProcEntry *)entries count:(size_t)count
         valueKind:(PulseProcSort)kind totalMemory:(uint64_t)totalBytes
{
    char buf[32];
    [self setExtraWidth:kExtraWidthDefault];
    if (count > kRowCount)
        count = kRowCount;
    if (count > _maxRows)
        count = _maxRows;
    for (NSUInteger i = 0; i < count; i++) {
        PulseProcessRow *row = _rows[i];
        const PulseProcEntry *entry = &entries[i];
        NSArray *info = [self infoForPid:entry->pid];
        row.view.hidden = NO;
        if (row.icon.image != info[1])
            row.icon.image = info[1];
        set_text(row.name, info[0]);
        if (kind == PULSE_PROC_SORT_MEMORY) {
            format_bytes(entry->resident_bytes, buf, sizeof(buf));
            set_text(row.value, @(buf));
            if (totalBytes > 0) {
                format_percent(100.0 * (double)entry->resident_bytes / (double)totalBytes, buf, sizeof(buf));
                set_text(row.extra, @(buf));
            } else {
                set_text(row.extra, @"");
            }
        } else {
            format_percent(entry->cpu_percent, buf, sizeof(buf));
            set_text(row.value, @(buf));
            set_text(row.extra, @"");
        }
    }
    [self showEmptyFrom:count];
}

- (void)setEmptyText:(NSString *)emptyText
{
    if (![_emptyText isEqualToString:emptyText])
        _emptyText = [emptyText copy];
}

- (void)setMaxRows:(NSUInteger)maxRows
{
    if (maxRows < 1)
        maxRows = 1;
    if (maxRows > kRowCount)
        maxRows = kRowCount;
    _maxRows = maxRows;
    _heightConstraint.constant = kRowHeight * (CGFloat)maxRows;
}

- (void)setExtraWidth:(CGFloat)width
{
    for (NSLayoutConstraint *c in _extraWidths) {
        if (c.constant != width)
            c.constant = width;
    }
}

/// Hides rows >= count (within maxRows); count 0 shows one emptyText row.
- (void)showEmptyFrom:(NSUInteger)count
{
    for (NSUInteger i = count; i < kRowCount; i++) {
        PulseProcessRow *row = _rows[i];
        row.view.hidden = !(i == 0 && count == 0);
        if (!row.view.hidden) {
            row.icon.image = nil;
            set_text(row.name, _emptyText);
            set_text(row.value, @"");
            set_text(row.extra, @"");
        }
    }
}

- (void)setNetEntries:(const PulseNetAppEntry *)entries count:(size_t)count
{
    char buf[32];
    if (!entries)
        count = 0;
    if (count > _maxRows)
        count = _maxRows;
    [self setExtraWidth:kExtraWidthRate];
    for (NSUInteger i = 0; i < count; i++) {
        PulseProcessRow *row = _rows[i];
        NSArray *info = [self infoForPid:entries[i].pid];
        row.view.hidden = NO;
        if (row.icon.image != info[1])
            row.icon.image = info[1];
        set_text(row.name, info[0]);
        format_transfer_rate(entries[i].rx_bytes_per_sec, buf, sizeof(buf));
        set_text(row.value, [@"↓ " stringByAppendingString:@(buf)]);
        format_transfer_rate(entries[i].tx_bytes_per_sec, buf, sizeof(buf));
        set_text(row.extra, [@"↑ " stringByAppendingString:@(buf)]);
    }
    [self showEmptyFrom:count];
}

- (void)clearCache
{
    [_cache removeAllObjects];
}

@end
