// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * CPU temperature on Apple Silicon.
 *
 * There is no public API. Like iStat Menus / Stats, this reads the Apple
 * vendor temperature sensors through the IOHIDEventSystemClient SPI (no
 * root needed). Every symbol is resolved with dlsym at runtime, so a
 * future macOS that removes them only makes temperature "unavailable".
 * Sensors: "PMU tdie*" (CPU die, M1-M4); fallback "*ACC MTR Temp*" (M1).
 * Intel Macs are not supported (no SMC fallback) and report unavailable.
 */
#include "platform_macos.h"

#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <string.h>

typedef CFTypeRef (*ClientCreateFn)(CFAllocatorRef);
typedef int (*ClientSetMatchingFn)(CFTypeRef, CFDictionaryRef);
typedef CFArrayRef (*ClientCopyServicesFn)(CFTypeRef);
typedef CFTypeRef (*ServiceCopyPropertyFn)(CFTypeRef, CFStringRef);
typedef CFTypeRef (*ServiceCopyEventFn)(CFTypeRef, int64_t, int32_t, int64_t);
typedef double (*EventGetFloatFn)(CFTypeRef, int32_t);

enum {
    kHidEventTypeTemperature = 15,
    kHidPageAppleVendor = 0xff00,
    kHidUsageTemperatureSensor = 5
};

/* Sensors may not be enumerable yet right after boot (Launch at Login), so a
 * failed discovery is retried a few times, spaced out, before giving up. */
enum { kRetryEveryCalls = 30, kMaxAttempts = 6 };

static struct {
    int attempts;
    int calls_until_retry;
    int unsupported;        /* SPI symbols missing: never retry */
    int available;
    CFTypeRef client;
    CFMutableArrayRef services;
    ServiceCopyEventFn copy_event;
    EventGetFloatFn get_float;
} g;

static int product_contains(CFTypeRef service, ServiceCopyPropertyFn copy_property, const char *needle)
{
    char buf[128];
    int match = 0;
    CFTypeRef value = copy_property(service, CFSTR("Product"));

    if (!value)
        return 0;
    if (CFGetTypeID(value) == CFStringGetTypeID() &&
        CFStringGetCString((CFStringRef)value, buf, sizeof(buf), kCFStringEncodingUTF8))
        match = strstr(buf, needle) != NULL;
    CFRelease(value);
    return match;
}

static CFDictionaryRef create_matching(void)
{
    int page = kHidPageAppleVendor;
    int usage = kHidUsageTemperatureSensor;
    CFNumberRef values[2];
    const void *keys[2] = { CFSTR("PrimaryUsagePage"), CFSTR("PrimaryUsage") };
    CFDictionaryRef dict;

    values[0] = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &page);
    values[1] = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &usage);
    dict = CFDictionaryCreate(kCFAllocatorDefault, keys, (const void **)values, 2,
                              &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(values[0]);
    CFRelease(values[1]);
    return dict;
}

static void release_discovery(void)
{
    if (g.services) {
        CFRelease(g.services);
        g.services = NULL;
    }
    if (g.client) {
        CFRelease(g.client);
        g.client = NULL;
    }
    g.available = 0;
}

static void temperature_init(void)
{
    static const char *const needles[] = { "tdie", "ACC MTR Temp" };
    ClientCreateFn create;
    ClientSetMatchingFn set_matching;
    ClientCopyServicesFn copy_services;
    ServiceCopyPropertyFn copy_property;
    CFDictionaryRef matching;
    CFArrayRef all;
    size_t n;

    g.attempts++;

    create = (ClientCreateFn)dlsym(RTLD_DEFAULT, "IOHIDEventSystemClientCreate");
    set_matching = (ClientSetMatchingFn)dlsym(RTLD_DEFAULT, "IOHIDEventSystemClientSetMatching");
    copy_services = (ClientCopyServicesFn)dlsym(RTLD_DEFAULT, "IOHIDEventSystemClientCopyServices");
    copy_property = (ServiceCopyPropertyFn)dlsym(RTLD_DEFAULT, "IOHIDServiceClientCopyProperty");
    g.copy_event = (ServiceCopyEventFn)dlsym(RTLD_DEFAULT, "IOHIDServiceClientCopyEvent");
    g.get_float = (EventGetFloatFn)dlsym(RTLD_DEFAULT, "IOHIDEventGetFloatValue");
    if (!create || !set_matching || !copy_services || !copy_property || !g.copy_event || !g.get_float) {
        g.unsupported = 1;
        return;
    }

    g.client = create(kCFAllocatorDefault);
    if (!g.client)
        return;

    matching = create_matching();
    if (!matching) {
        release_discovery();
        return;
    }
    set_matching(g.client, matching);
    CFRelease(matching);

    all = copy_services(g.client);
    if (!all) {
        release_discovery();
        return;
    }

    g.services = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
    for (n = 0; n < sizeof(needles) / sizeof(needles[0]) && g.services; n++) {
        CFIndex i, count = CFArrayGetCount(all);
        for (i = 0; i < count; i++) {
            CFTypeRef service = CFArrayGetValueAtIndex(all, i);
            if (product_contains(service, copy_property, needles[n]))
                CFArrayAppendValue(g.services, service);
        }
        if (CFArrayGetCount(g.services) > 0)
            break;
    }
    CFRelease(all);

    g.available = g.services && CFArrayGetCount(g.services) > 0;
    if (!g.available)
        release_discovery(); /* don't hold an IOHID client for nothing */
}

/* 1 when discovery should run on this call. */
static int should_discover(void)
{
    if (g.available || g.unsupported || g.attempts >= kMaxAttempts)
        return 0;
    if (g.attempts == 0)
        return 1;
    if (--g.calls_until_retry > 0)
        return 0;
    return 1;
}

MonitorResult pulse_macos_temperature_get_cpu(TemperatureStats *stats)
{
    CFIndex i, count;
    double sum = 0.0;
    int n = 0;

    stats->available = 0;
    stats->temperature_celsius = 0.0;

    if (should_discover()) {
        temperature_init();
        g.calls_until_retry = kRetryEveryCalls;
    }
    if (!g.available)
        return MONITOR_UNAVAILABLE;

    count = CFArrayGetCount(g.services);
    for (i = 0; i < count; i++) {
        CFTypeRef service = CFArrayGetValueAtIndex(g.services, i);
        CFTypeRef event = g.copy_event(service, kHidEventTypeTemperature, 0, 0);
        double value;

        if (!event)
            continue;
        value = g.get_float(event, kHidEventTypeTemperature << 16);
        CFRelease(event);
        if (value > 0.0 && value < 150.0) {
            sum += value;
            n++;
        }
    }

    if (n == 0)
        return MONITOR_UNAVAILABLE;

    stats->temperature_celsius = sum / n;
    stats->available = 1;
    return MONITOR_OK;
}
