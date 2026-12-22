// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * System audio capture for Wave. One implementation per OS under
 * platform/<os>/. Neutral C: no OS types. All calls on the UI (main) thread;
 * the OS audio thread only feeds an internal ring that wave_capture_read drains.
 */
#ifndef TMT_WAVE_CAPTURE_H
#define TMT_WAVE_CAPTURE_H

#include <stddef.h>
#include <stdint.h>

#include "wave_bins.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WAVE_CAPTURE_UNSUPPORTED = 0,
    WAVE_CAPTURE_STOPPED,
    WAVE_CAPTURE_RUNNING,
    WAVE_CAPTURE_FAILED
} WaveCaptureState;

int wave_capture_supported(void);
/* Asynchronous: 0 when queued (state later RUNNING or FAILED), -1 unsupported.
 * Never blocks the caller, even while macOS shows the permission prompt. */
int wave_capture_start(void);
/* Idempotent, asynchronous: queues the release of every OS object (the
 * recording indicator then goes away); state becomes STOPPED shortly after.
 * At quit the process may exit first — the HAL frees private taps/devices then. */
void wave_capture_stop(void);
/* Asynchronous full reset while capture is wanted: tears every OS object down,
 * discards queued data and builds again (state STOPPED until done). No-op when
 * capture is not wanted. Used after sleep/wake or when the watchdog fires. */
void wave_capture_restart(void);
/* Audio callbacks so far. It advances even during silence, so a value that
 * stops moving while RUNNING means the OS stopped delivering. */
uint64_t wave_capture_io_count(void);
WaveCaptureState wave_capture_state(void);
/* Bins produced since the last read, oldest first. */
size_t wave_capture_read(WaveBin *out, size_t cap);
/* 1 when some other process is playing audio. Used to tell "nothing is
 * playing" from "capture delivers silence" (permission denied). */
int wave_capture_output_running(void);
/* Raw mono samples produced since the last read, oldest first (for the spectrum visualizer).
 * Independent of wave_capture_read: draining one does not affect the other. */
size_t wave_capture_read_samples(float *out, size_t cap);
/* Nominal sample rate (Hz) of the current capture device, or 0 if unknown/unsupported. */
double wave_capture_sample_rate(void);
/* UTF-8 name of the current default output device into buf (NUL-terminated, truncated to cap).
 * 0 on success, -1 when unknown/unsupported (buf then holds ""). Makes a HAL call: cache it. */
int wave_capture_output_name(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
