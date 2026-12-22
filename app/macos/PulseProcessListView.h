// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "proc_table.h"
#include "net_apps.h"

NS_ASSUME_NONNULL_BEGIN

/// Fixed list of up to 8 rows: app icon, name, value. Names and icons are
/// resolved in the app layer (NSRunningApplication, else proc_name) and
/// cached per pid until -clearCache.
@interface PulseProcessListView : NSView

/// Visible row budget (1…8, default 8); the view height follows it.
@property (nonatomic) NSUInteger maxRows;
/// Text of the single row shown when there are no entries (default "--").
@property (nonatomic, copy) NSString *emptyText;

/// count 0 (empty or unavailable) shows a single "--" row.
- (void)setEntries:(nullable const PulseProcEntry *)entries count:(size_t)count
         valueKind:(PulseProcSort)kind totalMemory:(uint64_t)totalBytes;

/// Network mode: value = "↓ rate", extra = "↑ rate". count 0 shows emptyText.
- (void)setNetEntries:(nullable const PulseNetAppEntry *)entries count:(size_t)count;

- (void)clearCache;   // pid → name/icon cache, called on panel close

@end

NS_ASSUME_NONNULL_END
