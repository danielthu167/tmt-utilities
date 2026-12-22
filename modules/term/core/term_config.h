// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_CONFIG_H
#define TMT_TERM_CONFIG_H

#include <stddef.h>

/* term_config.h — serial port configuration, locale-neutral formatting. */

typedef enum { TERM_PARITY_NONE, TERM_PARITY_ODD, TERM_PARITY_EVEN } TermParity;
typedef enum { TERM_FLOW_NONE, TERM_FLOW_RTSCTS, TERM_FLOW_XONXOFF } TermFlow;

typedef struct TermSerialConfig {
    unsigned long baud;
    int data_bits; /* 5..8 */
    TermParity parity;
    int stop_bits; /* 1|2 */
    TermFlow flow;
} TermSerialConfig;

#define TERM_BAUD_PRESET_COUNT 12

/* 300,1200,2400,4800,9600,19200,38400,57600,115200,230400,460800,921600; 0 past end. */
unsigned long term_baud_preset(size_t i);

void term_config_default(TermSerialConfig *c); /* 115200 8N1, no flow */

int term_config_valid(const TermSerialConfig *c); /* 1/0; baud 50..4000000 */

int term_baud_is_standard(unsigned long baud); /* in the POSIX Bxxx set up to 230400 */

/* "115200 8N1" / "9600 7E2 RTS/CTS": locale-neutral summary. Returns 0 or -1 if it does not fit. */
int term_config_summary(const TermSerialConfig *c, char *out, size_t len);

#endif
