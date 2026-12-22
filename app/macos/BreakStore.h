// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include "break_stats.h"

NS_ASSUME_NONNULL_BEGIN

/// Today's totals and the running streak in <dir>/stats.txt (break_stats text), written
/// atomically; the directory is created on save.
@interface BreakStore : NSObject

/// ~/Library/Application Support/<bundle id>/Break
+ (NSURL *)defaultDirectory;

- (instancetype)initWithDirectory:(NSURL *)directory NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// NO when missing, > 4 KB or unparsable (stats is then untouched).
- (BOOL)load:(BreakStats *)stats;
- (BOOL)save:(const BreakStats *)stats;

@end

NS_ASSUME_NONNULL_END
