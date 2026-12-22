// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#define COBJMACROS
#include "clip_image_windows.h"
#include "clip_dib.h"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DECODED_BYTES (512ull * 1024ull * 1024ull)

typedef struct {
    IWICImagingFactory *factory;
    IWICStream *stream;
    IWICBitmapDecoder *decoder;
    IWICBitmapFrameDecode *frame;
} Source;

static void source_close(Source *s)
{
    if (s->frame)
        IWICBitmapFrameDecode_Release(s->frame);
    if (s->decoder)
        IWICBitmapDecoder_Release(s->decoder);
    if (s->stream)
        IWICStream_Release(s->stream);
    if (s->factory)
        IWICImagingFactory_Release(s->factory);
    memset(s, 0, sizeof(*s));
}

/* Opens the first frame of an encoded image held in memory. The bytes must outlive the source. */
static int source_open(Source *s, const void *data, size_t len)
{
    memset(s, 0, sizeof(*s));
    if (!data || len == 0 || len > 0x7fffffffu)
        return -1;
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                   (void **)&s->factory)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(s->factory, &s->stream)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(s->stream, (BYTE *)data, (DWORD)len)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(s->factory, (IStream *)s->stream, NULL,
                                                             WICDecodeMetadataCacheOnDemand, &s->decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(s->decoder, 0, &s->frame)))
        return 0;
    source_close(s);
    return -1;
}

int clip_image_png_size(const void *png, size_t len, uint32_t *width, uint32_t *height)
{
    Source s;
    UINT w = 0, h = 0;
    int rc = -1;

    if (source_open(&s, png, len) != 0)
        return -1;
    if (SUCCEEDED(IWICBitmapFrameDecode_GetSize(s.frame, &w, &h)) && w > 0 && h > 0) {
        *width = w;
        *height = h;
        rc = 0;
    }
    source_close(&s);
    return rc;
}

/* Writes one frame to a PNG in a growable memory stream. */
static HRESULT encode_png(Source *s, IStream *out, UINT w, UINT h)
{
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IWICBitmapSource *converted = NULL;
    WICPixelFormatGUID wanted, format;
    HRESULT hr;

    memset(&wanted, 0, sizeof(wanted));
    memset(&format, 0, sizeof(format));
    hr = IWICImagingFactory_CreateEncoder(s->factory, &GUID_ContainerFormatPng, NULL, &encoder);

    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_Initialize(encoder, out, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_Initialize(frame, NULL);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_SetSize(frame, w, h);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameDecode_GetPixelFormat(s->frame, &wanted);
    if (SUCCEEDED(hr)) {
        format = wanted;
        hr = IWICBitmapFrameEncode_SetPixelFormat(frame, &format);   /* may pick a close format */
    }
    if (SUCCEEDED(hr)) {
        if (IsEqualGUID(&format, &wanted)) {
            hr = IWICBitmapFrameEncode_WriteSource(frame, (IWICBitmapSource *)s->frame, NULL);
        } else {
            hr = WICConvertBitmapSource(&format, (IWICBitmapSource *)s->frame, &converted);
            if (SUCCEEDED(hr))
                hr = IWICBitmapFrameEncode_WriteSource(frame, converted, NULL);
        }
    }
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_Commit(frame);
    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_Commit(encoder);
    if (converted)
        IWICBitmapSource_Release(converted);
    if (frame)
        IWICBitmapFrameEncode_Release(frame);
    if (encoder)
        IWICBitmapEncoder_Release(encoder);
    return hr;
}

/* The room in front of a block's DIB is the .bmp file header. */
typedef char clip_image_dib_room_is_file_header[CLIP_IMAGE_DIB_ROOM == CLIP_DIB_FILE_HEADER_SIZE ? 1 : -1];

int clip_image_dib_to_png(const void *dib, size_t len, unsigned char *out, size_t cap, size_t *out_len,
                          uint32_t *width, uint32_t *height)
{
    ClipDibInfo info;
    unsigned char *block;
    int rc;

    /* Judged before anything is allocated: the size limits are clip_dib_inspect's. */
    if (!clip_dib_inspect((const unsigned char *)dib, len, &info))
        return -1;
    block = malloc(len + CLIP_IMAGE_DIB_ROOM);
    if (!block)
        return -1;
    memcpy(block + CLIP_IMAGE_DIB_ROOM, dib, len);
    rc = clip_image_dib_block_to_png(block, len, out, cap, out_len, width, height);
    free(block);
    return rc;
}

int clip_image_dib_block_to_png(unsigned char *block, size_t len, unsigned char *out, size_t cap, size_t *out_len,
                                uint32_t *width, uint32_t *height)
{
    ClipDibInfo info;
    Source s;
    IStream *stream = NULL;
    HGLOBAL mem = NULL;
    STATSTG stat;
    int rc = -1;

    if (!block || !clip_dib_inspect(block + CLIP_IMAGE_DIB_ROOM, len, &info))
        return -1;
    /* The decoder reads a .bmp stream: the file header, then the DIB as it is. */
    clip_dib_file_header(&info, len, block);
    if (source_open(&s, block, len + CLIP_DIB_FILE_HEADER_SIZE) != 0)
        return -1;
    memset(&stat, 0, sizeof(stat));
    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &stream)) &&
        SUCCEEDED(encode_png(&s, stream, info.width, info.height)) &&
        SUCCEEDED(IStream_Stat(stream, &stat, STATFLAG_NONAME)) &&
        stat.cbSize.QuadPart > 0 && stat.cbSize.QuadPart <= (ULONGLONG)cap &&
        SUCCEEDED(GetHGlobalFromStream(stream, &mem))) {
        const void *bytes = GlobalLock(mem);
        if (bytes) {
            memcpy(out, bytes, (size_t)stat.cbSize.QuadPart);
            GlobalUnlock(mem);
            *out_len = (size_t)stat.cbSize.QuadPart;
            *width = info.width;
            *height = info.height;
            rc = 0;
        }
    }
    if (stream)
        IStream_Release(stream);
    source_close(&s);
    return rc;
}

