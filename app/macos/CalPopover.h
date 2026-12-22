// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "CalText.h"

NS_ASSUME_NONNULL_BEGIN

/// The calendar shown from the Cal menu bar item (in an NSPopover) or from its settings (in a
/// panel): month navigation, the month grid, the selected day's details and a solar/lunar
/// converter. Main thread only.
@interface CalPopover : NSViewController

- (instancetype)initWithText:(CalText *)text NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithNibName:(nullable NSNibName)nibNameOrNil
                         bundle:(nullable NSBundle *)nibBundleOrNil NS_UNAVAILABLE;
- (nullable instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;

/// The gear: open the app window on the Cal section.
@property (nonatomic, copy, nullable) dispatch_block_t onSettings;
/// YES when hosted in a plain window: size changes resize that window (a popover follows
/// preferredContentSize by itself).
@property (nonatomic) BOOL hostedInWindow;

/// Shows today's month with today selected.
- (void)showToday;
/// The local day may have changed: moves the today mark, keeps the displayed month and selection.
- (void)refreshToday;

@end

NS_ASSUME_NONNULL_END
