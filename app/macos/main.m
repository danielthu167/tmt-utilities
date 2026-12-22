// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppDelegate.h"
#import "TMTReset.h"
#import "tmt_product.h"
#if TMT_WITH_SNAP
#import "SnapReceipt.h"
#endif

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        // Reset to Defaults from the Hub: done before anything starts, then exit.
        if (TMTResetHandleLaunch(argc, argv))
            return 0;
#if TMT_WITH_SNAP
        // `TMT Snap receipt …` from a terminal: runs and exits, no window, hotkey or permission.
        int exitCode = SnapReceiptHandleCommandLine(argc, argv);
        if (exitCode >= 0)
            return exitCode;
#endif
        NSApplication *app = NSApplication.sharedApplication;
        AppDelegate *delegate = [[AppDelegate alloc] init];
        app.delegate = delegate;
        app.activationPolicy = NSApplicationActivationPolicyAccessory;
        [app run];
    }
    return 0;
}
