// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_watcher_windows.h"
#include "clip_dib.h"
#include "clip_hdrop_windows.h"
#include "clip_image_windows.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>

static UINT format_id(const wchar_t *name)
{
    return RegisterClipboardFormatW(name);
}

static int open_clipboard(HWND owner)
{
    for (int i = 0; i < 5; i++) {
        if (OpenClipboard(owner))
            return 1;
        Sleep(10);
    }
    return 0;
}

int clip_watch_start(void *window)
{
    return AddClipboardFormatListener((HWND)window) ? 0 : -1;
}

void clip_watch_stop(void *window)
{
    RemoveClipboardFormatListener((HWND)window);
}

static void owner_name(char *out, size_t size)
{
    DWORD pid = 0;
    HWND owner = GetClipboardOwner();
    HANDLE proc;
    wchar_t path[MAX_PATH];
    DWORD n = MAX_PATH;
    const wchar_t *base;

    out[0] = '\0';
    if (!owner || !GetWindowThreadProcessId(owner, &pid) || !pid)
        return;
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc)
        return;
    if (QueryFullProcessImageNameW(proc, 0, path, &n)) {
        base = wcsrchr(path, L'\\');
        base = base ? base + 1 : path;
        if (WideCharToMultiByte(CP_UTF8, 0, base, -1, out, (int)size, NULL, NULL) <= 0)
            out[0] = '\0';
    }
    CloseHandle(proc);
}

/* A zero DWORD under CanIncludeInClipboardHistory means "keep out of history". */
static int excluded(void)
{
    UINT skip = format_id(L"ExcludeClipboardContentFromMonitorProcessing");
    UINT hist = format_id(L"CanIncludeInClipboardHistory");
    HANDLE h;
    if (skip && IsClipboardFormatAvailable(skip))
        return 1;
    if (hist && IsClipboardFormatAvailable(hist) && (h = GetClipboardData(hist)) != NULL) {
        const DWORD *v = GlobalLock(h);
        int no = v && GlobalSize(h) >= sizeof(DWORD) && *v == 0;
        if (v)
            GlobalUnlock(h);
        return no;
    }
    return 0;
}

static int read_text(ClipWatchRead *r, char *buf, size_t cap)
{
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *w;
    size_t units = 0, max;
    int need;

    if (!h || !(w = GlobalLock(h)))
        return 0;
    max = GlobalSize(h) / sizeof(wchar_t);
    while (units < max && w[units])
        units++;
    need = units && units < 0x7fffffffu
        ? WideCharToMultiByte(CP_UTF8, 0, w, (int)units, NULL, 0, NULL, NULL) : 0;
    if (need > 0 && (size_t)need <= CLIP_MAX_ITEM_BYTES && (size_t)need < cap &&
        WideCharToMultiByte(CP_UTF8, 0, w, (int)units, buf, need, NULL, NULL) == need) {
        buf[need] = '\0';
        r->kind = CLIP_WATCH_TEXT;
        r->len = (size_t)need;
        r->count = 0;
    } else {
        need = 0;
    }
    GlobalUnlock(h);
    return need > 0;
}

static int read_files(ClipWatchRead *r, char *buf, size_t cap)
{
    HANDLE h = GetClipboardData(CF_HDROP);
    const unsigned char *p;
    size_t n = 0;
    uint32_t count = 0;

    if (!h || !(p = GlobalLock(h)))
        return 0;
    n = clip_hdrop_parse(p, GlobalSize(h), buf, cap > CLIP_MAX_ITEM_BYTES ? CLIP_MAX_ITEM_BYTES : cap, &count);
    GlobalUnlock(h);
    if (n == 0)
        return 0;
    r->kind = CLIP_WATCH_FILES;
    r->len = n;
    r->count = count;
    return 1;
}

