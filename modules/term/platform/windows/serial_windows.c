// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* serial_windows.c — term_serial on the Win32 comm API (SERIALCOMM list, table of handle ids,
 * reads return at once via ReadIntervalTimeout = MAXDWORD, failures are -errno). */
#include "term_serial.h"

#include <windows.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "term_win_util.h"

#define SERIALCOMM_KEY "HARDWARE\\DEVICEMAP\\SERIALCOMM"

static TermWinTable g_ports;

static int last_err(void)
{
    return -term_win_errno(GetLastError());
}

static int com_number(const char *name)
{
    return name[0] && name[1] && name[2] ? atoi(name + 3) : 0;
}

static int cmp_port(const void *a, const void *b)
{
    const TermPortInfo *x = a, *y = b;
    int nx = com_number(x->name), ny = com_number(y->name);
    return nx != ny ? (nx < ny ? -1 : 1) : strcmp(x->name, y->name);
}

int term_serial_list(TermPortInfo *out, int max)
{
    HKEY key;
    int n = 0;
    LONG rc;
    if (!out || max <= 0) return 0;
    rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, SERIALCOMM_KEY, 0, KEY_READ, &key);
    if (rc == ERROR_FILE_NOT_FOUND) return 0; /* no serial ports at all */
    if (rc != ERROR_SUCCESS) return -term_win_errno((unsigned long)rc);
    for (DWORD i = 0; n < max; i++) {
        char vname[64], data[64];
        DWORD vlen = sizeof vname, dlen = sizeof data - 1, type = 0;
        rc = RegEnumValueA(key, i, vname, &vlen, NULL, &type, (LPBYTE)data, &dlen);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS || type != REG_SZ) continue;
        data[dlen < sizeof data ? dlen : sizeof data - 1] = '\0';
        if (term_win_com_path(data, out[n].path, sizeof out[n].path) < 0) continue;
        snprintf(out[n].name, sizeof out[n].name, "%s", data);
        n++;
    }
    RegCloseKey(key);
    qsort(out, (size_t)n, sizeof *out, cmp_port);
    return n;
}

static int apply_handle(HANDLE h, const TermSerialConfig *c)
{
    TermWinDcb f;
    DCB dcb;
    int rc = term_win_dcb_fields(c, &f);
    if (rc < 0) return rc;
    memset(&dcb, 0, sizeof dcb);
    dcb.DCBlength = sizeof dcb;
    if (!GetCommState(h, &dcb)) return last_err();
    dcb.BaudRate = f.baud;
    dcb.ByteSize = (BYTE)f.byte_size;
    dcb.Parity = (BYTE)(f.parity == 1 ? ODDPARITY : f.parity == 2 ? EVENPARITY : NOPARITY);
    dcb.StopBits = (BYTE)(f.stop_bits == 2 ? TWOSTOPBITS : ONESTOPBIT);
    dcb.fBinary = 1;
    dcb.fParity = f.parity != 0;
    dcb.fOutxCtsFlow = f.out_cts;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = f.rts_control == 2 ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
    dcb.fOutX = f.out_x;
    dcb.fInX = f.in_x;
    dcb.XonChar = 0x11;
    dcb.XoffChar = 0x13;
    if (!SetCommState(h, &dcb)) return last_err();
    return 0;
}

int term_serial_open(const char *path, const TermSerialConfig *c)
{
    char full[160];
    COMMTIMEOUTS to;
    HANDLE h;
    int rc, id;
    if (!path || !c) return -EINVAL;
    rc = term_win_com_path(path, full, sizeof full);
    if (rc < 0) return rc;
    h = CreateFileA(full, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return last_err();
    memset(&to, 0, sizeof to);
    to.ReadIntervalTimeout = MAXDWORD; /* return immediately with what is buffered */
    to.WriteTotalTimeoutConstant = 100; /* short writes are retried by the caller */
    SetupComm(h, 4096, 4096);
    if (!SetCommTimeouts(h, &to)) { rc = last_err(); CloseHandle(h); return rc; }
    rc = apply_handle(h, c);
    if (rc < 0) { CloseHandle(h); return rc; }
    id = term_win_table_add(&g_ports, h);
    if (id < 0) CloseHandle(h);
    return id;
}

int term_serial_apply(int h, const TermSerialConfig *c)
{
    HANDLE hd = (HANDLE)term_win_table_get(&g_ports, h);
    if (!hd) return -EBADF;
    return apply_handle(hd, c);
}

int term_serial_set_lines(int h, int dtr, int rts)
{
    HANDLE hd = (HANDLE)term_win_table_get(&g_ports, h);
    if (!hd) return -EBADF;
    if (dtr >= 0 && !EscapeCommFunction(hd, dtr ? SETDTR : CLRDTR)) return last_err();
    if (rts >= 0 && !EscapeCommFunction(hd, rts ? SETRTS : CLRRTS)) return last_err();
    return 0;
}

long term_serial_read(int h, unsigned char *buf, size_t n)
{
    HANDLE hd = (HANDLE)term_win_table_get(&g_ports, h);
    DWORD got = 0;
    if (!hd) return -EBADF;
    if (!buf || n == 0) return 0;
    if (!ReadFile(hd, buf, (DWORD)n, &got, NULL)) return last_err();
    return (long)got;
}

long term_serial_write(int h, const unsigned char *buf, size_t n)
{
    HANDLE hd = (HANDLE)term_win_table_get(&g_ports, h);
    DWORD put = 0;
    if (!hd) return -EBADF;
    if (!buf || n == 0) return 0;
    /* A write timeout (flow control holding, slow port) is a short write, not an error. */
    if (!WriteFile(hd, buf, (DWORD)n, &put, NULL) && GetLastError() != ERROR_SEM_TIMEOUT) return last_err();
    return (long)put;
}

void term_serial_close(int h)
{
    HANDLE hd = (HANDLE)term_win_table_remove(&g_ports, h);
    if (hd) CloseHandle(hd);
}

typedef struct Watch {
    HANDLE thread, stop;
    TermPortsChanged fn;
    void *ctx;
} Watch;

/* Watches the DEVICEMAP subtree: SERIALCOMM itself does not exist while no port is present. */
static DWORD WINAPI watch_main(LPVOID arg)
{
    Watch *w = arg;
    HKEY key;
    HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!ev) return 1;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP", 0, KEY_NOTIFY, &key) == ERROR_SUCCESS) {
        HANDLE waits[2];
        waits[0] = ev; waits[1] = w->stop;
        while (RegNotifyChangeKeyValue(key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                       ev, TRUE) == ERROR_SUCCESS) {
            if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0) break;
            w->fn(w->ctx);
        }
        RegCloseKey(key);
    }
    CloseHandle(ev);
    return 0;
}

void *term_serial_watch_start(TermPortsChanged fn, void *ctx)
{
    Watch *w;
    if (!fn) return NULL;
    w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->fn = fn; w->ctx = ctx;
    w->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (w->stop) w->thread = CreateThread(NULL, 0, watch_main, w, 0, NULL);
    if (!w->thread) {
        if (w->stop) CloseHandle(w->stop);
        free(w);
        return NULL;
    }
    return w;
}

void term_serial_watch_stop(void *watch)
{
    Watch *w = watch;
    if (!w) return;
    SetEvent(w->stop);
    WaitForSingleObject(w->thread, INFINITE);
    CloseHandle(w->thread);
    CloseHandle(w->stop);
    free(w);
}
