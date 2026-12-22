// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakStore.h"

enum { kMaxFileSize = 4096 };

@implementation BreakStore {
    NSURL *_directory;
}

+ (NSURL *)defaultDirectory
{
    NSURL *support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                         inDomains:NSUserDomainMask].firstObject;
    if (!support)
        support = [NSURL fileURLWithPath:[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support"]
                             isDirectory:YES];
    NSString *bundleId = NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities.break";
    return [[support URLByAppendingPathComponent:bundleId isDirectory:YES] URLByAppendingPathComponent:@"Break"
                                                                                         isDirectory:YES];
}

- (instancetype)initWithDirectory:(NSURL *)directory
{
    if ((self = [super init]))
        _directory = directory;
    return self;
}

- (NSURL *)fileURL
{
    return [_directory URLByAppendingPathComponent:@"stats.txt" isDirectory:NO];
}

- (BOOL)load:(BreakStats *)stats
{
    if (!stats)
        return NO;
    NSData *data = [NSData dataWithContentsOfURL:[self fileURL] options:NSDataReadingUncached error:nil];
    if (!data || data.length == 0 || data.length > kMaxFileSize)
        return NO;
    char text[kMaxFileSize + 1];
    memcpy(text, data.bytes, data.length);
    text[data.length] = '\0';
    return break_stats_parse(text, stats) == 0;
}

- (BOOL)save:(const BreakStats *)stats
{
    char text[128];
    int n = stats ? break_stats_format(stats, text, sizeof(text)) : -1;
    if (n <= 0)
        return NO;
    if (![NSFileManager.defaultManager createDirectoryAtURL:_directory withIntermediateDirectories:YES
                                                attributes:nil error:nil])
        return NO;
    NSData *data = [NSData dataWithBytes:text length:(NSUInteger)n];
    return [data writeToURL:[self fileURL] options:NSDataWritingAtomic error:nil];
}

@end
