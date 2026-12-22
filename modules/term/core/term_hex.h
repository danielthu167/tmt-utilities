// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_HEX_H
#define TMT_TERM_HEX_H

#include <stddef.h>

/* "48 65 0D" (upper-case, single spaces). Returns chars written (excl. NUL) or -1 if it does not fit. */
int term_hex_format(const unsigned char *data, size_t n, char *out, size_t out_len);

/* Mixed: printable ASCII 0x20..0x7E as-is, everything else as "<0D>". Same return rules. */
int term_hex_mixed(const unsigned char *data, size_t n, char *out, size_t out_len);

/* Parses "48 65 0d", "48650D", "0x48,0x65"; separators space/comma/colon; optional 0x.
 * Returns byte count, or -1 on an odd digit count / bad char / overflow of out_len. */
int term_hex_parse(const char *text, unsigned char *out, size_t out_len);

#endif
