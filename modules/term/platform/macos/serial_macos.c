// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* serial_macos.c — macOS serial I/O (termios, IOSSIOSPEED) + IOKit hot-plug watch. */

#include "term_serial.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <IOKit/serial/ioss.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>
#include <IOKit/IOBSD.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>

static tcflag_t csize_for(int data_bits)
{
    switch (data_bits) {
    case 5: return CS5;
    case 6: return CS6;
    case 7: return CS7;
    case 8: return CS8;
    default: return 0; /* guard: term_serial_apply rejects this via term_config_valid first */
    }
}

int term_serial_apply(int h, const TermSerialConfig *c)
{
    if (!term_config_valid(c))
        return -EINVAL;
    tcflag_t csize = csize_for(c->data_bits);
    if (csize == 0)
        return -EINVAL;

    struct termios tio;
    if (tcgetattr(h, &tio) != 0)
        return -errno;

    cfmakeraw(&tio);
    tio.c_cflag |= (CLOCAL | CREAD);
    tio.c_cflag &= (tcflag_t)~CSIZE;
    tio.c_cflag |= csize;

    if (c->parity == TERM_PARITY_NONE) {
        tio.c_cflag &= (tcflag_t)~PARENB;
    } else {
        tio.c_cflag |= PARENB;
        if (c->parity == TERM_PARITY_ODD)
            tio.c_cflag |= PARODD;
        else
            tio.c_cflag &= (tcflag_t)~PARODD;
    }

    if (c->stop_bits == 2)
        tio.c_cflag |= CSTOPB;
    else
        tio.c_cflag &= (tcflag_t)~CSTOPB;

    if (c->flow == TERM_FLOW_RTSCTS) {
        tio.c_cflag |= CRTSCTS;
        tio.c_iflag &= (tcflag_t)~(IXON | IXOFF);
    } else if (c->flow == TERM_FLOW_XONXOFF) {
        tio.c_cflag &= (tcflag_t)~CRTSCTS;
        tio.c_iflag |= (IXON | IXOFF);
    } else {
        tio.c_cflag &= (tcflag_t)~CRTSCTS;
        tio.c_iflag &= (tcflag_t)~(IXON | IXOFF);
    }

    if (term_baud_is_standard(c->baud)) {
        if (cfsetspeed(&tio, c->baud) != 0)
            return -errno;
        if (tcsetattr(h, TCSANOW, &tio) != 0)
            return -errno;
    } else {
        if (cfsetspeed(&tio, B9600) != 0)
            return -errno;
        if (tcsetattr(h, TCSANOW, &tio) != 0)
            return -errno;
        speed_t speed = (speed_t)c->baud;
        if (ioctl(h, IOSSIOSPEED, &speed) != 0)
            return -errno;
    }

    return 0;
}

int term_serial_open(const char *path, const TermSerialConfig *c)
{
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0)
        return -errno;

    if (ioctl(fd, TIOCEXCL) != 0 && errno != ENOTTY) {
        int e = errno;
        close(fd);
        return -e;
    }

    int rc = term_serial_apply(fd, c);
    if (rc != 0) {
        close(fd);
        return rc;
    }

    return fd;
}

int term_serial_set_lines(int h, int dtr, int rts)
{
    int bits;
    if (ioctl(h, TIOCMGET, &bits) != 0)
        return -errno;

    if (dtr == 0)
        bits &= ~TIOCM_DTR;
    else if (dtr > 0)
        bits |= TIOCM_DTR;

    if (rts == 0)
        bits &= ~TIOCM_RTS;
    else if (rts > 0)
        bits |= TIOCM_RTS;

    if (ioctl(h, TIOCMSET, &bits) != 0)
        return -errno;

    return 0;
}

long term_serial_read(int h, unsigned char *buf, size_t n)
{
    ssize_t r = read(h, buf, n);
    if (r >= 0)
        return (long)r;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return 0;
    return -errno;
}

long term_serial_write(int h, const unsigned char *buf, size_t n)
{
    ssize_t w = write(h, buf, n);
    if (w >= 0)
        return (long)w;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return 0;
    return -errno;
}

void term_serial_close(int h)
{
    if (h >= 0)
        close(h);
}

