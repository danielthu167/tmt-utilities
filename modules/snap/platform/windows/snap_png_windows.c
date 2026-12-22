// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* PNG writing and image reading (WIC), clipboard copy (image only: the registered "PNG" format
 * and CF_DIB) and clipboard read. */
#define COBJMACROS
#include "snap_dib_windows.h"

#include <windows.h>
#include <shlobj.h>
#include <wincodec.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int wide(const char *utf8, wchar_t *out, int cap)
{
    return utf8 && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out, cap) > 0;
}

/* Encodes image as PNG into stream (WIC). COM must be initialized on this thread. */
static HRESULT encode_png(IWICImagingFactory *factory, const SnapImage *image, double scale, IStream *stream)
{
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    GUID format = GUID_WICPixelFormat32bppBGRA;
    uint8_t *row = NULL;
    HRESULT hr = IWICImagingFactory_CreateEncoder(factory, &GUID_ContainerFormatPng, NULL, &encoder);

    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_Initialize(encoder, stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_Initialize(frame, NULL);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_SetSize(frame, image->width, image->height);
    if (SUCCEEDED(hr) && scale > 0)
        hr = IWICBitmapFrameEncode_SetResolution(frame, 72.0 * scale, 72.0 * scale);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_SetPixelFormat(frame, &format);
    row = SUCCEEDED(hr) ? malloc((size_t)image->width * 4) : NULL;
    if (SUCCEEDED(hr) && !row)
        hr = E_OUTOFMEMORY;
    if (row) {
        /* GDI leaves alpha 0: write opaque rows. */
        for (uint32_t y = 0; y < image->height && SUCCEEDED(hr); y++) {
            memcpy(row, image->bgra + (size_t)y * image->width * 4, (size_t)image->width * 4);
            for (uint32_t x = 3; x < image->width * 4; x += 4)
                row[x] = 255;
            hr = IWICBitmapFrameEncode_WritePixels(frame, 1, image->width * 4, image->width * 4, row);
        }
        if (SUCCEEDED(hr))
            hr = IWICBitmapFrameEncode_Commit(frame);
        if (SUCCEEDED(hr))
            hr = IWICBitmapEncoder_Commit(encoder);
    }
    free(row);
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (encoder) IWICBitmapEncoder_Release(encoder);
    return hr;
}

#define PATH_CAP 1100
#define TEMP_CAP (PATH_CAP + 32)

/* A name beside `path` (same folder, so the final rename stays on one volume) that no file
 * has yet. 0 when none was found. */
static int temp_beside(const wchar_t *path, wchar_t *out)
{
    static LONG counter;
    DWORD seed = GetCurrentProcessId() ^ GetTickCount();

    for (int i = 0; i < 16; i++) {
        unsigned long n = (unsigned long)(seed + (DWORD)InterlockedIncrement(&counter) * 2654435761u);
        if (swprintf(out, TEMP_CAP, L"%ls.%08lx.tmp", path, n) > 0 &&
            GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES)
            return 1;
    }
    return 0;
}

/* The PNG is written under a temporary name and takes the place of `path` only when it is
 * complete: a failure never touches a file that was already there (the caller may have been
 * given an existing file to replace), and no half-written PNG is left behind. */
int snap_image_write_png(const SnapImage *image, const char *path, double scale)
{
    wchar_t wpath[PATH_CAP], temp[TEMP_CAP];
    IWICImagingFactory *factory = NULL;
    IWICStream *stream = NULL;
    HRESULT init, hr;
    int ok, opened = 0;

    if (!image || !wide(path, wpath, PATH_CAP))
        return SNAP_ERR_INVALID;
    if (!temp_beside(wpath, temp))
        return SNAP_ERR_IO;
    init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&factory);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateStream(factory, &stream);
    if (SUCCEEDED(hr)) {
        hr = IWICStream_InitializeFromFilename(stream, temp, GENERIC_WRITE);
        opened = SUCCEEDED(hr);
    }
    if (SUCCEEDED(hr))
        hr = encode_png(factory, image, scale, (IStream *)stream);
    ok = SUCCEEDED(hr);
    if (stream) IWICStream_Release(stream);   /* closes the file: it can be renamed now */
    if (factory) IWICImagingFactory_Release(factory);
    if (SUCCEEDED(init))
        CoUninitialize();
    if (ok)
        ok = MoveFileExW(temp, wpath, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok && opened)
        DeleteFileW(temp);   /* only what this call created */
    return ok ? SNAP_OK : SNAP_ERR_IO;
}

