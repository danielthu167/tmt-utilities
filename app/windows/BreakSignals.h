// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <cstdint>

namespace tmt {

// Clocks and hold signals for the break timer (Windows values; break_hold.c maps the rules).
// Awake time stops during sleep, continuous time runs through it.
uint64_t BreakAwakeMs();
uint64_t BreakContinuousMs();
// Time since the last keyboard or mouse input of this session.
uint64_t BreakIdleMs();
// Local YYYYMMDD; 0 when unknown.
uint32_t BreakToday();
// BREAK_HOLD_* bits. BREAK_HOLD_SHARING is set while Presentation Settings are on or the session
// is remotely controlled (break_hold_sharing); Windows cannot tell that another app captures
// the screen.
unsigned BreakHoldNow();

} // namespace tmt
