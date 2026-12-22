// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Snap capture on Windows with GDI. Display ids are HMONITOR values, window ids are HWND
 * values (both fit 32 bits). The display-rect source is relative to the display's top-left
 * corner, in pixels; callbacks run synchronously and own the image they are given.
 */
#include "snap_windows.h"
#include "snap_dib_windows.h"

#include <windows.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <string.h>

#define PW_RENDERFULLCONTENT_FLAG 0x2

int snap_platform_supported(void) { return 1; }
int snap_permission_granted(void) { return 1; }
int snap_permission_request(void) { return 1; }

int snap_element_at(int32_t pid, SnapPoint global, SnapRect window, int floating, SnapRect *out)
{
    (void)pid; (void)global; (void)window; (void)floating; (void)out;
    return 0;   /* no element picking: the whole window */
}

void *snap_windows_dpi_enter(void)
{
    return (void *)SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

void snap_windows_dpi_leave(void *token)
{
    if (token)
        SetThreadDpiAwarenessContext((DPI_AWARENESS_CONTEXT)token);
}

typedef struct {
    SnapMonitorInfo *out;
    size_t capacity, count;
} MonitorList;

static BOOL CALLBACK monitor_proc(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM param)
{
    MonitorList *list = (MonitorList *)param;
    (void)dc;
    if (list->count < list->capacity) {
        list->out[list->count].id = (uint32_t)(uintptr_t)monitor;
        list->out[list->count].frame = (SnapRect){ rect->left, rect->top, rect->right - rect->left,
                                                   rect->bottom - rect->top };
        list->count++;
    }
    return TRUE;
}

size_t snap_windows_monitors(SnapMonitorInfo *out, size_t capacity)
{
    MonitorList list = { out, capacity, 0 };
    void *dpi = snap_windows_dpi_enter();
    EnumDisplayMonitors(NULL, NULL, monitor_proc, (LPARAM)&list);
    snap_windows_dpi_leave(dpi);
    return list.count;
}

/* Copies a screen rectangle (virtual-screen pixels) into a new image. */
static SnapImage *grab_screen(int x, int y, int w, int h)
{
    SnapImage *image = snap_dib_image_new((uint32_t)w, (uint32_t)h);
    HDC screen, mem;
    BITMAPINFO bi;
    void *bits = NULL;
    HBITMAP bmp;
    int ok = 0;

    if (!image)
        return NULL;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;   /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    screen = GetDC(NULL);
    mem = CreateCompatibleDC(screen);
    bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        ok = BitBlt(mem, 0, 0, w, h, screen, x, y, SRCCOPY | CAPTUREBLT) != 0;
        SelectObject(mem, old);
        if (ok)
            memcpy(image->bgra, bits, (size_t)w * h * 4);
    }
    if (bmp)
        DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);
    if (!ok) {
        snap_image_release(image);
        return NULL;
    }
    return image;
}

static int monitor_rect(uint32_t display_id, RECT *rect)
{
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW((HMONITOR)(uintptr_t)display_id, &mi))
        return 0;
    *rect = mi.rcMonitor;
    return 1;
}

SnapImage *snap_windows_grab_virtual_screen(SnapRect *frame)
{
    void *dpi = snap_windows_dpi_enter();
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    SnapImage *image = w > 0 && h > 0 ? grab_screen(x, y, w, h) : NULL;
    snap_windows_dpi_leave(dpi);
    if (image && frame)
        *frame = (SnapRect){ x, y, w, h };
    return image;
}

double snap_windows_monitor_scale(uint32_t monitor_id)
{
    UINT dpi_x = 0, dpi_y = 0;
    if (FAILED(GetDpiForMonitor((HMONITOR)(uintptr_t)monitor_id, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y)) || dpi_x < 48)
        return 1.0;
    return dpi_x / 96.0;
}

void snap_capture_display_rect(uint32_t display_id, SnapRect source, uint32_t width_px, uint32_t height_px,
                               const uint32_t *exclude_window_ids, size_t exclude_count,
                               SnapCaptureCallback cb, void *ctx)
{
    void *dpi = snap_windows_dpi_enter();
    RECT mon;
    SnapImage *image = NULL, *scaled;
    int status = SNAP_OK;
    (void)exclude_window_ids; (void)exclude_count;   /* the overlay is gone before the grab */

    if (!monitor_rect(display_id, &mon)) {
        status = SNAP_ERR_NO_DISPLAY;
    } else if (source.w < 1 || source.h < 1) {
        status = SNAP_ERR_INVALID;
    } else if (!(image = grab_screen(mon.left + (int)source.x, mon.top + (int)source.y,
                                     (int)source.w, (int)source.h))) {
        status = SNAP_ERR_CAPTURE;
    } else if (width_px && height_px && (width_px != image->width || height_px != image->height)) {
        scaled = snap_image_scale(image, width_px, height_px);
        snap_image_release(image);
        image = scaled;
        if (!image)
            status = SNAP_ERR_CAPTURE;
    }
    snap_windows_dpi_leave(dpi);
    cb(image, status, status == SNAP_OK ? NULL : "gdi", ctx);
}