/* The image as PNG bytes in a new movable HGLOBAL of exactly their size; NULL on failure. */
static HGLOBAL png_global(const SnapImage *image, double scale)
{
    IWICImagingFactory *factory = NULL;
    IStream *stream = NULL;
    HGLOBAL out = NULL;
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                  (void **)&factory);
    if (SUCCEEDED(hr))
        hr = CreateStreamOnHGlobal(NULL, TRUE, &stream);
    if (SUCCEEDED(hr))
        hr = encode_png(factory, image, scale, stream);
    if (SUCCEEDED(hr)) {
        HGLOBAL mem = NULL;
        STATSTG stat;
        memset(&stat, 0, sizeof(stat));
        if (SUCCEEDED(GetHGlobalFromStream(stream, &mem)) && SUCCEEDED(IStream_Stat(stream, &stat, STATFLAG_NONAME)) &&
            stat.cbSize.QuadPart > 0 && stat.cbSize.QuadPart <= GlobalSize(mem)) {
            SIZE_T size = (SIZE_T)stat.cbSize.QuadPart;
            out = GlobalAlloc(GMEM_MOVEABLE, size);
            if (out) {
                void *dst = GlobalLock(out), *src = GlobalLock(mem);
                if (dst && src)
                    memcpy(dst, src, size);
                if (src) GlobalUnlock(mem);
                if (dst) GlobalUnlock(out);
                if (!dst || !src) {
                    GlobalFree(out);
                    out = NULL;
                }
            }
        }
    }
    if (stream) IStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    if (SUCCEEDED(init))
        CoUninitialize();
    return out;
}

/* Image formats only (no CF_HDROP for the saved file): with a file on the clipboard, browsers
 * and web pages paste the file, which most of them reject, instead of the picture. */
int snap_image_copy_to_clipboard(const SnapImage *image, double scale, const char *file_path)
{
    size_t size = snap_dib_size(image);
    HGLOBAL dib = NULL, png = NULL;
    UINT png_format = RegisterClipboardFormatW(L"PNG");
    HWND owner;
    int status = SNAP_ERR_IO;
    (void)file_path;

    if (!size)
        return SNAP_ERR_INVALID;
    dib = GlobalAlloc(GMEM_MOVEABLE, size);
    if (dib) {
        void *p = GlobalLock(dib);
        if (p) {
            snap_dib_build(image, p, size);
            GlobalUnlock(dib);
        } else {
            GlobalFree(dib);
            dib = NULL;
        }
    }
    if (png_format)
        png = png_global(image, scale);
    /* SetClipboardData needs an owner window, so a throwaway message-only one. */
    owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    if (dib && owner && OpenClipboard(owner)) {
        EmptyClipboard();
        /* PNG first (keeps the size and is what browsers read), then CF_DIB for everything else. */
        if (png && SetClipboardData(png_format, png))
            png = NULL;
        if (SetClipboardData(CF_DIB, dib)) {
            dib = NULL;
            status = SNAP_OK;
        }
        CloseClipboard();
    }
    if (owner)
        DestroyWindow(owner);
    if (dib) GlobalFree(dib);
    if (png) GlobalFree(png);
    return status;
}

/* Sizes a decoder or the clipboard may claim before any pixel buffer is allocated. */
static int size_ok(UINT w, UINT h)
{
    return w > 0 && h > 0 && w <= SNAP_OUTPUT_MAX_SIDE && h <= SNAP_OUTPUT_MAX_SIDE &&
           (double)w * (double)h <= SNAP_RECEIPT_MAX_PIXELS;
}

/* First frame of decoder as an opaque image (transparent parts over white, the paper colour);
 * *scale from the frame's DPI as on macOS (DPI / 72 within 1..8, else 1). */
static SnapImage *decode_frame(IWICImagingFactory *factory, IWICBitmapDecoder *decoder, double *scale)
{
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    SnapImage *image = NULL;
    UINT w = 0, h = 0;
    double dpi_x = 0, dpi_y = 0;
    HRESULT hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);

    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameDecode_GetSize(frame, &w, &h);
    if (SUCCEEDED(hr) && !size_ok(w, h))
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateFormatConverter(factory, &converter);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppPBGRA,
                                            WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr) && !(image = snap_dib_image_new(w, h)))
        hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_CopyPixels(converter, NULL, w * 4, w * h * 4, image->bgra);
    if (SUCCEEDED(hr)) {
        /* Premultiplied pixels over white. */
        uint8_t *p = image->bgra, *end = p + (size_t)w * h * 4;
        for (; p < end; p += 4) {
            uint8_t rest = (uint8_t)(255 - p[3]);
            if (rest) {
                p[0] = (uint8_t)(p[0] + rest);
                p[1] = (uint8_t)(p[1] + rest);
                p[2] = (uint8_t)(p[2] + rest);
                p[3] = 255;
            }
        }
        if (scale && SUCCEEDED(IWICBitmapFrameDecode_GetResolution(frame, &dpi_x, &dpi_y)) && dpi_x >= 72.0 &&
            dpi_x <= 72.0 * 8)
            *scale = dpi_x / 72.0;
    } else {
        snap_image_release(image);
        image = NULL;
    }
    if (converter) IWICFormatConverter_Release(converter);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    return image;
}

