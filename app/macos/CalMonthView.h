// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "CalText.h"

NS_ASSUME_NONNULL_BEGIN

/// A month of the Cal popover: weekday header + 6 x 7 days, each with its solar and lunar day.
/// Drawn in one pass (no subview per day); the cells are rebuilt only when the month or the first
/// weekday changes. Main thread only.
@interface CalMonthView : NSView

- (instancetype)initWithText:(CalText *)text NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithFrame:(NSRect)frameRect NS_UNAVAILABLE;
- (nullable instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;

/// Shows (year, month); valid months only (CalGridStep). firstWeekday: 0 = Sunday.
- (void)showYear:(int)year month:(int)month firstWeekday:(int)firstWeekday;

@property (nonatomic) long todayJDN;
@property (nonatomic) long selectedJDN;
/// A day was clicked (it may lie outside the displayed month).
@property (nonatomic, copy, nullable) void (^onSelect)(long jdn);

@end

NS_ASSUME_NONNULL_END
