// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef HUB_IPC_H
#define HUB_IPC_H

/* Local messages between the Hub (TMT Utilities) and the module apps, and between module apps
 * that used to share a process. Platform-neutral names and payload keys; the macOS layer carries
 * them as distributed notifications. Any local process can post these: Hub messages can only
 * flip an icon or a status dot, and Rec accepts REC_TOGGLE only while Wave is the frontmost
 * app (a recording is always visible in the menu bar and saved locally). */

#include <stddef.h>

typedef enum HubMessage {
    HUB_MSG_ANNOUNCE, /* app -> Hub: {app, icon, state} */
    HUB_MSG_REQUEST,  /* Hub -> apps: announce yourselves */
    HUB_MSG_SET_ICON, /* Hub -> one app: {app, icon} */
    HUB_MSG_REC_TOGGLE, /* Wave -> Rec: {display, exclude} start/stop a quick recording */
    HUB_MSG_REC_STOP,   /* Wave -> Rec: stop the quick recording (fullscreen closed) */
    HUB_MSG_REC_STATE,  /* Rec -> apps: {recording} */
    HUB_MSG_SET_LANGUAGE, /* Hub -> apps: {language, relaunch} */
    HUB_MSG_LANGUAGE_DEFERRED, /* app -> Hub: {app} busy, the language applies on next launch */
} HubMessage;

/* UI language an app runs in; SYSTEM follows the OS. */
typedef enum HubLanguage {
    HUB_LANG_SYSTEM,
    HUB_LANG_EN,
    HUB_LANG_VI,
} HubLanguage;

typedef enum HubAppState {
    HUB_STATE_NONE,
    HUB_STATE_MIC_MUTED,
    HUB_STATE_MIC_LIVE,
    HUB_STATE_CAM_IDLE,
    HUB_STATE_CAM_IN_USE,
} HubAppState;

#define HUB_KEY_APP "app"     /* string: module id, e.g. "mic" */
#define HUB_KEY_ICON "icon"   /* bool: the app's own menu bar icon is shown */
#define HUB_KEY_STATE "state" /* string: hub_state_name() */
#define HUB_KEY_DISPLAY "display"     /* number: display id to record */
#define HUB_KEY_EXCLUDE "exclude"     /* array of numbers: window ids left out of the recording */
#define HUB_KEY_RECORDING "recording" /* bool: a quick recording is running */
#define HUB_EXCLUDE_MAX 16            /* receivers ignore ids past this count */
#define HUB_KEY_LANGUAGE "language"   /* string: hub_language_code() */
#define HUB_KEY_RELAUNCH "relaunch"   /* bool: restart now to apply the language */

/* Reset to Defaults: the Hub launches each app with this argument; the app forgets its settings
 * and Launch at Login, writes HUB_RESET_DONE_KEY (bool) to its own settings, and exits. */
#define HUB_RESET_ARG "--tmt-reset"
#define HUB_RESET_DONE_KEY "reset.done"

/* "com.tmt.hub.announce" | ".request" | ".set-icon" | ".rec-toggle" | ".rec-stop" |
 * ".rec-state" | ".set-language" | ".language-deferred", plus ".beta" on the beta channel.
 * Returns 0, or -1 when msg is unknown or buf is NULL / too small. */
int hub_message_name(HubMessage msg, int beta, char *buf, size_t len);

/* "none", "mic-muted", "mic-live", "cam-idle", "cam-in-use"; unknown -> "none". */
const char *hub_state_name(HubAppState state);

/* Inverse of hub_state_name; NULL or unknown -> HUB_STATE_NONE. */
HubAppState hub_state_parse(const char *name);

/* "system", "en", "vi"; unknown -> "system". */
const char *hub_language_code(HubLanguage lang);

/* Inverse of hub_language_code; NULL or unknown -> -1 (receivers ignore the message). */
int hub_language_parse(const char *code);

/* 1 when argv[1..argc-1] holds HUB_RESET_ARG; 0 otherwise (NULL argv or entries, argc < 2). */
int hub_reset_requested(int argc, const char *const argv[]);

#endif
