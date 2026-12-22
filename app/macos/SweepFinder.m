// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SweepFinder.h"

#import <AppKit/AppKit.h>
#import <CoreServices/CoreServices.h>

#include <sys/stat.h>
#include <unistd.h>

static NSString *const kFinderID = @"com.apple.finder";
static const NSTimeInterval kFinderTimeout = 300.0; // the password prompt waits for the user
static const NSTimeInterval kFinderLaunchWait = 10.0;

BOOL SweepBundleNeedsFinder(NSURL *url)
{
    struct stat st;
    const char *path = url.path.fileSystemRepresentation;
    const char *parent = url.path.stringByDeletingLastPathComponent.fileSystemRepresentation;
    if (!path || !parent || lstat(path, &st) != 0)
        return NO; // gone or unreadable: the normal path reports it
    return st.st_uid != getuid() || access(path, W_OK) != 0 || access(parent, W_OK) != 0;
}

BOOL SweepErrorIsPermission(NSError *error)
{
    if (!error)
        return NO;
    NSError *posix = [error.domain isEqualToString:NSPOSIXErrorDomain] ? error : error.userInfo[NSUnderlyingErrorKey];
    if ([error.domain isEqualToString:NSCocoaErrorDomain] &&
        (error.code == NSFileReadNoPermissionError || error.code == NSFileWriteNoPermissionError))
        return YES;
    return [posix.domain isEqualToString:NSPOSIXErrorDomain] && (posix.code == EPERM || posix.code == EACCES);
}

static SweepFinderResult SweepFinderMap(OSStatus status)
{
    switch (status) {
    case noErr:
        return SweepFinderTrashed;
    case userCanceledErr:
        return SweepFinderCancelled;
    case errAEEventNotPermitted:
    case errAEEventWouldRequireUserConsent:
        return SweepFinderDenied;
    default:
        return SweepFinderFailed;
    }
}

/// One permission check + delete event; the AppleEvent / OS status.
static OSStatus SweepFinderSendDelete(NSURL *url)
{
    NSAppleEventDescriptor *finder = [NSAppleEventDescriptor descriptorWithBundleIdentifier:kFinderID];
    // Finder's delete command is core/delo (kAECoreSuite/kAEDelete), not aevt.
    // Asks only when macOS never asked before; a stored answer returns at once.
    OSStatus status = AEDeterminePermissionToAutomateTarget(finder.aeDesc, kAECoreSuite, kAEDelete, true);
    if (status != noErr)
        return status;
    NSAppleEventDescriptor *event = [NSAppleEventDescriptor appleEventWithEventClass:kAECoreSuite
                                                                             eventID:kAEDelete
                                                                    targetDescriptor:finder
                                                                            returnID:kAutoGenerateReturnID
                                                                       transactionID:kAnyTransactionID];
    [event setParamDescriptor:[NSAppleEventDescriptor descriptorWithFileURL:url] forKeyword:keyDirectObject];
    NSError *error = nil;
    NSAppleEventDescriptor *reply = [event sendEventWithOptions:NSAppleEventSendWaitForReply | NSAppleEventSendCanInteract
                                                        timeout:kFinderTimeout
                                                          error:&error];
    if (error)
        status = (OSStatus)error.code;
    else if ([reply paramDescriptorForKeyword:keyErrorNumber])
        status = [reply paramDescriptorForKeyword:keyErrorNumber].int32Value;
    return status;
}

/// Starts Finder (it can be quit with a defaults setting) and waits until it runs. Blocking.
static BOOL SweepLaunchFinder(void)
{
    NSURL *app = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:kFinderID];
    if (!app)
        return NO;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block BOOL launched = NO;
    NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
    config.activates = NO;
    [NSWorkspace.sharedWorkspace openApplicationAtURL:app
                                        configuration:config
                                    completionHandler:^(NSRunningApplication *running, NSError *error) {
                                        launched = running != nil && error == nil;
                                        dispatch_semaphore_signal(done);
                                    }];
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kFinderLaunchWait * NSEC_PER_SEC))) != 0)
        return NO;
    return launched;
}

SweepFinderResult SweepFinderTrash(NSURL *url, OSStatus *code)
{
    OSStatus status = SweepFinderSendDelete(url);
    if (status == procNotFound && SweepLaunchFinder())
        status = SweepFinderSendDelete(url); // once: a second procNotFound maps to Failed
    BOOL exists = [NSFileManager.defaultManager fileExistsAtPath:url.path];
    if (status == noErr && exists)
        status = ioErr; // Finder answered but the bundle is still there
    else if (status != noErr && !exists)
        status = noErr; // e.g. errAETimeout after Finder already moved it: it is in the Trash
    if (code)
        *code = status;
    return SweepFinderMap(status);
}
