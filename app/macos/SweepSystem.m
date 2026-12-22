// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SweepSystem.h"

#import <Security/Security.h>
#import <ServiceManagement/SMErrors.h> // error codes only; functions are resolved at runtime

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

BOOL SweepRunQuietly(NSURL *executable, NSArray<NSString *> *arguments, NSTimeInterval timeout);

static const unsigned long long kMaxPlistBytes = 1024 * 1024;
static const NSTimeInterval kPrivacyResetTimeout = 15;
static NSString *const kTccutil = @"/usr/bin/tccutil";

/// others as a C array for sweep-core; the strings live as long as the NSString objects.
static const char **SweepCStrings(NSArray<NSString *> *strings)
{
    const char **out = calloc(strings.count ? strings.count : 1, sizeof(*out));
    if (!out)
        return NULL;
    for (NSUInteger i = 0; i < strings.count; i++)
        out[i] = strings[i].UTF8String;
    return out;
}

static SweepMatch SweepIDMatch(NSString *candidate, NSString *bundleID, NSString *selfID, NSArray<NSString *> *others)
{
    const char **c = SweepCStrings(others);
    SweepMatch m = sweep_id_match(candidate.UTF8String, bundleID.UTF8String, selfID.UTF8String, c, c ? others.count : 0);
    free(c);
    return m;
}

static SweepMatch SweepPlistMatch(NSString *name, NSString *bundleID, NSString *selfID, NSArray<NSString *> *others)
{
    const char **c = SweepCStrings(others);
    SweepMatch m = sweep_launch_plist_match(name.fileSystemRepresentation, bundleID.UTF8String, selfID.UTF8String,
                                            c, c ? others.count : 0);
    free(c);
    return m;
}

static SweepMatch SweepKeychainMatch(NSString *service, NSString *group, NSString *bundleID, NSString *selfID,
                                     NSArray<NSString *> *others)
{
    const char **c = SweepCStrings(others);
    SweepMatch m = sweep_keychain_match(service.UTF8String, group.UTF8String, bundleID.UTF8String, selfID.UTF8String,
                                        c, c ? others.count : 0);
    free(c);
    return m;
}

static NSString *SweepString(id value)
{
    return [value isKindOfClass:NSString.class] && [value length] > 0 ? value : nil;
}

static NSString *SweepUserLaunchAgentsPath(void)
{
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/LaunchAgents"];
}

NSArray<NSString *> *SweepPrivacyResetArguments(NSString *bundleID, NSString *selfID)
{
    if (!sweep_privacy_reset_allowed(bundleID.UTF8String, selfID.UTF8String))
        return nil;
    return @[ @"reset", @"All", bundleID ];
}

BOOL SweepRunQuietly(NSURL *executable, NSArray<NSString *> *arguments, NSTimeInterval timeout)
{
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = executable;
    task.arguments = arguments;
    task.standardInput = NSFileHandle.fileHandleWithNullDevice;
    task.standardOutput = NSFileHandle.fileHandleWithNullDevice;
    task.standardError = NSFileHandle.fileHandleWithNullDevice;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    task.terminationHandler = ^(NSTask *t) {
        (void)t;
        dispatch_semaphore_signal(done);
    };
    if (![task launchAndReturnError:NULL])
        return NO;
    long timedOut = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout * NSEC_PER_SEC)));
    if (timedOut) {
        [task terminate];
        dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(2 * NSEC_PER_SEC)));
        return NO;
    }
    return task.terminationReason == NSTaskTerminationReasonExit && task.terminationStatus == 0;
}

NSString *SweepLaunchLabel(NSString *plistPath)
{
    NSDictionary *attrs = [NSFileManager.defaultManager attributesOfItemAtPath:plistPath error:NULL]; // lstat
    if (![attrs.fileType isEqualToString:NSFileTypeRegular] || attrs.fileSize > kMaxPlistBytes)
        return nil;
    NSData *data = [NSData dataWithContentsOfFile:plistPath options:0 error:NULL];
    if (!data || data.length > kMaxPlistBytes)
        return nil;
    id root = [NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable format:NULL error:NULL];
    if (![root isKindOfClass:NSDictionary.class])
        return nil;
    return SweepString(((NSDictionary *)root)[@"Label"]);
}

