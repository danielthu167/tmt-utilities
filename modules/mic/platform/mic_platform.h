// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * System-wide microphone mute for Mic. One implementation per OS under
 * platform/<os>/. Neutral C: no OS types. Single-threaded: every call and
 * callback happens on the UI (main) thread.
 */
#ifndef TMT_MIC_PLATFORM_H
#define TMT_MIC_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

/* Something changed (device list, default input, mute or volume set by
 * another app); re-read with mic_platform_is_muted(). */
typedef void (*MicChangeCallback)(void *ctx);

int mic_platform_supported(void);
/* Installs OS listeners. 0 on success. */
int mic_platform_start(MicChangeCallback cb, void *ctx);
void mic_platform_stop(void);
/* 1 when every controllable input device is muted; 0 otherwise or when none. */
int mic_platform_is_muted(void);
/* 1 when at least one controllable input device is muted. */
int mic_platform_any_muted(void);
int mic_platform_has_input(void);
/* Applies to every input device: the mute property when settable, else
 * volume 0 (the previous volume is restored on unmute). The requested state
 * is remembered: devices plugged in later and volume raised by another app
 * (AGC) are brought back to it. 0 ok, -1 no controllable device, -2 partial. */
int mic_platform_set_muted(int muted);

#ifdef __cplusplus
}
#endif

#endif