/* The "PNG" format as the source wrote it, when it decodes and fits. */
static int read_png(ClipWatchRead *r, char *buf, size_t cap)
{
    UINT png = format_id(L"PNG");
    HANDLE h = png && IsClipboardFormatAvailable(png) ? GetClipboardData(png) : NULL;
    const void *p;
    size_t n;
    int ok = 0;

    if (!h || !(p = GlobalLock(h)))
        return 0;
    n = GlobalSize(h);
    if (n > 0 && n <= CLIP_MAX_ITEM_BYTES && n < cap && clip_image_png_size(p, n, &r->width, &r->height) == 0) {
        memcpy(buf, p, n);
        r->len = n;
        ok = 1;
    }
    GlobalUnlock(h);
    return ok;
}

/* A private copy of the clipboard's DIB in `format` (the clipboard is open), laid out for
 * clip_image_dib_block_to_png, or NULL. Refused before anything is allocated: a block over the
 * byte cap, then a header that is no DIB or names more pixels than the budget. Encoding is
 * slow and must not run here: other programs cannot use the clipboard while it is open. */
static unsigned char *copy_dib(UINT format, size_t *len)
{
    HANDLE h = IsClipboardFormatAvailable(format) ? GetClipboardData(format) : NULL;
    const unsigned char *p;
    unsigned char *block = NULL;
    ClipDibInfo info;
    size_t n = h ? GlobalSize(h) : 0;

    if (n == 0 || n > CLIP_DIB_MAX_BYTES || !(p = GlobalLock(h)))
        return NULL;
    if (clip_dib_inspect(p, n, &info) && (block = malloc(n + CLIP_IMAGE_DIB_ROOM)) != NULL) {
        memcpy(block + CLIP_IMAGE_DIB_ROOM, p, n);
        *len = n;
    }
    GlobalUnlock(h);
    return block;
}

/* Encodes a copy_dib block into buf and frees it. */
static int encode_dib(ClipWatchRead *r, char *buf, size_t cap, unsigned char *block, size_t len)
{
    size_t limit = cap > CLIP_MAX_ITEM_BYTES ? CLIP_MAX_ITEM_BYTES : cap;
    int ok = clip_image_dib_block_to_png(block, len, (unsigned char *)buf, limit, &r->len, &r->width, &r->height) == 0;

    free(block);
    return ok;
}

int clip_watch_read(ClipWatchRead *r, char *buf, size_t cap)
{
    UINT own = format_id(L"TMTClipOwnWrite");
    unsigned char *dib = NULL;
    size_t dib_len = 0;
    DWORD sequence = 0;
    int got = 0, image = 0, v5 = 0;

    memset(r, 0, sizeof(*r));
    if (!open_clipboard(NULL))
        return 0;
    if (!(own && IsClipboardFormatAvailable(own)) && !excluded()) {
        if (IsClipboardFormatAvailable(CF_HDROP))
            got = read_files(r, buf, cap);
        if (!got && IsClipboardFormatAvailable(CF_UNICODETEXT))
            got = read_text(r, buf, cap);
        if (!got) {
            /* The "PNG" format is copied as it is; a DIB is only copied here and encoded once
             * the clipboard is closed. */
            got = image = read_png(r, buf, cap);
            if (!got && (dib = copy_dib(CF_DIBV5, &dib_len)) != NULL)
                v5 = 1;
            else if (!got)
                dib = copy_dib(CF_DIB, &dib_len);
            sequence = GetClipboardSequenceNumber();
        }
    }
    CloseClipboard();
    if (got || dib)
        owner_name(r->source, sizeof(r->source));
    if (dib) {
        got = image = encode_dib(r, buf, cap, dib, dib_len);
        /* The V5 form did not encode: the plain one may, if the clipboard still holds it. */
        if (!got && v5 && open_clipboard(NULL)) {
            dib = GetClipboardSequenceNumber() == sequence ? copy_dib(CF_DIB, &dib_len) : NULL;
            CloseClipboard();
            if (dib)
                got = image = encode_dib(r, buf, cap, dib, dib_len);
        }
    }
    if (image) {
        r->kind = CLIP_WATCH_IMAGE;
        r->count = 0;
    }
    return got;
}

/* Replaces the clipboard with one format, plus an optional second one (extra may be NULL);
 * takes ownership of both blocks. Succeeds when the first format is set. */