void snap_capture_display(uint32_t display_id, uint32_t width_px, uint32_t height_px,
                          SnapCaptureCallback cb, void *ctx)
{
    void *dpi = snap_windows_dpi_enter();
    RECT mon;
    int found = monitor_rect(display_id, &mon);
    snap_windows_dpi_leave(dpi);
    if (!found) {
        cb(NULL, SNAP_ERR_NO_DISPLAY, "gdi", ctx);
        return;
    }
    snap_capture_display_rect(display_id, (SnapRect){ 0, 0, mon.right - mon.left, mon.bottom - mon.top },
                              width_px, height_px, NULL, 0, cb, ctx);
}

static int frame_of(HWND window, RECT *frame)
{
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, frame, sizeof(*frame))))
        return 1;
    return GetWindowRect(window, frame) != 0;
}

int snap_windows_window_frame(uint32_t window_id, SnapRect *out)
{
    void *dpi = snap_windows_dpi_enter();
    HWND window = (HWND)(uintptr_t)window_id;
    RECT frame = { 0, 0, 0, 0 };
    int ok = IsWindow(window) && frame_of(window, &frame) && frame.right > frame.left && frame.bottom > frame.top;
    snap_windows_dpi_leave(dpi);
    if (ok)
        *out = (SnapRect){ frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top };
    return ok;
}

void snap_capture_window(uint32_t window_id, double scale, SnapCaptureCallback cb, void *ctx)
{
    void *dpi = snap_windows_dpi_enter();
    HWND window = (HWND)(uintptr_t)window_id;
    RECT frame, outer;
    SnapImage *image = NULL;
    int status = SNAP_OK;
    (void)scale;   /* native pixels */

    if (!IsWindow(window) || !frame_of(window, &frame) || !GetWindowRect(window, &outer) ||
        frame.right <= frame.left || frame.bottom <= frame.top) {
        status = SNAP_ERR_INVALID;
    } else {
        /* Prefer PrintWindow (works when the window is covered); fall back to the screen. */
        SnapImage *full = grab_screen(outer.left, outer.top, outer.right - outer.left, outer.bottom - outer.top);
        HDC screen = GetDC(NULL), mem = CreateCompatibleDC(screen);
        HBITMAP bmp = CreateCompatibleBitmap(screen, outer.right - outer.left, outer.bottom - outer.top);
        if (bmp && full) {
            HGDIOBJ old = SelectObject(mem, bmp);
            if (PrintWindow(window, mem, PW_RENDERFULLCONTENT_FLAG)) {
                BITMAPINFO bi;
                memset(&bi, 0, sizeof(bi));
                bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
                bi.bmiHeader.biWidth = (LONG)full->width;
                bi.bmiHeader.biHeight = -(LONG)full->height;
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                SelectObject(mem, old);
                GetDIBits(mem, bmp, 0, full->height, full->bgra, &bi, DIB_RGB_COLORS);
                old = NULL;
            }
            if (old)
                SelectObject(mem, old);
        }
        if (bmp)
            DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(NULL, screen);
        if (full) {
            SnapPixelRect crop = { frame.left - outer.left, frame.top - outer.top,
                                   frame.right - frame.left, frame.bottom - frame.top };
            image = snap_image_crop(full, crop);
            snap_image_release(full);
        }
        if (!image)
            status = SNAP_ERR_CAPTURE;
    }
    snap_windows_dpi_leave(dpi);
    cb(image, status, status == SNAP_OK ? NULL : "gdi", ctx);
}

typedef struct {
    SnapWindowInfo *out;
    size_t capacity, count;
    const uint32_t *exclude;
    size_t exclude_count;
} WindowList;

static BOOL CALLBACK window_proc(HWND window, LPARAM param)
{
    WindowList *list = (WindowList *)param;
    RECT frame;
    DWORD cloaked = 0, pid = 0;
    wchar_t cls[32];
    uint32_t id = (uint32_t)(uintptr_t)window;

    if (list->count >= list->capacity)
        return FALSE;
    if (!IsWindowVisible(window) || IsIconic(window) || snap_window_id_in(list->exclude, list->exclude_count, id))
        return TRUE;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        return TRUE;
    if (!frame_of(window, &frame) || frame.right <= frame.left || frame.bottom <= frame.top)
        return TRUE;
    if (GetClassNameW(window, cls, 32) && (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")))
        return TRUE;   /* the desktop is "the whole display", not a window */
    GetWindowThreadProcessId(window, &pid);
    list->out[list->count].id = id;
    list->out[list->count].frame = (SnapRect){ frame.left, frame.top, frame.right - frame.left,
                                               frame.bottom - frame.top };
    list->out[list->count].pid = (int32_t)pid;
    list->out[list->count].flags = 0;
    list->out[list->count].body_y = 0;
    list->count++;
    return TRUE;
}

size_t snap_list_windows(SnapWindowInfo *out, size_t capacity,
                         const uint32_t *exclude_window_ids, size_t exclude_count,
                         const uint32_t *pinned_window_ids, size_t pinned_count)
{
    void *dpi = snap_windows_dpi_enter();
    WindowList list = { out, capacity, 0, exclude_window_ids, exclude_count };
    (void)pinned_window_ids; (void)pinned_count;
    EnumWindows(window_proc, (LPARAM)&list);   /* front to back */
    snap_windows_dpi_leave(dpi);
    return snap_window_merge_stacks(out, list.count);
}
