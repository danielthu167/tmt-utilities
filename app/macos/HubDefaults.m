// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "HubDefaults.h"

static BOOL IsBool(id value)
{
    return [value isKindOfClass:NSNumber.class] && CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID();
}

NSUInteger HubDefaultsApply(NSDictionary *plist, HubDefaults *out)
{
    NSUInteger skipped = 0;
    if (![plist isKindOfClass:NSDictionary.class] || !out)
        return skipped;

    id common = plist[@"common"];
    if ([common isKindOfClass:NSDictionary.class]) {
        id login = common[@"launchAtLogin"];
        if (IsBool(login))
            out->launch_at_login = [login boolValue];
        else if (login)
            skipped++;

        id commonEnabled = common[@"enabled"];
        id commonIcon = common[@"showIcon"];
        if (commonEnabled && !IsBool(commonEnabled)) {
            skipped++;
            commonEnabled = nil;
        }
        if (commonIcon && !IsBool(commonIcon)) {
            skipped++;
            commonIcon = nil;
        }
        if (commonEnabled || commonIcon || IsBool(login)) {
            for (size_t i = 0; i < HUB_APP_COUNT; i++) {
                int en = commonEnabled ? [commonEnabled boolValue] : out->apps[i].enabled;
                int ic = commonIcon ? [commonIcon boolValue] : out->apps[i].show_icon;
                hub_defaults_set_app(out, out->apps[i].id, en, ic);
                if (IsBool(login))
                    hub_defaults_set_app_launch(out, out->apps[i].id, out->launch_at_login);
            }
        }
    }

    id apps = plist[@"apps"];
    if (![apps isKindOfClass:NSDictionary.class])
        return skipped;
    for (id key in apps) {
        id entry = apps[key];
        const HubAppDefaults *current = [key isKindOfClass:NSString.class] ? hub_defaults_app(out, [key UTF8String]) : NULL;
        if (!current || ![entry isKindOfClass:NSDictionary.class]) {
            skipped++;
            continue;
        }
        id enabled = entry[@"enabled"];
        id icon = entry[@"showIcon"];
        id launch = entry[@"launchAtLogin"];
        // A missing key keeps the built-in value; a key of the wrong type skips the entry.
        if ((enabled && !IsBool(enabled)) || (icon && !IsBool(icon)) || (launch && !IsBool(launch))) {
            skipped++;
            continue;
        }
        hub_defaults_set_app(out, [key UTF8String], enabled ? [enabled boolValue] : current->enabled,
                             icon ? [icon boolValue] : current->show_icon);
        if (launch)
            hub_defaults_set_app_launch(out, [key UTF8String], [launch boolValue]);
    }
    return skipped;
}

void HubDefaultsLoad(NSBundle *bundle, HubDefaults *out)
{
    hub_defaults_builtin(out);
    NSURL *url = [bundle URLForResource:@"AppDefaults" withExtension:@"plist"];
    NSDictionary *plist = url ? [NSDictionary dictionaryWithContentsOfURL:url] : nil;
    if (plist)
        HubDefaultsApply(plist, out);
}

const HubDefaults *HubDefaultsShared(void)
{
    static HubDefaults shared;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        HubDefaultsLoad(NSBundle.mainBundle, &shared);
    });
    return &shared;
}
