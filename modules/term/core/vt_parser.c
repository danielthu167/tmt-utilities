// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "vt_parser.h"
#include "vt_utf8.h"

#include <stdlib.h>

typedef enum {
    ST_GROUND,
    ST_ESCAPE,
    ST_ESCAPE_INTERMEDIATE,
    ST_CSI_ENTRY,
    ST_CSI_PARAM,
    ST_CSI_INTERMEDIATE,
    ST_CSI_IGNORE,
    ST_OSC_STRING,
    ST_DCS_PASSTHROUGH
} VtState;

struct VtParser {
    VtSink sink;
    void *ctx;
    VtUtf8 utf8;

    VtState state;
    int osc_esc_pending;  /* saw ESC while in OSC_STRING, waiting for '\' */
    int dcs_esc_pending;  /* saw ESC while in DCS_PASSTHROUGH, waiting for '\' */

    char priv;
    char inter;

    int params[VT_MAX_PARAMS];
    int nparams;
    int cur_value;
    int cur_has_digit;

    char osc_buf[VT_MAX_OSC];
    size_t osc_len;
};

static int is_c0(unsigned char b)
{
    return b <= 0x1F && b != 0x1B && b != 0x18 && b != 0x1A;
}

static void emit(VtParser *p, const VtAction *a)
{
    p->sink(p->ctx, a);
}

static void emit_execute(VtParser *p, unsigned char b)
{
    VtAction a;
    a.kind = VT_EXECUTE;
    a.cp = b;
    a.final = 0;
    a.priv = 0;
    a.inter = 0;
    a.nparams = 0;
    a.osc = NULL;
    a.osc_len = 0;
    emit(p, &a);
}

static void emit_print(VtParser *p, uint32_t cp)
{
    VtAction a;
    a.kind = VT_PRINT;
    a.cp = cp;
    a.final = 0;
    a.priv = 0;
    a.inter = 0;
    a.nparams = 0;
    a.osc = NULL;
    a.osc_len = 0;
    emit(p, &a);
}

static void csi_reset(VtParser *p)
{
    p->priv = 0;
    p->inter = 0;
    p->nparams = 0;
    p->cur_value = -1;
    p->cur_has_digit = 0;
}

static void csi_push_param(VtParser *p)
{
    if (p->nparams < VT_MAX_PARAMS) {
        p->params[p->nparams++] = p->cur_has_digit ? p->cur_value : -1;
    }
    p->cur_value = -1;
    p->cur_has_digit = 0;
}

static void emit_csi(VtParser *p, unsigned char final)
{
    VtAction a;
    csi_push_param(p);
    a.kind = VT_CSI;
    a.cp = 0;
    a.final = (char)final;
    a.priv = p->priv;
    a.inter = p->inter;
    a.nparams = p->nparams;
    for (int i = 0; i < p->nparams; i++) {
        a.params[i] = p->params[i];
    }
    a.osc = NULL;
    a.osc_len = 0;
    emit(p, &a);
}

static void emit_esc(VtParser *p, unsigned char final)
{
    VtAction a;
    a.kind = VT_ESC;
    a.cp = 0;
    a.final = (char)final;
    a.priv = 0;
    a.inter = p->inter;
    a.nparams = 0;
    a.osc = NULL;
    a.osc_len = 0;
    emit(p, &a);
}

static void emit_osc(VtParser *p)
{
    VtAction a;
    a.kind = VT_OSC;
    a.cp = 0;
    a.final = 0;
    a.priv = 0;
    a.inter = 0;
    a.nparams = 0;
    a.osc = p->osc_buf;
    a.osc_len = p->osc_len;
    emit(p, &a);
}

static void to_ground(VtParser *p)
{
    p->state = ST_GROUND;
    vt_utf8_reset(&p->utf8);
}

static int is_final_byte(unsigned char b)
{
    return b >= 0x40 && b <= 0x7E;
}

static int is_intermediate_byte(unsigned char b)
{
    return b >= 0x20 && b <= 0x2F;
}

static void feed_byte(VtParser *p, unsigned char b);

static void handle_escape_entry(VtParser *p, unsigned char b)
{
    /* Called on ESC from any state: reset and enter ST_ESCAPE. */
    p->state = ST_ESCAPE;
    p->inter = 0;
    (void)b;
}

