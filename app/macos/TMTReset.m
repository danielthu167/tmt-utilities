// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTReset.h"

#import <ServiceManagement/ServiceManagement.h>

#include "hub_ipc.h"
#include "hub_migrate.h"
#import "HubDefaults.h"
#import "TMTAppPeers.h"
#import "tmt_product.h"

void TMTResetClearDefaults(NSString *bundleId)
{
    CFStringRef appId = (__bridge CFStringRef)bundleId;
    CFPreferencesAppSynchronize(appId);   // see what the app last wrote
    NSArray *keys = CFBridgingRelease(CFPreferencesCopyKeyList(appId, kCFPreferencesCurrentUser, kCFPreferencesAnyHost));
    for (id key in keys)
        if ([key isKindOfClass:NSString.class] && !hub_reset_keeps_key([key UTF8String]))
            CFPreferencesSetAppValue((__bridge CFStringRef)key, NULL, appId);
    CFPreferencesAppSynchronize(appId);
}

void TMTResetForgetLoginItem(void)
{
    const HubDefaults *defaults = HubDefaultsShared();
    SMAppService *service = SMAppService.mainAppService;
    // The app's own value; the Hub (not in the catalog) uses the common one.
    // Beta never registers, so its wanted state is always "not registered".
    const HubAppDefaults *own = hub_defaults_app(defaults, TMT_PRODUCT_ID);
    BOOL want = !TMTPeerBetaChannel() &&
                (own ? own->launch_at_login : defaults->launch_at_login);
    if (want) {
        if (service.status != SMAppServiceStatusEnabled)
            [service registerAndReturnError:NULL];
    } else {
        if (service.status != SMAppServiceStatusNotRegistered)
            [service unregisterAndReturnError:NULL];
    }
}

BOOL TMTResetHandleLaunch(int argc, const char *const argv[])
{
    if (!hub_reset_requested(argc, argv))
        return NO;
    TMTResetForgetLoginItem();
    NSString *own = NSBundle.mainBundle.bundleIdentifier;
    if (own) {
        TMTResetClearDefaults(own);
        // Last, so the Hub reads "done" only once everything above ran.
        CFStringRef appId = (__bridge CFStringRef)own;
        CFPreferencesSetAppValue(CFSTR(HUB_RESET_DONE_KEY), kCFBooleanTrue, appId);
        CFPreferencesAppSynchronize(appId);   // the process exits next: flush before the Hub looks
    }
    return YES;
}
