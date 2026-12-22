// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_ipc.h"

#include <stdio.h>
#include <string.h>

static const char *const k_messages[] = {
    [HUB_MSG_ANNOUNCE] = "announce",
    [HUB_MSG_REQUEST] = "request",
    [HUB_MSG_SET_ICON] = "set-icon",
    [HUB_MSG_REC_TOGGLE] = "rec-toggle",
    [HUB_MSG_REC_STOP] = "rec-stop",
    [HUB_MSG_REC_STATE] = "rec-state",
    [HUB_MSG_SET_LANGUAGE] = "set-language",
    [HUB_MSG_LANGUAGE_DEFERRED] = "language-deferred",
};

static const char *const k_languages[] = {
    [HUB_LANG_SYSTEM] = "system",
    [HUB_LANG_EN] = "en",
    [HUB_LANG_VI] = "vi",
};

static const char *const k_states[] = {
    [HUB_STATE_NONE] = "none",
    [HUB_STATE_MIC_MUTED] = "mic-muted",
    [HUB_STATE_MIC_LIVE] = "mic-live",
    [HUB_STATE_CAM_IDLE] = "cam-idle",
    [HUB_STATE_CAM_IN_USE] = "cam-in-use",
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

int hub_message_name(HubMessage msg, int beta, char *buf, size_t len)
{
    if (!buf || len == 0 || (unsigned)msg >= COUNT(k_messages))
        return -1;
    int n = snprintf(buf, len, beta ? "com.tmt.hub.%s.beta" : "com.tmt.hub.%s", k_messages[msg]);
    return (n < 0 || (size_t)n >= len) ? -1 : 0;
}

const char *hub_state_name(HubAppState state)
{
    return (unsigned)state < COUNT(k_states) ? k_states[state] : k_states[HUB_STATE_NONE];
}

HubAppState hub_state_parse(const char *name)
{
    if (!name)
        return HUB_STATE_NONE;
    for (size_t i = 0; i < COUNT(k_states); i++)
        if (strcmp(k_states[i], name) == 0)
            return (HubAppState)i;
    return HUB_STATE_NONE;
}

const char *hub_language_code(HubLanguage lang)
{
    return (unsigned)lang < COUNT(k_languages) ? k_languages[lang] : k_languages[HUB_LANG_SYSTEM];
}

int hub_language_parse(const char *code)
{
    if (!code)
        return -1;
    for (size_t i = 0; i < COUNT(k_languages); i++)
        if (strcmp(k_languages[i], code) == 0)
            return (int)i;
    return -1;
}

int hub_reset_requested(int argc, const char *const argv[])
{
    if (!argv)
        return 0;
    for (int i = 1; i < argc; i++)
        if (argv[i] && strcmp(argv[i], HUB_RESET_ARG) == 0)
            return 1;
    return 0;
}
