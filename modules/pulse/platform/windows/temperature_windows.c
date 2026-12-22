// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * CPU temperature from the PDH counter
 * \Thermal Zone Information(*)\Temperature (whole Kelvin). No admin rights,
 * no driver, no WMI. The query is opened once and reused; the result buffer
 * is static, so a tick does not allocate. When the counter is missing, has
 * no instances or reads outside 1..150 C the reading is unavailable ("--°").
 */
#include "platform_windows.h"
#include "calc_windows.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

#define THERMAL_MAX_ZONES 16
#define THERMAL_NAME_CHARS 64

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static PDH_HQUERY g_query;
static PDH_HCOUNTER g_counter;
static int g_ready;

/* Items plus their instance-name strings, in one byte buffer. */
static BYTE g_buffer[THERMAL_MAX_ZONES *
                     (sizeof(PDH_FMT_COUNTERVALUE_ITEM_W) + THERMAL_NAME_CHARS * sizeof(wchar_t))];

static BOOL CALLBACK open_query(PINIT_ONCE once, PVOID param, PVOID *context)
{
    (void)once;
    (void)param;
    (void)context;
    if (PdhOpenQueryW(NULL, 0, &g_query) != ERROR_SUCCESS)
        return TRUE;
    if (PdhAddEnglishCounterW(g_query, L"\\Thermal Zone Information(*)\\Temperature", 0, &g_counter) !=
        ERROR_SUCCESS) {
        PdhCloseQuery(g_query);
        g_query = NULL;
        return TRUE;
    }
    g_ready = 1;
    return TRUE;
}

MonitorResult pulse_win_temperature_get_cpu(TemperatureStats *stats)
{
    uint32_t raw[THERMAL_MAX_ZONES];
    DWORD bytes = (DWORD)sizeof(g_buffer), items = 0, i;
    PDH_FMT_COUNTERVALUE_ITEM_W *array = (PDH_FMT_COUNTERVALUE_ITEM_W *)g_buffer;
    size_t count = 0;
    double celsius = 0.0;

    stats->temperature_celsius = 0.0;
    stats->available = 0;

    InitOnceExecuteOnce(&g_once, open_query, NULL, NULL);
    if (!g_ready)
        return MONITOR_UNAVAILABLE;

    /* The first collection only primes the counter; the call may fail until the second. */
    if (PdhCollectQueryData(g_query) != ERROR_SUCCESS)
        return MONITOR_UNAVAILABLE;
    if (PdhGetFormattedCounterArrayW(g_counter, PDH_FMT_LONG, &bytes, &items, array) != ERROR_SUCCESS)
        return MONITOR_UNAVAILABLE;   /* includes PDH_MORE_DATA */

    for (i = 0; i < items && count < THERMAL_MAX_ZONES; i++) {
        if (array[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA &&
            array[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA)
            continue;
        if (array[i].FmtValue.longValue < 0)
            continue;
        raw[count++] = (uint32_t)array[i].FmtValue.longValue;
    }

    if (pulse_win_thermal_to_celsius(raw, count, 0, &celsius) != MONITOR_OK)
        return MONITOR_UNAVAILABLE;
    stats->temperature_celsius = celsius;
    stats->available = 1;
    return MONITOR_OK;
}
