// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Per-process data source for the current OS. Wraps proc_table's
 * PulseProcSource: the platform layer supplies raw counters (pid, cpu
 * time, resident bytes), while proc_table (core, no OS headers) does the
 * delta tracking and top-N ranking.
 */
#ifndef TMT_PULSE_PROCS_H
#define TMT_PULSE_PROCS_H

#include "proc_table.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Static, never NULL; valid for the lifetime of the process. */
const PulseProcSource *pulse_procs_source(void);

#ifdef __cplusplus
}
#endif

#endif
