// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_SERIAL_H
#define TMT_TERM_SERIAL_H

#include <stddef.h>

#include "term_config.h"

/* term_serial.h — platform-neutral serial I/O + hot-plug watch.
 * Handle is an int (a file descriptor on macOS). No OS headers here. */

typedef struct TermPortInfo {
    char path[128]; /* e.g. "/dev/cu.usbserial-1410" */
    char name[64];  /* e.g. "usbserial-1410" */
} TermPortInfo;

/* Lists currently attached serial ports into out (up to max), sorted by path.
 * Returns the count, or a negative value on error. */
int term_serial_list(TermPortInfo *out, int max);

/* Opens path and applies c. Returns a handle >= 0, or -errno on failure. */
int term_serial_open(const char *path, const TermSerialConfig *c);

/* Applies c to an already-open handle. Returns 0, or -errno (leaves the fd
 * untouched when c is invalid). */
int term_serial_apply(int h, const TermSerialConfig *c);

/* Sets DTR/RTS modem lines. -1 for either argument leaves that line
 * unchanged. Returns 0, or -errno. */
int term_serial_set_lines(int h, int dtr, int rts);

/* Non-blocking read. Returns bytes read, 0 if nothing is available yet, or
 * -errno on error (ENXIO/EIO mean the device is gone). */
long term_serial_read(int h, unsigned char *buf, size_t n);

/* Writes up to n bytes. Returns bytes written, or -errno on error. */
long term_serial_write(int h, const unsigned char *buf, size_t n);

/* Closes the handle. */
void term_serial_close(int h);

typedef void (*TermPortsChanged)(void *ctx);

/* Starts watching for serial ports appearing/disappearing. fn is called on
 * the thread that owns the watcher (macOS: main thread; Windows: the watcher thread), so a
 * callback must only signal. Returns an opaque watch handle, or NULL on failure. */
void *term_serial_watch_start(TermPortsChanged fn, void *ctx);

/* Stops watching and releases the handle returned by term_serial_watch_start. */
void term_serial_watch_stop(void *watch);

#endif