int clip_image_png_to_bgra(const void *png, size_t len, uint32_t max_width, uint32_t max_height,
                           int premultiplied, unsigned char **pixels, uint32_t *width, uint32_t *height)
{
    Source s;
    IWICBitmapScaler *scaler = NULL;
    IWICBitmapSource *converted = NULL, *input;
    UINT w = 0, h = 0, tw, th;
    unsigned char *buf = NULL;
    unsigned long long bytes;
    int rc = -1;

    *pixels = NULL;
    if (source_open(&s, png, len) != 0)
        return -1;
    if (FAILED(IWICBitmapFrameDecode_GetSize(s.frame, &w, &h)) || w == 0 || h == 0)
        goto done;
    tw = w;
    th = h;
    if (max_width > 0 && max_height > 0 && (w > max_width || h > max_height)) {
        /* Fit inside the box, keeping the aspect ratio. */
        if ((unsigned long long)w * max_height > (unsigned long long)h * max_width) {
            tw = max_width;
            th = (UINT)((unsigned long long)h * max_width / w);
        } else {
            th = max_height;
            tw = (UINT)((unsigned long long)w * max_height / h);
        }
        if (tw == 0)
            tw = 1;
        if (th == 0)
            th = 1;
    }
    input = (IWICBitmapSource *)s.frame;
    if (tw != w || th != h) {
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(s.factory, &scaler)) ||
            FAILED(IWICBitmapScaler_Initialize(scaler, input, tw, th, WICBitmapInterpolationModeFant)))
            goto done;
        input = (IWICBitmapSource *)scaler;
    }
    if (FAILED(WICConvertBitmapSource(premultiplied ? &GUID_WICPixelFormat32bppPBGRA : &GUID_WICPixelFormat32bppBGRA,
                                      input, &converted)))
        goto done;
    bytes = (unsigned long long)tw * th * 4u;
    if (bytes > MAX_DECODED_BYTES || tw > 0x1fffffffu)
        goto done;
    buf = malloc((size_t)bytes);
    if (!buf || FAILED(IWICBitmapSource_CopyPixels(converted, NULL, tw * 4u, (UINT)bytes, buf)))
        goto done;
    *pixels = buf;
    *width = tw;
    *height = th;
    buf = NULL;
    rc = 0;
done:
    free(buf);
    if (converted)
        IWICBitmapSource_Release(converted);
    if (scaler)
        IWICBitmapScaler_Release(scaler);
    source_close(&s);
    return rc;
}

void clip_image_free(unsigned char *pixels)
{
    free(pixels);
}
