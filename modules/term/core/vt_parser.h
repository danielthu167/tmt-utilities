// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_VT_PARSER_H
#define TMT_VT_PARSER_H

#include <stddef.h>
#include <stdint.h>

/* DEC VT state machine (Paul Williams model). Decodes a byte stream into a
 * sequence of actions delivered to a sink callback. C99, no OS headers. */

enum { VT_MAX_PARAMS = 16, VT_MAX_OSC = 1024 };
enum { VT_PARAM_MAX = 65535 }; /* numeric params saturate here */

typedef enum {
    VT_PRINT,
    VT_EXECUTE,
    VT_CSI,
    VT_ESC,
    VT_OSC
} VtActionKind;

typedef struct VtAction {
    VtActionKind kind;
    uint32_t cp;              /* PRINT: codepoint; EXECUTE: C0 byte */
    char final, priv, inter;  /* CSI/ESC final byte, '?'/'>' private marker, intermediate */
    int nparams;
    int params[VT_MAX_PARAMS]; /* -1 = default (omitted) */
    const char *osc;          /* OSC payload, valid only during the callback */
    size_t osc_len;
} VtAction;

typedef void (*VtSink)(void *ctx, const VtAction *a);

typedef struct VtParser VtParser; /* opaque, fixed size */

VtParser *vt_parser_create(VtSink sink, void *ctx);
void      vt_parser_destroy(VtParser *p);
void      vt_parser_feed(VtParser *p, const unsigned char *buf, size_t n);

#endif
