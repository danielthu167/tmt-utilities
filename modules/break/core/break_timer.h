// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Break reminder state machine: counts real active time, turns it into tiered nudges and
 * counts breaks. Pure C99, no OS calls: the app layer feeds clocks, idle time and hold bits.
 *
 * Clocks: `awake` stops while the Mac sleeps, `continuous` runs through sleep (both in ms, any
 * origin, monotonic). Sleep between two ticks = Δcontinuous − Δawake.
 *
 * Rules applied by break_timer_tick:
 * R1  dt = Δawake (0 when it goes backwards); slept = Δcontinuous − dt (0 when negative). The
 *     first tick only records both clocks and the day.
 * R2  Order: sleep (R6) → day (R7) → awake time by phase (R3–R5, R8–R11) → tier; BREAK_EV_TIER
 *     when the tier changed, BREAK_EV_PHASE when the phase at the end differs from the start.
 * R3  WORKING/DUE/SNOOZED with idle < idle_ms or hold != 0: streak and worked grow by dt; the
 *     idle credit (active time counted since the last input) is 0 while held, grows by dt when
 *     idle >= dt, else equals idle.
 * R4  WORKING/DUE/SNOOZED with idle >= idle_ms and no hold: a natural break. The idle credit is
 *     taken back from worked; the break is counted when streak − credit >= 1 min; phase AWAY,
 *     streak/credit/due/grace/snooze reset.
 * R5  AWAY: the first tick with idle < idle_ms returns to WORKING with a zero streak (that tick
 *     counts nothing). Nothing counts while away.
 * R6  Sleep: ON_BREAK → the sleep also runs the break countdown; AWAY → nothing; otherwise
 *     credit + slept >= idle_ms is a natural break (R4), a shorter sleep counts as neither.
 * R7  A new day (day != 0) resets worked and breaks (BREAK_EV_DAY); the streak is kept.
 * R8  WORKING with streak >= work_ms → DUE, tier TINT; R9 starts on the next tick.
 * R9  DUE: a hold freezes the due clock (tier TINT); when it ends, a grace of 1 min (TINT) and the
 *     due clock is capped at the banner delay, so the next nudge is the banner, never straight
 *     the overlay. Otherwise the due clock runs: BANNER from 2 min, OVERLAY from 5 min.
 * R10 SNOOZED: the snooze runs down; at 0 → DUE at the banner step (TINT while held).
 * R11 ON_BREAK: the countdown runs; at 0 the break is counted and the phase is WORKING. Idle and
 *     holds are ignored; nothing counts as work.
 * R12 break_timer_needs_hold: DUE or SNOOZED, or WORKING with idle >= idle_ms. The app reads the
 *     (costlier) hold signals only then and passes 0 otherwise.
 */
#ifndef TMT_BREAK_TIMER_H
#define TMT_BREAK_TIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BREAK_MINUTE_MS 60000u
#define BREAK_BANNER_AFTER_MS (2u * BREAK_MINUTE_MS)  /* due -> soft banner */
#define BREAK_OVERLAY_AFTER_MS (5u * BREAK_MINUTE_MS) /* due -> dimmed overlay */
#define BREAK_SNOOZE_MS (5u * BREAK_MINUTE_MS)
#define BREAK_GRACE_MS BREAK_MINUTE_MS                /* quiet time after a hold ends */
#define BREAK_MIN_COUNTED_MS BREAK_MINUTE_MS          /* shorter breaks / work stretches don't count */

typedef enum BreakPhase {
    BREAK_WORKING = 0,
    BREAK_DUE,
    BREAK_SNOOZED,
    BREAK_ON_BREAK,
    BREAK_AWAY
} BreakPhase;

typedef enum BreakTier {
    BREAK_TIER_NONE = 0,
    BREAK_TIER_TINT,
    BREAK_TIER_BANNER,
    BREAK_TIER_OVERLAY
} BreakTier;

#define BREAK_HOLD_MEETING 1u    /* a camera or microphone is in use */
#define BREAK_HOLD_SHARING 2u    /* the screen is shared or recorded */
#define BREAK_HOLD_FULLSCREEN 4u /* the frontmost app is fullscreen */

#define BREAK_EV_PHASE 1u /* phase at the end differs from the start */
#define BREAK_EV_TIER 2u
#define BREAK_EV_BREAK 4u /* a break was counted */
#define BREAK_EV_DAY 8u   /* today's totals were reset */

typedef struct BreakConfig {
    uint32_t work_ms, break_ms, idle_ms;
} BreakConfig;

typedef struct BreakTimer {
    BreakConfig cfg;
    BreakPhase phase;
    BreakTier tier;
    unsigned hold;           /* bits of the last tick that needed them, else 0 */
    int started, held;
    uint64_t last_awake_ms, last_continuous_ms;
    uint64_t streak_ms;      /* active time since the last break */
    uint64_t idle_credit_ms; /* active time counted since the last input */
    uint64_t due_ms, grace_ms, snooze_ms;
    uint64_t break_left_ms, break_len_ms;
    uint32_t day;            /* YYYYMMDD of worked/breaks */
    uint64_t worked_ms;      /* today */
    uint32_t breaks;         /* today */
} BreakTimer;

/* 50 min work, 5 min break, 5 min idle. */
void break_config_default(BreakConfig *c);
/* Clamps the config (work 1–180, break 1–30, idle 1–60 min); WORKING, nothing counted. */
void break_timer_init(BreakTimer *t, const BreakConfig *c);
/* Clamps and applies a new config; WORKING with streak >= work becomes DUE, DUE with streak <
 * work goes back to WORKING; a running break keeps its length. Returns BREAK_EV_* bits. */
unsigned break_timer_set_config(BreakTimer *t, const BreakConfig *c);
/* R12: 1 when the next tick needs the hold bits. */
int break_timer_needs_hold(const BreakTimer *t, uint64_t idle_ms);
/* Advances the timer; day is the local YYYYMMDD (0 = unknown). Returns BREAK_EV_* bits. */
unsigned break_timer_tick(BreakTimer *t, uint64_t awake_ms, uint64_t continuous_ms,
                          uint64_t idle_ms, unsigned hold, uint32_t day);

/* Actions; each returns BREAK_EV_* bits, 0 when not applicable. */
/* Any phase but ON_BREAK: starts a break of cfg.break_ms; the streak is reset to 0. */
unsigned break_timer_start_break(BreakTimer *t);
/* DUE: quiet for BREAK_SNOOZE_MS while the streak keeps counting; then the banner. */
unsigned break_timer_snooze(BreakTimer *t);
/* DUE/SNOOZED: WORKING with a zero streak, no break counted. */
unsigned break_timer_skip(BreakTimer *t);
/* ON_BREAK: ends it early; counted when it lasted >= min(1 min, its length). */
unsigned break_timer_end_break(BreakTimer *t);

/* WORKING: time until due (0 when due); SNOOZED: snooze left; else 0. */
uint64_t break_timer_until_due_ms(const BreakTimer *t);

#ifdef __cplusplus
}
#endif

#endif
