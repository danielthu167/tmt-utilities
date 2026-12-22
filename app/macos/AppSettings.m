// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "AppSettings.h"

#include "monitor.h"

static NSString *const kShowMemory = @"pulse.showMemory";
static NSString *const kShowCPU = @"pulse.showCPU";
static NSString *const kShowTemperature = @"pulse.showTemperature";
static NSString *const kShowNetwork = @"pulse.showNetwork";
static NSString *const kRefreshInterval = @"pulse.refreshInterval";
static NSString *const kMemoryShowsPressure = @"pulse.memoryShowsPressure";
static NSString *const kUsageRange = @"pulse.usageRange";
static NSString *const kShowPublicIP = @"pulse.showPublicIP";

@implementation AppSettings {
    NSUserDefaults *_defaults;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        PulseSettings d;
        pulse_settings_defaults(&d);
        _defaults = defaults;
        [_defaults registerDefaults:@{
            kShowMemory: @(d.show_memory != 0),
            kShowCPU: @(d.show_cpu != 0),
            kShowTemperature: @(d.show_temperature != 0),
            kShowNetwork: @(d.show_network != 0),
            kRefreshInterval: @(d.refresh_interval_sec),
            kMemoryShowsPressure: @(d.memory_shows_pressure != 0),
            kShowPublicIP: @YES,
        }];
    }
    return self;
}

- (BOOL)showMemory { return [_defaults boolForKey:kShowMemory]; }
- (void)setShowMemory:(BOOL)value { [_defaults setBool:value forKey:kShowMemory]; }
- (BOOL)showCPU { return [_defaults boolForKey:kShowCPU]; }
- (void)setShowCPU:(BOOL)value { [_defaults setBool:value forKey:kShowCPU]; }
- (BOOL)showTemperature { return [_defaults boolForKey:kShowTemperature]; }
- (void)setShowTemperature:(BOOL)value { [_defaults setBool:value forKey:kShowTemperature]; }
- (BOOL)showNetwork { return [_defaults boolForKey:kShowNetwork]; }
- (void)setShowNetwork:(BOOL)value { [_defaults setBool:value forKey:kShowNetwork]; }
- (BOOL)memoryShowsPressure { return [_defaults boolForKey:kMemoryShowsPressure]; }
- (void)setMemoryShowsPressure:(BOOL)value { [_defaults setBool:value forKey:kMemoryShowsPressure]; }

- (NSInteger)refreshInterval
{
    NSInteger value = [_defaults integerForKey:kRefreshInterval];
    return pulse_settings_valid_interval((int)value) ? value : 1;
}

- (void)setRefreshInterval:(NSInteger)value
{
    if (pulse_settings_valid_interval((int)value))
        [_defaults setInteger:value forKey:kRefreshInterval];
}

- (BOOL)showPublicIP { return [_defaults boolForKey:kShowPublicIP]; }
- (void)setShowPublicIP:(BOOL)value { [_defaults setBool:value forKey:kShowPublicIP]; }

- (NSInteger)usageRange
{
    NSInteger value = [_defaults integerForKey:kUsageRange];
    return value >= 0 && value <= 3 ? value : 0;
}

- (void)setUsageRange:(NSInteger)value
{
    if (value >= 0 && value <= 3)
        [_defaults setInteger:value forKey:kUsageRange];
}

@end

NSString *TMTAppDisplayName(void)
{
    NSDictionary *info = NSBundle.mainBundle.infoDictionary;
    NSString *name = info[@"CFBundleDisplayName"] ?: info[@"CFBundleName"];
    return name.length ? name : @"TMT Utilities";
}
