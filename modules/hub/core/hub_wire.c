// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_wire.h"

#include "hub_ipc.h"

#include <string.h>

static const char *const k_keys[] = {
    HUB_KEY_APP,     HUB_KEY_ICON,      HUB_KEY_STATE,    HUB_KEY_DISPLAY,
    HUB_KEY_EXCLUDE, HUB_KEY_RECORDING, HUB_KEY_LANGUAGE, HUB_KEY_RELAUNCH,
};

static int key_known(const char *key, size_t len)
{
    for (size_t i = 0; i < sizeof(k_keys) / sizeof(k_keys[0]); i++) {
        if (strlen(k_keys[i]) == len && memcmp(k_keys[i], key, len) == 0)
            return 1;
    }
    return 0;
}

static int add(HubWire *wire, const char *key, size_t key_len, const char *value, size_t value_len)
{
    if (wire->count >= HUB_WIRE_MAX_PAIRS || key_len == 0 || key_len >= HUB_WIRE_KEY_SIZE ||
        value_len > HUB_WIRE_MAX_VALUE || !key_known(key, key_len))
        return -1;
    for (size_t i = 0; i < wire->count; i++) {
        if (strlen(wire->pairs[i].key) == key_len && memcmp(wire->pairs[i].key, key, key_len) == 0)
            return -1;
    }
    HubWirePair *p = &wire->pairs[wire->count];
    memcpy(p->key, key, key_len);
    p->key[key_len] = '\0';
    memcpy(p->value, value, value_len);
    p->value[value_len] = '\0';
    wire->count++;
    return 0;
}

void hub_wire_init(HubWire *wire)
{
    if (wire)
        wire->count = 0;
}

int hub_wire_set(HubWire *wire, const char *key, const char *value)
{
    if (!wire || !key || !value || strchr(value, '\n'))
        return -1;
    return add(wire, key, strlen(key), value, strlen(value));
}

const char *hub_wire_get(const HubWire *wire, const char *key)
{
    if (!wire || !key)
        return NULL;
    for (size_t i = 0; i < wire->count && i < HUB_WIRE_MAX_PAIRS; i++) {
        if (strcmp(wire->pairs[i].key, key) == 0)
            return wire->pairs[i].value;
    }
    return NULL;
}

int hub_wire_encode(const HubWire *wire, char *buf, size_t len)
{
    if (!wire || !buf || wire->count > HUB_WIRE_MAX_PAIRS)
        return -1;
    size_t used = 0;
    for (size_t i = 0; i < wire->count; i++) {
        size_t k = strlen(wire->pairs[i].key);
        size_t v = strlen(wire->pairs[i].value);
        size_t need = k + 1 + v + 1;
        if (used + need > HUB_WIRE_MAX_BYTES || used + need > len)
            return -1;
        memcpy(buf + used, wire->pairs[i].key, k);
        buf[used + k] = '=';
        memcpy(buf + used + k + 1, wire->pairs[i].value, v);
        buf[used + k + 1 + v] = '\n';
        used += need;
    }
    return (int)used;
}

int hub_wire_decode(const char *buf, size_t len, HubWire *wire)
{
    if (!wire)
        return -1;
    wire->count = 0;
    if (!buf || len > HUB_WIRE_MAX_BYTES)
        return -1;
    size_t pos = 0;
    while (pos < len) {
        size_t end = pos;
        const char *eq = NULL;
        while (end < len && buf[end] != '\n') {
            if (buf[end] == '\0')
                goto fail;
            if (!eq && buf[end] == '=')
                eq = buf + end;
            end++;
        }
        if (!eq)
            goto fail;   /* also an empty line */
        if (add(wire, buf + pos, (size_t)(eq - (buf + pos)), eq + 1, (size_t)(buf + end - (eq + 1))) != 0)
            goto fail;
        pos = end + 1;
    }
    return 0;
fail:
    wire->count = 0;
    return -1;
}
