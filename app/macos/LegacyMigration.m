// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "LegacyMigration.h"

#include "hub_migrate.h"

@implementation TMTLegacyMigration

+ (void)runForAppId:(NSString *)appId defaults:(NSUserDefaults *)defaults
{
    NSString *ownId = NSBundle.mainBundle.bundleIdentifier;
    if (!ownId || [defaults boolForKey:@HUB_MIGRATE_MARKER])
        return;
    const char *app = appId.UTF8String;
    NSString *legacyId = @(hub_legacy_domain([ownId hasSuffix:@".beta"]));

    // Settings: read-only view of the old domain; keys the app already set win.
    NSDictionary<NSString *, id> *source = [defaults persistentDomainForName:legacyId];
    NSDictionary<NSString *, id> *own = [defaults persistentDomainForName:ownId];
    [source enumerateKeysAndObjectsUsingBlock:^(NSString *key, id value, BOOL *stop) {
        (void)stop;
        if (own[key] == nil && hub_migrate_owns_key(app, key.UTF8String))
            [defaults setObject:value forKey:key];
    }];

    // Data folders: copy, never move. Copied under a temporary name and renamed when complete,
    // so a folder under the final name is always a finished copy (or the app's own data).
    NSFileManager *fm = NSFileManager.defaultManager;
    NSURL *support = [fm URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    BOOL done = support != nil;
    const char *dir;
    for (size_t i = 0; support && (dir = hub_migrate_dir_at(app, i)); i++) {
        NSURL *from = [[support URLByAppendingPathComponent:legacyId] URLByAppendingPathComponent:@(dir)];
        NSURL *toParent = [support URLByAppendingPathComponent:ownId];
        NSURL *to = [toParent URLByAppendingPathComponent:@(dir)];
        if (![fm fileExistsAtPath:from.path] || [fm fileExistsAtPath:to.path])
            continue;
        NSURL *partial = [toParent URLByAppendingPathComponent:[@(dir) stringByAppendingString:@".migrating"]];
        [fm removeItemAtURL:partial error:NULL];   // left by an earlier failed run
        NSError *error = nil;
        if (![fm createDirectoryAtURL:toParent withIntermediateDirectories:YES attributes:nil error:&error] ||
            ![fm copyItemAtURL:from toURL:partial error:&error] ||
            ![fm moveItemAtURL:partial toURL:to error:&error]) {
            NSLog(@"TMT migration: copying %@ failed: %@", from.path, error);
            [fm removeItemAtURL:partial error:NULL];
            done = NO;
        }
    }
    if (done)
        [defaults setBool:YES forKey:@HUB_MIGRATE_MARKER];
}

@end
