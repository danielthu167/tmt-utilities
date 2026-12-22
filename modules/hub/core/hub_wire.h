// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef HUB_WIRE_H
#define HUB_WIRE_H

/* Byte encoding of a Hub message payload for transports that carry raw bytes (the Windows
 * WM_COPYDATA link). A payload is a list of "key=value\n" lines in UTF-8. Keys are the
 * HUB_KEY_* names only. Length-based: the decoder never needs a trailing NUL and never calls
 * strlen on the input. Platform-neutral, no allocation. */

#include <stddef.h>

#define HUB_WIRE_MAX_PAIRS 8      /* one slot per HUB_KEY_*, keys may not repeat */
#define HUB_WIRE_MAX_VALUE 256    /* bytes per value, without the NUL */
#define HUB_WIRE_MAX_BYTES 1024   /* whole encoded message */
#define HUB_WIRE_KEY_SIZE 16      /* longest HUB_KEY_* plus NUL */

typedef struct HubWirePair {
    char key[HUB_WIRE_KEY_SIZE];
    char value[HUB_WIRE_MAX_VALUE + 1];
} HubWirePair;

typedef struct HubWire {
    HubWirePair pairs[HUB_WIRE_MAX_PAIRS];
    size_t count;
} HubWire;

/* Empties the message. NULL-safe. */
void hub_wire_init(HubWire *wire);

/* Appends key=value. Returns 0, or -1 when wire/key/value is NULL, the key is not a HUB_KEY_*
 * or is already present, the value is longer than HUB_WIRE_MAX_VALUE or holds '\n', or the
 * message is full. */
int hub_wire_set(HubWire *wire, const char *key, const char *value);

/* Value of key, or NULL when absent (or wire/key is NULL). */
const char *hub_wire_get(const HubWire *wire, const char *key);

/* Writes the lines into buf (no NUL added). Returns the byte count, or -1 when an argument is
 * NULL, the result exceeds HUB_WIRE_MAX_BYTES, or it does not fit in len bytes. */
int hub_wire_encode(const HubWire *wire, char *buf, size_t len);

/* Parses len bytes of buf into wire. A missing final '\n' is accepted. Returns 0, or -1 (wire
 * is then empty) on: NULL arguments, len over HUB_WIRE_MAX_BYTES, a NUL byte, an empty line,
 * a line without '=', an unknown or empty or repeated key, a value over HUB_WIRE_MAX_VALUE, or
 * more than HUB_WIRE_MAX_PAIRS lines. An empty message (len 0) decodes to no pairs. */
int hub_wire_decode(const char *buf, size_t len, HubWire *wire);

#endif
