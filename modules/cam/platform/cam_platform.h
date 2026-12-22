// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Camera state for Cam. One implementation per OS under platform/<os>/.
 * Neutral C: no OS types. Single-threaded: every call and callback happens on
 * the UI (main) thread.
 *
 * macOS has no API to switch cameras off, so there Cam only reports use;
 * Windows can block every camera for the user through its privacy switch.
 */
#ifndef TMT_CAM_PLATFORM_H
#define TMT_CAM_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

/* Something changed (device list, a camera started/stopped, block state);
 * re-read with the getters below. */
typedef void (*CamChangeCallback)(void *ctx);

int cam_platform_supported(void);
/* Installs OS listeners. 0 on success. */
int cam_platform_start(CamChangeCallback cb, void *ctx);
void cam_platform_stop(void);
int cam_platform_has_camera(void);
/* 1 when any camera is in use by some process; 0 when not or not reported. */
int cam_platform_in_use(void);
/* 1 when this OS can block cameras (set_blocked works). */
int cam_platform_can_block(void);
int cam_platform_is_blocked(void);
/* 0 ok, -1 not supported or failed. */
int cam_platform_set_blocked(int blocked);

#ifdef __cplusplus
}
#endif

#endif
