// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "net_select.h"

#include <string.h>

int pulse_net_name_blocked(const char *name)
{
    static const char *const blocked[] = {
        "awdl", "llw", "bridge", "ap", "anpi", "anri", "vmenet", "feth",
        "utun", "ipsec", "gif", "stf", "lo"
    };
    size_t i;

    if (!name)
        return 1;
    for (i = 0; i < sizeof(blocked) / sizeof(blocked[0]); i++) {
        if (strncmp(name, blocked[i], strlen(blocked[i])) == 0)
            return 1;
    }
    return 0;
}

int pulse_net_counts_interface(const char *name, int eligible,
                               const char *primary, int primary_present)
{
    if (!name)
        return 0;
    if (primary && primary[0] != '\0' && primary_present)
        return strncmp(name, primary, PULSE_NET_IFNAME_CAP) == 0;
    return eligible ? 1 : 0;
}
