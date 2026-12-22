// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Quick recording: another TMT app (Wave's fullscreen view) asks Rec to record the screen it
 * is on, with no panel and no countdown. These are the rules for such a request; the app layer
 * supplies the facts (who is in front, which display) and does the recording. No OS types.
 */
#ifndef TMT_REC_QUICK_H
#define TMT_REC_QUICK_H

#include <stddef.h>
#include <stdint.h>

#include "rec_session.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { REC_QUICK_IGNORE = 0, REC_QUICK_START, REC_QUICK_STOP } RecQuickAction;

/* A "toggle" request. requester_frontmost: the requesting app owns the frontmost window.
 * display_ok: the request is well formed and names the display that window is on.
 * Without both the request is ignored. Otherwise: idle starts a quick recording; a running
 * quick recording stops; a recording started from Rec itself, a countdown and a recording that
 * is being finished are left alone. */
RecQuickAction rec_quick_toggle(RecState state, int quick_run, int requester_frontmost, int display_ok);

/* A "stop" request (the requester's view closed): stops only a running quick recording. */
RecQuickAction rec_quick_stop(RecState state, int quick_run);

/* Parses one unsigned decimal number (digits only, no sign or spaces). Returns 0, or -1 when
 * text or out is NULL, text is empty, holds another character, or overflows 64 bits. */
int rec_quick_parse_id(const char *text, uint64_t *out);

/* Parses "12,34,56" (an empty string is an empty list) into out[0..max-1]. Returns how many
 * were stored; well-formed ids past max are ignored. -1 when text is NULL, out is NULL with
 * max > 0, or an entry is not a number as rec_quick_parse_id defines it. */
int rec_quick_parse_ids(const char *text, uint64_t *out, size_t max);

#ifdef __cplusplus
}
#endif
#endif
