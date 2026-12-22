// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * pulse-probe: prints N snapshots (default 5) at 1 s intervals.
 * Development tool for verifying the backend without the UI.
 * Windows only: `pulse-probe public-ip [beta]` runs the public IP lookup once
 * (one request to the TMT server, see pulse_publicip.h) and prints the result.
 */
#include "format.h"
#include "monitor.h"
#include "pulse_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "pulse_publicip.h"
static void sleep_one_second(void) { Sleep(1000); }

static int probe_public_ip(int beta)
{
    PulseWhoami who;
    char location[200];

    if (pulse_publicip_fetch(beta, "pulse-probe", &who) != MONITOR_OK) {
        printf("public ip: unavailable\n");
        return 1;
    }
    pulse_whoami_location(&who, location, sizeof(location));
    printf("public ip: %s\nlocation: %s\n", who.ip, location);
    return 0;
}
#else
#include <time.h>
static void sleep_one_second(void)
{
    struct timespec one_second = { 1, 0 };
    nanosleep(&one_second, NULL);
}
#endif

int main(int argc, char **argv)
{
    int count = argc > 1 ? atoi(argv[1]) : 5;
    MonitorContext ctx;
    MonitorSnapshot s;
    int i;

#ifdef _WIN32
    if (argc > 1 && strcmp(argv[1], "public-ip") == 0)
        return probe_public_ip(argc > 2 && strcmp(argv[2], "beta") == 0);
#endif
    monitor_init(&ctx, pulse_platform_backend());
    monitor_sample(&ctx, &s); /* prime deltas */

    for (i = 0; i < count; i++) {
        char cpu[16], mem[16], temp[16], up[32], down[32];

        sleep_one_second();
        monitor_sample(&ctx, &s);

        format_percent(s.cpu.total_usage, cpu, sizeof(cpu));
        format_percent(s.memory.usage_percent, mem, sizeof(mem));
        format_temperature(s.temperature.temperature_celsius, s.temperature.available, temp, sizeof(temp));
        format_transfer_rate(s.network.tx_bytes_per_sec, up, sizeof(up));
        format_transfer_rate(s.network.rx_bytes_per_sec, down, sizeof(down));

        printf("cpu=%s(st=%d) mem=%s(st=%d, used=%llu/%llu, pressure=%.0f%%) temp=%s(st=%d) up=%s down=%s(st=%d)\n",
               cpu, s.status.cpu, mem, s.status.memory,
               (unsigned long long)s.memory.used_bytes, (unsigned long long)s.memory.total_bytes, s.memory.pressure_percent,
               temp, s.status.temperature, up, down, s.status.network);
        fflush(stdout);
    }
    return 0;
}
