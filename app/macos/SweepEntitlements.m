// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SweepEntitlements.h"

#import <Security/Security.h>

#include "sweep_match.h"

@interface SweepSignature ()
@property (nonatomic, readwrite) NSArray<NSString *> *groups;
@property (nonatomic, readwrite) NSArray<NSString *> *embeddedIDs;
@property (nonatomic, readwrite) BOOL networkExtension;
@end

@implementation SweepSignature
@end

static NSDictionary *SweepEntitlementsOf(NSURL *url)
{
    SecStaticCodeRef code = NULL;
    if (SecStaticCodeCreateWithPath((__bridge CFURLRef)url, kSecCSDefaultFlags, &code) != errSecSuccess || !code)
        return nil;
    CFDictionaryRef info = NULL;
    OSStatus status = SecCodeCopySigningInformation(code, kSecCSRequirementInformation, &info);
    CFRelease(code);
    if (status != errSecSuccess || !info)
        return nil;
    NSDictionary *all = CFBridgingRelease(info);
    id entitlements = all[(__bridge NSString *)kSecCodeInfoEntitlementsDict];
    return [entitlements isKindOfClass:NSDictionary.class] ? entitlements : nil;
}

/// The app, then its embedded extensions and login items.
static NSArray<NSURL *> *SweepCodeURLs(NSURL *appURL)
{
    NSMutableArray<NSURL *> *urls = [NSMutableArray arrayWithObject:appURL];
    NSFileManager *fm = NSFileManager.defaultManager;
    NSDictionary<NSString *, NSString *> *dirs = @{ @"Contents/PlugIns": @"appex", @"Contents/Library/LoginItems": @"app" };
    for (NSString *dir in dirs) {
        NSURL *base = [appURL URLByAppendingPathComponent:dir isDirectory:YES];
        for (NSURL *child in [fm contentsOfDirectoryAtURL:base includingPropertiesForKeys:nil options:0 error:NULL]) {
            if ([child.pathExtension isEqualToString:dirs[dir]])
                [urls addObject:child];
        }
    }
    return urls;
}

/// CFBundleIdentifier from Contents/Info.plist, without NSBundle (whose instances are cached
/// for the life of the process).
static NSString *SweepEmbeddedBundleID(NSURL *url)
{
    NSURL *plist = [url URLByAppendingPathComponent:@"Contents/Info.plist" isDirectory:NO];
    NSDictionary *info = [NSDictionary dictionaryWithContentsOfURL:plist];
    id bundleID = [info isKindOfClass:NSDictionary.class] ? info[@"CFBundleIdentifier"] : nil;
    return [bundleID isKindOfClass:NSString.class] ? bundleID : nil;
}

static SweepSignature *SweepReadSignatureUncached(NSURL *appURL)
{
    NSMutableOrderedSet<NSString *> *groups = [NSMutableOrderedSet orderedSet];
    NSMutableOrderedSet<NSString *> *embedded = [NSMutableOrderedSet orderedSet];
    BOOL networkExtension = NO;
    for (NSURL *url in SweepCodeURLs(appURL)) {
        if (url != appURL) {
            NSString *bundleID = SweepEmbeddedBundleID(url);
            if (bundleID.length > 0)
                [embedded addObject:bundleID];
        }
        NSDictionary *entitlements = SweepEntitlementsOf(url);
        id declared = entitlements[@"com.apple.security.application-groups"];
        if ([declared isKindOfClass:NSArray.class]) {
            for (id group in declared) {
                if ([group isKindOfClass:NSString.class] && sweep_group_id_is_accepted([group UTF8String]))
                    [groups addObject:group];
            }
        }
        if (entitlements[@"com.apple.developer.networking.networkextension"])
            networkExtension = YES;
    }
    SweepSignature *signature = [[SweepSignature alloc] init];
    signature.groups = groups.array;
    signature.embeddedIDs = embedded.array;
    signature.networkExtension = networkExtension;
    return signature;
}

SweepSignature *SweepReadSignature(NSURL *appURL)
{
    static NSMutableDictionary<NSString *, NSArray *> *cache; // path → @[ date, signature ]
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        cache = [NSMutableDictionary dictionary];
    });
    NSString *path = appURL.URLByStandardizingPath.path;
    NSDate *modified = nil;
    [appURL getResourceValue:&modified forKey:NSURLContentModificationDateKey error:NULL];
    if (path && modified) {
        @synchronized(cache) {
            NSArray *hit = cache[path];
            if ([hit[0] isEqualToDate:modified])
                return hit[1];
        }
    }
    SweepSignature *signature = SweepReadSignatureUncached(appURL);
    if (path && modified) {
        @synchronized(cache) {
            cache[path] = @[ modified, signature ];
        }
    }
    return signature;
}

NSDictionary<NSString *, SweepSignature *> *SweepBuildOwnershipIndex(NSArray<NSURL *> *appURLs)
{
    NSMutableDictionary<NSString *, SweepSignature *> *index = [NSMutableDictionary dictionaryWithCapacity:appURLs.count];
    for (NSURL *url in appURLs) {
        @autoreleasepool {
            NSString *path = url.URLByStandardizingPath.path;
            if (path)
                index[path] = SweepReadSignature(url);
        }
    }
    return index;
}
