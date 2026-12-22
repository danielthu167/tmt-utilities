// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Platform backend entry point. Implemented once per OS under platform/<os>/.
 */
#ifndef TMT_PULSE_PLATFORM_H
#define TMT_PULSE_PLATFORM_H

#include "monitor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

const MonitorBackend *pulse_platform_backend(void);

#ifdef __cplusplus
}
#endif

#endif