NSArray<SweepItem *> *SweepLaunchRows(NSString *dir, SweepSysKind kind, NSString *bundleID, NSString *selfID,
                                      NSArray<NSString *> *others)
{
    NSMutableArray<SweepItem *> *rows = [NSMutableArray array];
    NSArray<NSString *> *names = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:NULL]
        sortedArrayUsingSelector:@selector(compare:)];
    for (NSString *name in names) {
        SweepMatch match = SweepPlistMatch(name, bundleID, selfID, others);
        if (match == SWEEP_MATCH_NONE)
            continue;
        NSString *path = [dir stringByAppendingPathComponent:name];
        if (!sweep_path_is_entry_of(path.fileSystemRepresentation, dir.fileSystemRepresentation))
            continue;
        SweepItem *item = [SweepItem systemItemWithKind:kind url:[NSURL fileURLWithPath:path] match:match];
        if (kind == SWEEP_SYS_LAUNCH_USER) {
            NSString *label = SweepLaunchLabel(path);
            if (label && SweepIDMatch(label, bundleID, selfID, others) != SWEEP_MATCH_NONE)
                item.jobLabel = label;
        }
        [rows addObject:item];
    }
    return rows;
}

NSArray<SweepItem *> *SweepKeychainRows(NSArray<NSDictionary *> *attributes, NSString *bundleID, NSString *selfID,
                                        NSArray<NSString *> *others)
{
    NSMutableArray<SweepItem *> *rows = [NSMutableArray array];
    for (NSDictionary *attrs in attributes) {
        if (![attrs isKindOfClass:NSDictionary.class])
            continue;
        NSData *ref = attrs[(__bridge id)kSecValuePersistentRef];
        NSString *service = SweepString(attrs[(__bridge id)kSecAttrService]);
        NSString *group = SweepString(attrs[(__bridge id)kSecAttrAccessGroup]);
        if (![ref isKindOfClass:NSData.class] || ref.length == 0 || (!service && !group))
            continue;
        SweepMatch match = SweepKeychainMatch(service, group, bundleID, selfID, others);
        if (match == SWEEP_MATCH_NONE)
            continue;
        SweepItem *item = [SweepItem systemItemWithKind:SWEEP_SYS_KEYCHAIN url:nil match:match];
        item.keychainRef = ref;
        item.service = service ?: group;
        item.account = SweepString(attrs[(__bridge id)kSecAttrAccount]);
        [rows addObject:item];
    }
    return rows;
}

NSArray<SweepItem *> *SweepGuideRows(BOOL menuBarPane)
{
    NSMutableArray<SweepItem *> *rows = [NSMutableArray array];
    NSMutableArray<NSNumber *> *guides = [NSMutableArray arrayWithObjects:@(SweepGuideLoginItems), @(SweepGuideNotifications), nil];
    if (menuBarPane)
        [guides addObject:@(SweepGuideMenuBar)];
    for (NSNumber *guide in guides) {
        SweepItem *item = [SweepItem systemItemWithKind:SWEEP_SYS_GUIDE url:nil match:SWEEP_MATCH_NONE];
        item.guide = (SweepGuide)guide.integerValue;
        [rows addObject:item];
    }
    return rows;
}

/// Generic passwords: attributes and persistent refs only, never the secret data.
static NSArray<NSDictionary *> *SweepKeychainAttributes(void)
{
    NSDictionary *query = @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitAll,
        (__bridge id)kSecReturnAttributes: @YES,
        (__bridge id)kSecReturnPersistentRef: @YES,
    };
    CFTypeRef result = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &result) != errSecSuccess || !result)
        return @[];
    id items = CFBridgingRelease(result);
    return [items isKindOfClass:NSArray.class] ? items : @[];
}

NSArray<SweepItem *> *SweepFindSystemItems(SweepApp *app, NSString *selfID, NSArray<NSString *> *others)
{
    NSString *bundleID = app.bundleID;
    if (!sweep_bundle_id_is_valid(bundleID.UTF8String))
        return @[];
    NSMutableArray<SweepItem *> *rows = [NSMutableArray arrayWithObject:[SweepItem headerItem]];
    if (sweep_privacy_reset_allowed(bundleID.UTF8String, selfID.UTF8String))
        [rows addObject:[SweepItem systemItemWithKind:SWEEP_SYS_PRIVACY url:nil match:SWEEP_MATCH_EXACT]];
    [rows addObjectsFromArray:SweepLaunchRows(SweepUserLaunchAgentsPath(), SWEEP_SYS_LAUNCH_USER, bundleID, selfID, others)];
    for (NSString *dir in @[ @"/Library/LaunchAgents", @"/Library/LaunchDaemons" ])
        [rows addObjectsFromArray:SweepLaunchRows(dir, SWEEP_SYS_LAUNCH_ADMIN, bundleID, selfID, others)];
    [rows addObjectsFromArray:SweepKeychainRows(SweepKeychainAttributes(), bundleID, selfID, others)];
    BOOL menuBarPane = NSProcessInfo.processInfo.operatingSystemVersion.majorVersion >= 26;
    [rows addObjectsFromArray:SweepGuideRows(menuBarPane)];
    return rows;
}

