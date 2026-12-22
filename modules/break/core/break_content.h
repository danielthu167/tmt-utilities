// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Break screen content: eye-rest timing, breathing rhythm and which stretch tip to show. */
#ifndef TMT_BREAK_CONTENT_H
#define TMT_BREAK_CONTENT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BREAK_EYE_REST_MS 20000u /* 20-20-20: 20 s looking about 6 m (20 ft) away */
#define BREAK_INHALE_MS 4000u    /* breathing guide: 4 s in, 6 s out = 6 breaths a minute */
#define BREAK_EXHALE_MS 6000u

/* ms left of the eye rest that opens a break; 0 once done. */
uint64_t break_eye_rest_left_ms(uint64_t elapsed_ms);
/* Tip shown by a break: the next one after each break of the day, days start on different
 * tips. 0 when count is 0. */
unsigned break_tip_index(uint32_t day, uint32_t breaks_today, unsigned count);

#ifdef __cplusplus
}
#endif

#endif
