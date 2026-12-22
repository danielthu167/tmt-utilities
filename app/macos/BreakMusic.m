// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakMusic.h"

#import <AppKit/AppKit.h>

static NSString *const kEnabledKey = @"break.music.enabled";
static NSString *const kBookmarkKey = @"break.music.bookmark";

@implementation BreakMusic {
    NSUserDefaults *_defaults;
}

+ (NSArray<UTType *> *)allowedTypes
{
    return @[ UTTypeAudio, UTTypePlaylist, UTTypeApplicationBundle ];
}

+ (BreakMusicKind)kindOfURL:(NSURL *)url
{
    if (!url.isFileURL)
        return BreakMusicKindNone;
    UTType *type = nil;
    if (![url getResourceValue:&type forKey:NSURLContentTypeKey error:nil] || !type)
        return BreakMusicKindNone;
    if ([type conformsToType:UTTypeApplicationBundle])
        return BreakMusicKindApp;
    if ([type conformsToType:UTTypePlaylist])
        return BreakMusicKindPlaylist;
    if ([type conformsToType:UTTypeAudio])
        return BreakMusicKindAudio;
    return BreakMusicKindNone;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init]))
        _defaults = defaults;
    return self;
}

- (BOOL)playOnBreak
{
    return [_defaults boolForKey:kEnabledKey];
}

- (void)setPlayOnBreak:(BOOL)playOnBreak
{
    [_defaults setBool:playOnBreak forKey:kEnabledKey];
}

- (BOOL)chooseURL:(NSURL *)url
{
    if ([BreakMusic kindOfURL:url] == BreakMusicKindNone)
        return NO;
    NSData *bookmark = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
    if (!bookmark)
        return NO;
    [_defaults setObject:bookmark forKey:kBookmarkKey];
    return YES;
}

- (nullable NSURL *)resolvedURL
{
    NSData *bookmark = [_defaults dataForKey:kBookmarkKey];
    if (!bookmark)
        return nil;
    BOOL stale = NO;
    NSURL *url = [NSURL URLByResolvingBookmarkData:bookmark
                                           options:NSURLBookmarkResolutionWithoutUI | NSURLBookmarkResolutionWithoutMounting
                                     relativeToURL:nil
                               bookmarkDataIsStale:&stale
                                             error:nil];
    if (!url || ![NSFileManager.defaultManager fileExistsAtPath:url.path])
        return nil;
    if (stale) {   // moved or renamed: keep the bookmark fresh
        NSData *fresh = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
        if (fresh)
            [_defaults setObject:fresh forKey:kBookmarkKey];
    }
    return url;
}

- (nullable NSString *)displayName
{
    NSURL *url = [self resolvedURL];
    if (!url)
        return nil;
    if ([BreakMusic kindOfURL:url] == BreakMusicKindApp)
        return [NSFileManager.defaultManager displayNameAtPath:url.path];
    return url.lastPathComponent;
}

- (BOOL)hasChoice
{
    return [_defaults dataForKey:kBookmarkKey] != nil;
}

- (void)clear
{
    [_defaults removeObjectForKey:kBookmarkKey];
}

- (void)openWithCompletion:(nullable void (^)(BOOL opened))completion
{
    NSURL *url = [self resolvedURL];
    void (^done)(BOOL) = ^(BOOL opened) {
        if (!completion)
            return;
        dispatch_async(dispatch_get_main_queue(), ^{ completion(opened); });
    };
    if (!url) {
        done(NO);
        return;
    }
    NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
    config.activates = NO;
    void (^handler)(NSRunningApplication *, NSError *) = ^(NSRunningApplication *app, NSError *error) {
        (void)app;
        done(error == nil);
    };
    if ([BreakMusic kindOfURL:url] == BreakMusicKindApp)
        [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:config completionHandler:handler];
    else
        [NSWorkspace.sharedWorkspace openURL:url configuration:config completionHandler:handler];
}

@end