static void feed_byte(VtParser *p, unsigned char b)
{
    /* CAN/SUB abort the current sequence and return to ground; in ground
     * itself they are simply ignored (no action, no UTF-8 decode). */
    if (b == 0x18 || b == 0x1A) {
        to_ground(p);
        return;
    }

    /* ESC is an anywhere-transition: it clears whatever sequence is in
     * progress and enters the escape state, from any state. The exceptions
     * are osc_string and dcs_passthrough, which keep their own ESC handling
     * because they must see ESC to detect the string terminator (ST). */
    if (b == 0x1B && p->state != ST_OSC_STRING && p->state != ST_DCS_PASSTHROUGH) {
        handle_escape_entry(p, b);
        return;
    }

    switch (p->state) {
    case ST_GROUND: {
        /* ESC, CAN and SUB are handled by the anywhere-transitions above. */
        if (is_c0(b)) {
            emit_execute(p, b);
            return;
        }
        if (b == 0x7F) {
            return; /* DEL ignored */
        }
        uint32_t cp[2];
        int n = vt_utf8_feed(&p->utf8, b, cp);
        for (int i = 0; i < n; i++) {
            emit_print(p, cp[i]);
        }
        return;
    }

    case ST_ESCAPE:
    case ST_ESCAPE_INTERMEDIATE:
        if (is_c0(b)) {
            emit_execute(p, b);
            return;
        }
        if (is_intermediate_byte(b)) {
            p->inter = (char)b;
            p->state = ST_ESCAPE_INTERMEDIATE;
            return;
        }
        if (b == '[') {
            csi_reset(p);
            p->state = ST_CSI_ENTRY;
            return;
        }
        if (b == ']') {
            p->osc_len = 0;
            p->osc_esc_pending = 0;
            p->state = ST_OSC_STRING;
            return;
        }
        if (b == 'P' || b == 'X' || b == '^' || b == '_') {
            p->dcs_esc_pending = 0;
            p->state = ST_DCS_PASSTHROUGH;
            return;
        }
        if (b >= 0x30 && b <= 0x7E) {
            emit_esc(p, b);
            to_ground(p);
            return;
        }
        /* Unrecognized byte: abandon the sequence. */
        to_ground(p);
        return;

    case ST_CSI_ENTRY:
    case ST_CSI_PARAM:
        if (is_c0(b)) {
            emit_execute(p, b);
            return;
        }
        if (b >= '0' && b <= '9') {
            p->cur_has_digit = 1;
            if (p->cur_value < 0) {
                p->cur_value = 0;
            }
            /* Saturate so huge counts cannot overflow int. */
            p->cur_value = p->cur_value * 10 + (b - '0');
            if (p->cur_value > VT_PARAM_MAX) {
                p->cur_value = VT_PARAM_MAX;
            }
            p->state = ST_CSI_PARAM;
            return;
        }
        if (b == ';') {
            csi_push_param(p);
            p->state = ST_CSI_PARAM;
            return;
        }
        if (b == ':') {
            /* Sub-parameters not supported: ignore. */
            p->state = ST_CSI_PARAM;
            return;
        }
        /* DEC only allows the private marker as the first byte after '['. */
        if (p->state == ST_CSI_ENTRY && b >= 0x3C && b <= 0x3F) {
            p->priv = (char)b;
            p->state = ST_CSI_PARAM;
            return;
        }
        if (is_intermediate_byte(b)) {
            p->inter = (char)b;
            p->state = ST_CSI_INTERMEDIATE;
            return;
        }
        if (is_final_byte(b)) {
            emit_csi(p, b);
            to_ground(p);
            return;
        }
        p->state = ST_CSI_IGNORE;
        return;

    case ST_CSI_INTERMEDIATE:
        if (is_c0(b)) {
            emit_execute(p, b);
            return;
        }
        if (is_intermediate_byte(b)) {
            p->inter = (char)b;
            return;
        }
        if (is_final_byte(b)) {
            emit_csi(p, b);
            to_ground(p);
            return;
        }
        p->state = ST_CSI_IGNORE;
        return;

    case ST_CSI_IGNORE:
        if (is_c0(b)) {
            emit_execute(p, b);
            return;
        }
        if (is_final_byte(b)) {
            to_ground(p);
            return;
        }
        return;

    case ST_OSC_STRING:
        if (p->osc_esc_pending) {
            p->osc_esc_pending = 0;
            if (b == '\\') {
                emit_osc(p);
                to_ground(p);
                return;
            }
            /* Not a valid ST: abandon OSC and reprocess as a new escape. */
            to_ground(p);
            feed_byte(p, b);
            return;
        }
        if (b == 0x07) {
            emit_osc(p);
            to_ground(p);
            return;
        }
        if (b == 0x1B) {
            p->osc_esc_pending = 1;
            return;
        }
        if (p->osc_len < VT_MAX_OSC) {
            p->osc_buf[p->osc_len++] = (char)b;
        }
        return;

    case ST_DCS_PASSTHROUGH:
        /* DCS data is passthrough: C0 bytes (including BEL) are swallowed here,
         * not emitted as VT_EXECUTE, since the whole string is opaque payload. */
        if (p->dcs_esc_pending) {
            p->dcs_esc_pending = 0;
            if (b == '\\') {
                to_ground(p);
                return;
            }
            to_ground(p);
            feed_byte(p, b);
            return;
        }
        if (b == 0x1B) {
            p->dcs_esc_pending = 1;
            return;
        }
        return;
    }
}

VtParser *vt_parser_create(VtSink sink, void *ctx)
{
    /* Single fixed-size allocation; vt_parser_feed never allocates. */
    VtParser *p = (VtParser *)malloc(sizeof(*p));
    if (p == NULL) {
        return NULL;
    }
    p->sink = sink;
    p->ctx = ctx;
    vt_utf8_reset(&p->utf8);
    p->state = ST_GROUND;
    p->osc_esc_pending = 0;
    p->dcs_esc_pending = 0;
    csi_reset(p);
    p->osc_len = 0;
    return p;
}

void vt_parser_destroy(VtParser *p)
{
    free(p);
}

void vt_parser_feed(VtParser *p, const unsigned char *buf, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        feed_byte(p, buf[i]);
    }
}