static int put2(void *window, UINT format, HGLOBAL mem, UINT extra_format, HGLOBAL extra)
{
    UINT own = format_id(L"TMTClipOwnWrite");
    HGLOBAL marker = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 1);
    int ok = 0;

    if (mem && marker && own && open_clipboard((HWND)window)) {
        EmptyClipboard();
        if (SetClipboardData(format, mem)) {
            ok = 1;
            mem = NULL;
            if (SetClipboardData(own, marker))
                marker = NULL;
            if (extra && extra_format && SetClipboardData(extra_format, extra))
                extra = NULL;
        }
        CloseClipboard();
    }
    if (mem)
        GlobalFree(mem);
    if (extra)
        GlobalFree(extra);
    if (marker)
        GlobalFree(marker);
    return ok ? 0 : -1;
}

static int put(void *window, UINT format, HGLOBAL mem)
{
    return put2(window, format, mem, 0, NULL);
}

int clip_watch_write_text(void *window, const char *utf8, size_t len)
{
    int units;
    HGLOBAL mem;
    wchar_t *w;

    if (len == 0 || len > CLIP_MAX_ITEM_BYTES)
        return -1;
    units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, (int)len, NULL, 0);
    if (units <= 0)
        return -1;
    mem = GlobalAlloc(GMEM_MOVEABLE, ((size_t)units + 1) * sizeof(wchar_t));
    if (!mem || !(w = GlobalLock(mem))) {
        if (mem)
            GlobalFree(mem);
        return -1;
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, (int)len, w, units);
    w[units] = L'\0';
    GlobalUnlock(mem);
    return put(window, CF_UNICODETEXT, mem);
}

int clip_watch_write_files(void *window, const char *lines, size_t len)
{
    size_t bound = CLIP_HDROP_HEADER_SIZE + 2 * len + 4;
    HGLOBAL mem;
    unsigned char *p;
    size_t n;

    if (len == 0 || len > CLIP_MAX_ITEM_BYTES)
        return -1;
    mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bound);
    if (!mem || !(p = GlobalLock(mem))) {
        if (mem)
            GlobalFree(mem);
        return -1;
    }
    n = clip_hdrop_build(lines, len, p, bound);
    GlobalUnlock(mem);
    if (n == 0) {
        GlobalFree(mem);
        return -1;
    }
    return put(window, CF_HDROP, mem);
}

/* A bottom-up 32-bit DIB of the PNG's pixels, or NULL. */
static HGLOBAL dib_from_png(const void *png, size_t len)
{
    unsigned char *pixels = NULL, *p;
    uint32_t w = 0, h = 0, y;
    size_t size, row;
    HGLOBAL mem = NULL;

    if (clip_image_png_to_bgra(png, len, 0, 0, 0, &pixels, &w, &h) != 0)
        return NULL;
    size = clip_dib_size32(w, h);
    if (size > 0)
        mem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (mem && (p = GlobalLock(mem)) != NULL) {
        row = (size_t)w * 4u;
        clip_dib_header32(w, h, p);
        for (y = 0; y < h; y++)
            memcpy(p + CLIP_DIB_INFO_HEADER_SIZE + (size_t)(h - 1 - y) * row, pixels + (size_t)y * row, row);
        GlobalUnlock(mem);
    } else if (mem) {
        GlobalFree(mem);
        mem = NULL;
    }
    clip_image_free(pixels);
    return mem;
}

int clip_watch_write_image(void *window, const void *png, size_t len)
{
    UINT format = format_id(L"PNG");
    HGLOBAL mem;
    void *p;

    if (!format || len == 0 || len > CLIP_MAX_ITEM_BYTES)
        return -1;
    mem = GlobalAlloc(GMEM_MOVEABLE, len);
    if (!mem || !(p = GlobalLock(mem))) {
        if (mem)
            GlobalFree(mem);
        return -1;
    }
    memcpy(p, png, len);
    GlobalUnlock(mem);
    return put2(window, format, mem, CF_DIB, dib_from_png(png, len));
}
