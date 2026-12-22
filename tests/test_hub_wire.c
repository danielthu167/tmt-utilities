// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_wire.h"
#include "test_util.h"

#include "hub_ipc.h"

#include <stdlib.h>

int main(void)
{
    HubWire w;
    char buf[HUB_WIRE_MAX_BYTES + 8];

    /* Round trip, no NUL in the encoded bytes. */
    hub_wire_init(&w);
    CHECK(hub_wire_set(&w, HUB_KEY_APP, "pulse") == 0);
    CHECK(hub_wire_set(&w, HUB_KEY_ICON, "1") == 0);
    CHECK(hub_wire_set(&w, HUB_KEY_STATE, "none") == 0);
    memset(buf, 'x', sizeof(buf));
    int n = hub_wire_encode(&w, buf, sizeof(buf));
    CHECK(n == (int)strlen("app=pulse\nicon=1\nstate=none\n"));
    CHECK(memcmp(buf, "app=pulse\nicon=1\nstate=none\n", (size_t)n) == 0);
    HubWire r;
    CHECK(hub_wire_decode(buf, (size_t)n, &r) == 0);
    CHECK(r.count == 3);
    CHECK_STR(hub_wire_get(&r, HUB_KEY_APP), "pulse");
    CHECK_STR(hub_wire_get(&r, HUB_KEY_ICON), "1");
    CHECK(hub_wire_get(&r, HUB_KEY_DISPLAY) == NULL);

    /* Length-based: the byte after len is never read; no final newline is fine. */
    char *exact = malloc(8);
    memcpy(exact, "app=mic", 7);
    CHECK(hub_wire_decode(exact, 7, &r) == 0);
    CHECK_STR(hub_wire_get(&r, HUB_KEY_APP), "mic");
    free(exact);
    CHECK(hub_wire_decode("", 0, &r) == 0 && r.count == 0);
    CHECK(hub_wire_decode("app=\n", 5, &r) == 0);   /* empty value */
    CHECK_STR(hub_wire_get(&r, HUB_KEY_APP), "");

    /* Every HUB_KEY_* is accepted. */
    const char *keys[] = {HUB_KEY_APP, HUB_KEY_ICON, HUB_KEY_STATE, HUB_KEY_DISPLAY,
                          HUB_KEY_EXCLUDE, HUB_KEY_RECORDING, HUB_KEY_LANGUAGE, HUB_KEY_RELAUNCH};
    hub_wire_init(&w);
    for (size_t i = 0; i < 8; i++)
        CHECK(hub_wire_set(&w, keys[i], "1") == 0);
    CHECK(hub_wire_set(&w, "app", "2") == -1);   /* repeated */
    n = hub_wire_encode(&w, buf, sizeof(buf));
    CHECK(n > 0 && hub_wire_decode(buf, (size_t)n, &r) == 0 && r.count == 8);

    /* Rejections on decode. */
    CHECK(hub_wire_decode("app\n", 4, &r) == -1 && r.count == 0);       /* no '=' */
    CHECK(hub_wire_decode("\n", 1, &r) == -1);                          /* empty line */
    CHECK(hub_wire_decode("bogus=1\n", 8, &r) == -1);                   /* unknown key */
    CHECK(hub_wire_decode("=1\n", 3, &r) == -1);                        /* empty key */
    CHECK(hub_wire_decode("app=a\napp=b\n", 12, &r) == -1);             /* duplicate */
    CHECK(hub_wire_decode("app=a\0b\n", 8, &r) == -1);                  /* NUL inside */
    CHECK(hub_wire_decode("app=a\nicon=1\nstate=x\n", 3, &r) == -1);    /* cut: "app" no '=' */
    CHECK(hub_wire_decode(NULL, 4, &r) == -1);
    CHECK(hub_wire_decode("app=a\n", 6, NULL) == -1);

    /* Value size: 256 fits, 257 does not. */
    char big[HUB_WIRE_MAX_VALUE + 2];
    memset(big, 'v', sizeof(big));
    big[HUB_WIRE_MAX_VALUE] = '\0';
    hub_wire_init(&w);
    CHECK(hub_wire_set(&w, HUB_KEY_APP, big) == 0);
    big[HUB_WIRE_MAX_VALUE] = 'v';
    big[HUB_WIRE_MAX_VALUE + 1] = '\0';
    CHECK(hub_wire_set(&w, HUB_KEY_STATE, big) == -1);
    char line[4 + HUB_WIRE_MAX_VALUE + 2];
    memcpy(line, "app=", 4);
    memset(line + 4, 'v', HUB_WIRE_MAX_VALUE + 1);
    line[4 + HUB_WIRE_MAX_VALUE + 1] = '\n';
    CHECK(hub_wire_decode(line, sizeof(line), &r) == -1);
    CHECK(hub_wire_decode(line, sizeof(line) - 1 - 1, &r) == 0);   /* 256 value bytes */

    /* Embedded newline in a value. */
    hub_wire_init(&w);
    CHECK(hub_wire_set(&w, HUB_KEY_APP, "a\nb") == -1);
    CHECK(w.count == 0);

    /* Whole message cap on decode: 1025 bytes are over, even of valid-looking lines. */
    char over[HUB_WIRE_MAX_BYTES + 1];
    memset(over, 'v', sizeof(over));
    memcpy(over, "app=", 4);
    CHECK(hub_wire_decode(over, HUB_WIRE_MAX_BYTES + 1, &r) == -1);

    /* Encode buffer fit: exact works, one byte short fails. */
    hub_wire_init(&w);
    CHECK(hub_wire_set(&w, HUB_KEY_APP, "mic") == 0);
    CHECK(hub_wire_encode(&w, buf, 8) == 8);
    CHECK(hub_wire_encode(&w, buf, 7) == -1);
    CHECK(hub_wire_encode(&w, buf, 0) == -1);

    /* Encode total cap: 8 values of 256 bytes exceed 1024 bytes. */
    hub_wire_init(&w);
    memset(big, 'v', HUB_WIRE_MAX_VALUE);
    big[HUB_WIRE_MAX_VALUE] = '\0';
    for (size_t i = 0; i < 8; i++)
        CHECK(hub_wire_set(&w, keys[i], big) == 0);
    CHECK(hub_wire_encode(&w, buf, sizeof(buf)) == -1);

    /* NULL-safe call set. */
    hub_wire_init(NULL);
    CHECK(hub_wire_set(NULL, "app", "x") == -1);
    CHECK(hub_wire_set(&w, NULL, "x") == -1);
    CHECK(hub_wire_set(&w, "app", NULL) == -1);
    CHECK(hub_wire_get(NULL, "app") == NULL);
    CHECK(hub_wire_get(&w, NULL) == NULL);
    CHECK(hub_wire_encode(NULL, buf, 8) == -1);
    CHECK(hub_wire_encode(&w, NULL, 8) == -1);

    return g_test_failures ? 1 : 0;
}
