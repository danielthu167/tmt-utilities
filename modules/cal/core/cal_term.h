// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* The 24 solar terms (tiet khi): the sun's apparent longitude in 15-degree steps. Index 0 is
 * Xuan phan (0 degrees, March equinox), 1 Thanh minh, ... 6 Ha chi (90), ... 12 Thu phan (180),
 * ... 18 Dong chi (270), 19 Tieu han, 20 Dai han, 21 Lap xuan, 22 Vu thuy, 23 Kinh trap.
 *
 * Days are UTC+7 civil days. A day's term is the one in effect at the end of that day, so the
 * day a term begins already reports it. Accuracy follows the sun longitude series (about 0.01
 * degree, roughly 15 minutes): when a term begins within a few minutes of local midnight the
 * result may be one day off. */
#ifndef TMT_CAL_TERM_H
#define TMT_CAL_TERM_H

#ifdef __cplusplus
extern "C" {
#endif

/* Term 0..23 in effect at the end of the civil day jdn; -1 when jdn is outside
 * 0..CAL_JDN_MAX (cal_date.h). */
int cal_solar_term(long jdn);

/* Index of the term that begins during the civil day jdn, else -1 (also for invalid jdn). */
int cal_term_start(long jdn);

#ifdef __cplusplus
}
#endif

#endif