BOOL SweepHasFullDiskAccess(void)
{
    static NSString *const kTccDb = @"Library/Application Support/com.apple.TCC/TCC.db";
    // The system database is normally present; the per-user one is not on every macOS version.
    NSString *paths[] = { [@"/" stringByAppendingString:kTccDb],
                          [NSHomeDirectory() stringByAppendingPathComponent:kTccDb] };
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) {
        int fd = open(paths[i].fileSystemRepresentation, O_RDONLY);
        if (fd >= 0) {
            close(fd);
            return YES;
        }
        if (errno == EPERM || errno == EACCES)
            return NO;
    }
    // Unknown (no database found): do not warn; removal still reports EPERM per item.
    return YES;
}

BOOL SweepResetPrivacy(NSString *bundleID, NSString *selfID)
{
    NSArray<NSString *> *arguments = SweepPrivacyResetArguments(bundleID, selfID);
    if (!arguments)
        return NO;
    return SweepRunQuietly([NSURL fileURLWithPath:kTccutil], arguments, kPrivacyResetTimeout);
}

typedef Boolean (*SweepSMJobRemoveFn)(CFStringRef, CFStringRef, AuthorizationRef, Boolean, CFErrorRef *);

SweepJobStop SweepStopUserJob(SweepItem *item, NSString *bundleID, NSString *selfID, NSArray<NSString *> *others)
{
    NSString *dir = SweepUserLaunchAgentsPath();
    NSString *path = item.url.path;
    if (item.kind != SweepItemKindSystem || item.systemKind != SWEEP_SYS_LAUNCH_USER || !path ||
        !sweep_path_is_entry_of(path.fileSystemRepresentation, dir.fileSystemRepresentation) ||
        SweepPlistMatch(path.lastPathComponent, bundleID, selfID, others) == SWEEP_MATCH_NONE)
        return SweepJobStopFailed;
    NSString *label = SweepLaunchLabel(path);
    if (!label)
        return SweepJobStopNoJob;
    if (SweepIDMatch(label, bundleID, selfID, others) == SWEEP_MATCH_NONE)
        return SweepJobStopFailed; // never stop a job the app does not own

    // Deprecated (Apple plans to remove it): resolved at runtime, missing = fail safe.
    SweepSMJobRemoveFn jobRemove = (SweepSMJobRemoveFn)dlsym(RTLD_DEFAULT, "SMJobRemove");
    CFStringRef *domainPtr = (CFStringRef *)dlsym(RTLD_DEFAULT, "kSMDomainUserLaunchd");
    CFStringRef domain = domainPtr ? *domainPtr : NULL;
    if (!jobRemove || !domain)
        return SweepJobStopFailed;
    CFErrorRef error = NULL;
    Boolean ok = jobRemove(domain, (__bridge CFStringRef)label, NULL, true, &error);
    BOOL notLoaded = NO;
    if (error) {
        // A job that is not loaded is already stopped: nothing keeps running.
        CFIndex code = CFErrorGetCode(error);
        CFStringRef errorDomain = CFErrorGetDomain(error);
        notLoaded = (code == kSMErrorJobNotFound && !CFEqual(errorDomain, kCFErrorDomainPOSIX)) ||
                    (code == ESRCH && CFEqual(errorDomain, kCFErrorDomainPOSIX));
        CFRelease(error);
    }
    return ok || notLoaded ? SweepJobStopDone : SweepJobStopFailed;
}

BOOL SweepDeleteKeychainItem(SweepItem *item, NSString *bundleID, NSString *selfID, NSArray<NSString *> *others)
{
    NSData *ref = item.keychainRef;
    if (item.kind != SweepItemKindSystem || item.systemKind != SWEEP_SYS_KEYCHAIN || ref.length == 0)
        return NO;
    NSDictionary *read = @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecValuePersistentRef: ref,
        (__bridge id)kSecReturnAttributes: @YES,
        (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
    };
    CFTypeRef result = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)read, &result) != errSecSuccess || !result)
        return NO;
    NSDictionary *attrs = CFBridgingRelease(result);
    if (![attrs isKindOfClass:NSDictionary.class])
        return NO;
    NSString *service = SweepString(attrs[(__bridge id)kSecAttrService]);
    NSString *group = SweepString(attrs[(__bridge id)kSecAttrAccessGroup]);
    if (SweepKeychainMatch(service, group, bundleID, selfID, others) == SWEEP_MATCH_NONE)
        return NO; // the ref no longer points at one of this app's items
    NSDictionary *remove = @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecValuePersistentRef: ref,
    };
    return SecItemDelete((__bridge CFDictionaryRef)remove) == errSecSuccess;
}
