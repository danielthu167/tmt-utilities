// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_config.h"
#include <stdio.h>

static const unsigned long k_presets[TERM_BAUD_PRESET_COUNT] = {
    300, 1200, 2400, 4800, 9600, 19200, 38400, 57600,
    115200, 230400, 460800, 921600
};

unsigned long term_baud_preset(size_t i)
{
    if (i >= TERM_BAUD_PRESET_COUNT) {
        return 0;
    }
    return k_presets[i];
}

void term_config_default(TermSerialConfig *c)
{
    c->baud = 115200;
    c->data_bits = 8;
    c->parity = TERM_PARITY_NONE;
    c->stop_bits = 1;
    c->flow = TERM_FLOW_NONE;
}

int term_config_valid(const TermSerialConfig *c)
{
    if (c->baud < 50 || c->baud > 4000000) {
        return 0;
    }
    if (c->data_bits < 5 || c->data_bits > 8) {
        return 0;
    }
    if (c->stop_bits != 1 && c->stop_bits != 2) {
        return 0;
    }
    if (c->parity != TERM_PARITY_NONE && c->parity != TERM_PARITY_ODD && c->parity != TERM_PARITY_EVEN) {
        return 0;
    }
    if (c->flow != TERM_FLOW_NONE && c->flow != TERM_FLOW_RTSCTS && c->flow != TERM_FLOW_XONXOFF) {
        return 0;
    }
    return 1;
}

int term_baud_is_standard(unsigned long baud)
{
    /* POSIX Bxxx set up to 230400. */
    static const unsigned long standard[] = {
        50, 75, 110, 134, 150, 200, 300, 600, 1200, 1800, 2400, 4800,
        9600, 19200, 38400, 57600, 115200, 230400
    };
    size_t i;
    for (i = 0; i < sizeof(standard) / sizeof(standard[0]); i++) {
        if (standard[i] == baud) {
            return 1;
        }
    }
    return 0;
}

int term_config_summary(const TermSerialConfig *c, char *out, size_t len)
{
    char parity_ch;
    const char *flow_str;
    int written;

    switch (c->parity) {
        case TERM_PARITY_ODD: parity_ch = 'O'; break;
        case TERM_PARITY_EVEN: parity_ch = 'E'; break;
        default: parity_ch = 'N'; break;
    }

    switch (c->flow) {
        case TERM_FLOW_RTSCTS: flow_str = " RTS/CTS"; break;
        case TERM_FLOW_XONXOFF: flow_str = " XON/XOFF"; break;
        default: flow_str = ""; break;
    }

    written = snprintf(out, len, "%lu %d%c%d%s", c->baud, c->data_bits, parity_ch, c->stop_bits, flow_str);
    if (written < 0 || (size_t)written >= len) {
        return -1;
    }
    return 0;
}