SnapImage *snap_image_read(const char *path, double *scale)
{
    wchar_t wpath[1100];
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    SnapImage *image = NULL;
    HRESULT init, hr;

    if (scale)
        *scale = 1.0;
    if (!wide(path, wpath, 1100))
        return NULL;
    init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&factory);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateDecoderFromFilename(factory, wpath, NULL, GENERIC_READ,
                                                          WICDecodeMetadataCacheOnDemand, &decoder);
    if (SUCCEEDED(hr))
        image = decode_frame(factory, decoder, scale);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (factory) IWICImagingFactory_Release(factory);
    if (SUCCEEDED(init))
        CoUninitialize();
    return image;
}

/* PNG bytes (borrowed, valid during the call) decoded with WIC. */
static SnapImage *decode_png_bytes(const void *bytes, size_t size, double *scale)
{
    IWICImagingFactory *factory = NULL;
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    SnapImage *image = NULL;
    HRESULT init, hr;

    if (!bytes || size == 0 || size > 0x7fffffffu)
        return NULL;
    init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&factory);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateStream(factory, &stream);
    if (SUCCEEDED(hr))
        hr = IWICStream_InitializeFromMemory(stream, (BYTE *)bytes, (DWORD)size);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateDecoderFromStream(factory, (IStream *)stream, NULL,
                                                        WICDecodeMetadataCacheOnDemand, &decoder);
    if (SUCCEEDED(hr))
        image = decode_frame(factory, decoder, scale);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    if (SUCCEEDED(init))
        CoUninitialize();
    return image;
}

/* A clipboard bitmap (Windows makes one from CF_DIB / CF_DIBV5) as an opaque image. */
static SnapImage *image_from_bitmap(HBITMAP bitmap)
{
    BITMAP info;
    BITMAPINFO bi;
    SnapImage *image;
    HDC screen;
    int lines;

    if (!bitmap || !GetObjectW(bitmap, sizeof(info), &info) || info.bmWidth <= 0 || info.bmHeight <= 0 ||
        !size_ok((UINT)info.bmWidth, (UINT)info.bmHeight))
        return NULL;
    image = snap_dib_image_new((uint32_t)info.bmWidth, (uint32_t)info.bmHeight);
    if (!image)
        return NULL;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = info.bmWidth;
    bi.bmiHeader.biHeight = -info.bmHeight;   /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    screen = GetDC(NULL);
    lines = GetDIBits(screen, bitmap, 0, (UINT)info.bmHeight, image->bgra, &bi, DIB_RGB_COLORS);
    ReleaseDC(NULL, screen);
    if (lines != info.bmHeight) {
        snap_image_release(image);
        return NULL;
    }
    for (size_t i = 3, n = (size_t)image->width * image->height * 4; i < n; i += 4)
        image->bgra[i] = 255;
    return image;
}

SnapImage *snap_image_from_clipboard(double *scale)
{
    UINT png_format = RegisterClipboardFormatW(L"PNG");
    SnapImage *image = NULL;
    int opened = 0;

    if (scale)
        *scale = 1.0;
    /* Another program may hold the clipboard for a moment (the one that just copied). */
    for (int attempt = 0; attempt < 10 && !(opened = OpenClipboard(NULL) != 0); attempt++)
        Sleep(20);
    if (!opened)
        return NULL;
    if (png_format && IsClipboardFormatAvailable(png_format)) {
        HANDLE data = GetClipboardData(png_format);
        const void *bytes = data ? GlobalLock(data) : NULL;
        if (bytes) {
            image = decode_png_bytes(bytes, GlobalSize(data), scale);
            GlobalUnlock(data);
        }
    }
    if (!image && (IsClipboardFormatAvailable(CF_DIB) || IsClipboardFormatAvailable(CF_BITMAP))) {
        if (scale)
            *scale = 1.0;
        image = image_from_bitmap((HBITMAP)GetClipboardData(CF_BITMAP));
    }
    CloseClipboard();
    return image;
}
