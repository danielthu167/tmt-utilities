// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Primary interface via SCDynamicStore ("State:/Network/Global/IPv4",
 * falling back to the IPv6 key when there is no IPv4 default route), kind
 * (Wi-Fi / Ethernet / other) via SCNetworkInterfaceCopyAll() matched by BSD
 * name, and local addresses via getifaddrs() filtered to that interface
 * (link-local IPv6 -- fe80:: -- is skipped in favor of a global address).
 * No primary interface (offline) -> MONITOR_UNAVAILABLE, UI shows "--".
 */
#include "pulse_netinfo.h"
#include "platform_macos.h"

#include <SystemConfiguration/SystemConfiguration.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <string.h>

int pulse_macos_copy_primary_interface(char out[PULSE_NET_IFNAME_CAP])
{
    static const CFStringRef keys[2] = {
        CFSTR("State:/Network/Global/IPv4"),
        CFSTR("State:/Network/Global/IPv6")
    };
    SCDynamicStoreRef store;
    int found = 0;
    size_t i;

    store = SCDynamicStoreCreate(NULL, CFSTR("com.tmt.utilities.pulse"), NULL, NULL);
    if (!store)
        return 0;

    for (i = 0; i < 2 && !found; i++) {
        CFPropertyListRef value = SCDynamicStoreCopyValue(store, keys[i]);
        if (!value)
            continue;
        if (CFGetTypeID(value) == CFDictionaryGetTypeID()) {
            CFDictionaryRef dict = (CFDictionaryRef)value;
            CFStringRef iface = (CFStringRef)CFDictionaryGetValue(dict, CFSTR("PrimaryInterface"));
            if (iface && CFGetTypeID(iface) == CFStringGetTypeID() &&
                CFStringGetCString(iface, out, PULSE_NET_IFNAME_CAP, kCFStringEncodingUTF8))
                found = 1;
        }
        CFRelease(value);
    }

    CFRelease(store);
    return found;
}

/* PulseIfKind for a BSD name, via SCNetworkInterfaceCopyAll(). Defaults to
 * PULSE_IF_OTHER when the interface isn't found or isn't Wi-Fi/Ethernet. */
static PulseIfKind lookup_kind(const char *bsd_name)
{
    PulseIfKind kind = PULSE_IF_OTHER;
    CFArrayRef interfaces = SCNetworkInterfaceCopyAll();
    CFIndex i, count;

    if (!interfaces)
        return kind;

    count = CFArrayGetCount(interfaces);
    for (i = 0; i < count; i++) {
        SCNetworkInterfaceRef iface = (SCNetworkInterfaceRef)CFArrayGetValueAtIndex(interfaces, i);
        CFStringRef name = SCNetworkInterfaceGetBSDName(iface);
        CFStringRef type;
        char buf[16];

        if (!name || !CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8))
            continue;
        if (strncmp(buf, bsd_name, sizeof(buf)) != 0)
            continue;

        type = SCNetworkInterfaceGetInterfaceType(iface);
        if (type && CFEqual(type, kSCNetworkInterfaceTypeIEEE80211))
            kind = PULSE_IF_WIFI;
        else if (type && CFEqual(type, kSCNetworkInterfaceTypeEthernet))
            kind = PULSE_IF_ETHERNET;
        else
            kind = PULSE_IF_OTHER;
        break;
    }

    CFRelease(interfaces);
    return kind;
}

/* Fills info->ipv4/ipv6 from getifaddrs() for `bsd_name`. ipv6 keeps the
 * first global (non link-local) address found. */
static void fill_addresses(const char *bsd_name, PulseNetInfo *info)
{
    struct ifaddrs *list = NULL, *it;

    info->ipv4[0] = '\0';
    info->ipv6[0] = '\0';

    if (getifaddrs(&list) != 0)
        return;

    for (it = list; it; it = it->ifa_next) {
        if (!it->ifa_addr || !it->ifa_name || strcmp(it->ifa_name, bsd_name) != 0)
            continue;

        if (it->ifa_addr->sa_family == AF_INET && info->ipv4[0] == '\0') {
            const struct sockaddr_in *sin = (const struct sockaddr_in *)(const void *)it->ifa_addr;
            inet_ntop(AF_INET, &sin->sin_addr, info->ipv4, sizeof(info->ipv4));
        } else if (it->ifa_addr->sa_family == AF_INET6 && info->ipv6[0] == '\0') {
            const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)(const void *)it->ifa_addr;
            if (!IN6_IS_ADDR_LINKLOCAL(&sin6->sin6_addr))
                inet_ntop(AF_INET6, &sin6->sin6_addr, info->ipv6, sizeof(info->ipv6));
        }
    }

    freeifaddrs(list);
}

MonitorResult pulse_netinfo_get(PulseNetInfo *info)
{
    char bsd_name[PULSE_NET_IFNAME_CAP];

    memset(info, 0, sizeof(*info));

    if (!pulse_macos_copy_primary_interface(bsd_name))
        return MONITOR_UNAVAILABLE;

    strncpy(info->name, bsd_name, sizeof(info->name) - 1);
    info->name[sizeof(info->name) - 1] = '\0';
    info->kind = lookup_kind(bsd_name);
    fill_addresses(bsd_name, info);

    return MONITOR_OK;
}