static int path_cmp(const void *a, const void *b)
{
    return strcmp(((const TermPortInfo *)a)->path, ((const TermPortInfo *)b)->path);
}

int term_serial_list(TermPortInfo *out, int max)
{
    CFMutableDictionaryRef matching = IOServiceMatching(kIOSerialBSDServiceValue);
    if (matching == NULL)
        return -ENOMEM;

    io_iterator_t iter = 0;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != KERN_SUCCESS)
        return -EIO;

    int count = 0;
    io_object_t service;
    while ((service = IOIteratorNext(iter)) != 0) {
        CFTypeRef prop = IORegistryEntryCreateCFProperty(
            service, CFSTR(kIOCalloutDeviceKey), kCFAllocatorDefault, 0);
        if (prop != NULL) {
            if (CFGetTypeID(prop) == CFStringGetTypeID()) {
                char path[128];
                if (CFStringGetCString((CFStringRef)prop, path, sizeof path, kCFStringEncodingUTF8) &&
                    strncmp(path, "/dev/cu.", 8) == 0 && count < max) {
                    strncpy(out[count].path, path, sizeof out[count].path - 1);
                    out[count].path[sizeof out[count].path - 1] = '\0';
                    const char *base = path + 8; /* skip "/dev/cu." */
                    strncpy(out[count].name, base, sizeof out[count].name - 1);
                    out[count].name[sizeof out[count].name - 1] = '\0';
                    count++;
                }
            }
            CFRelease(prop);
        }
        IOObjectRelease(service);
    }
    IOObjectRelease(iter);

    qsort(out, (size_t)count, sizeof out[0], path_cmp);
    return count;
}

typedef struct TermSerialWatch {
    IONotificationPortRef port;
    io_iterator_t added_iter;
    io_iterator_t removed_iter;
    TermPortsChanged fn;
    void *ctx;
} TermSerialWatch;

static void drain_iterator(io_iterator_t iter)
{
    io_object_t obj;
    while ((obj = IOIteratorNext(iter)) != 0)
        IOObjectRelease(obj);
}

static void watch_added(void *ctx, io_iterator_t iter)
{
    TermSerialWatch *w = (TermSerialWatch *)ctx;
    drain_iterator(iter);
    w->fn(w->ctx);
}

static void watch_removed(void *ctx, io_iterator_t iter)
{
    TermSerialWatch *w = (TermSerialWatch *)ctx;
    drain_iterator(iter);
    w->fn(w->ctx);
}

void *term_serial_watch_start(TermPortsChanged fn, void *ctx)
{
    if (fn == NULL)
        return NULL;

    TermSerialWatch *w = (TermSerialWatch *)calloc(1, sizeof(TermSerialWatch));
    if (w == NULL)
        return NULL;
    w->fn = fn;
    w->ctx = ctx;

    w->port = IONotificationPortCreate(kIOMainPortDefault);
    if (w->port == NULL) {
        free(w);
        return NULL;
    }
    IONotificationPortSetDispatchQueue(w->port, dispatch_get_main_queue());

    CFMutableDictionaryRef matching_added = IOServiceMatching(kIOSerialBSDServiceValue);
    kern_return_t kr = IOServiceAddMatchingNotification(
        w->port, kIOFirstMatchNotification, matching_added,
        watch_added, w, &w->added_iter);
    if (kr != KERN_SUCCESS) {
        IONotificationPortDestroy(w->port);
        free(w);
        return NULL;
    }
    drain_iterator(w->added_iter);

    CFMutableDictionaryRef matching_removed = IOServiceMatching(kIOSerialBSDServiceValue);
    kr = IOServiceAddMatchingNotification(
        w->port, kIOTerminatedNotification, matching_removed,
        watch_removed, w, &w->removed_iter);
    if (kr != KERN_SUCCESS) {
        IOObjectRelease(w->added_iter);
        IONotificationPortDestroy(w->port);
        free(w);
        return NULL;
    }
    drain_iterator(w->removed_iter);

    return w;
}

void term_serial_watch_stop(void *watch)
{
    if (watch == NULL)
        return;
    TermSerialWatch *w = (TermSerialWatch *)watch;
    IOObjectRelease(w->added_iter);
    IOObjectRelease(w->removed_iter);
    IONotificationPortDestroy(w->port);
    free(w);
}
