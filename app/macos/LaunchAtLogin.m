// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "LaunchAtLogin.h"

#import <ServiceManagement/ServiceManagement.h>

@implementation LaunchAtLogin

+ (BOOL)isEnabled
{
    return SMAppService.mainAppService.status == SMAppServiceStatusEnabled;
}

+ (BOOL)setEnabled:(BOOL)enabled error:(NSError **)error
{
    SMAppService *service = SMAppService.mainAppService;
    BOOL ok = enabled ? [service registerAndReturnError:error]
                      : [service unregisterAndReturnError:error];

    // The user may have to approve the login item in System Settings.
    if (ok && enabled && service.status == SMAppServiceStatusRequiresApproval)
        [SMAppService openSystemSettingsLoginItems];
    return ok;
}

@end
