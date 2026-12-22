// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "RecRecorder.h"

#include <windows.h>

#include <audioclient.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmdeviceapi.h>

#include <cstring>
#include <memory>

extern "C" {
#include "rec_audio.h"
#include "rec_budget.h"
#include "rec_size.h"
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace tmt {
namespace {

const LONGLONG kHundredNs = 10000000LL;
const DWORD kStartTimeoutMs = 10000;   // the UI thread waits this long for the encoder
// Frame samples are recycled once the sink writer and the encoder have let go of them; an
// encoder that holds more than this many frames drops the extra ones instead of queuing.
const int kMaxSamples = 6;
const UINT32 kMinFps = 5, kMaxFps = 60;
// How often the worker tries again to duplicate the desktop after it was lost (a display mode
// change, the secure desktop) or the followed window moved to another monitor.
const LONGLONG kDuplicationRetrySeconds = 2;

// Audio: both sources are captured as 48 kHz 16-bit stereo (Windows converts from the device
// format), mixed into one AAC track.
const UINT32 kAudioBitrate = 160000;
const UINT32 kAudioQueueFrames = REC_AUDIO_RATE * 2;        // per source
const REFERENCE_TIME kAudioDeviceBuffer = kHundredNs;       // 1 s: the worker polls every frame
const UINT32 kAudioChunkFrames = REC_AUDIO_RATE / 10;       // one encoder sample
const DWORD kAudioChunkBytes = kAudioChunkFrames * REC_AUDIO_CHANNELS * sizeof(int16_t);
// The mixer runs this far behind the clock so every packet of that moment has arrived.
const int64_t kAudioLatencyFrames = REC_AUDIO_RATE / 5;
const int kAudioSlots = 16;

template <class T> void SafeRelease(T *&p)
{
    if (p) {
        p->Release();
        p = nullptr;
    }
}

bool IsEncoderMissing(HRESULT hr)
{
    return hr == MF_E_TOPO_CODEC_NOT_FOUND || hr == MF_E_INVALIDMEDIATYPE || hr == MF_E_NOT_FOUND ||
           hr == MF_E_TRANSFORM_TYPE_NOT_SET || hr == MF_E_UNSUPPORTED_D3D_TYPE;
}

// Output (H.264 / HEVC) and input (RGB32, top-down) types for one frame size.
HRESULT MakeType(IMFMediaType **out, const GUID &subtype, UINT32 width, UINT32 height, UINT32 fps, bool input)
{
    IMFMediaType *type = nullptr;
    HRESULT hr = MFCreateMediaType(&type);
    if (FAILED(hr))
        return hr;
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, subtype);
    type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(type, MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    if (input)
        type->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4);   // positive: rows run top-down like the DIB
    else
        type->SetUINT32(MF_MT_AVG_BITRATE, rec_video_bitrate(width, height, fps));
    *out = type;
    return S_OK;
}

// The AAC output type and the PCM type the mixer feeds.
HRESULT MakeAudioType(IMFMediaType **out, bool input)
{
    IMFMediaType *type = nullptr;
    HRESULT hr = MFCreateMediaType(&type);
    if (FAILED(hr))
        return hr;
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    type->SetGUID(MF_MT_SUBTYPE, input ? MFAudioFormat_PCM : MFAudioFormat_AAC);
    type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, REC_AUDIO_RATE);
    type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, REC_AUDIO_CHANNELS);
    if (input) {
        const UINT32 block = REC_AUDIO_CHANNELS * sizeof(int16_t);
        type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, block);
        type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, block * REC_AUDIO_RATE);
        type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    } else {
        type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioBitrate / 8);
        type->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);   // raw AAC, as MP4 stores it
    }
    *out = type;
    return S_OK;
}

// Opens a sink writer on `path` with one video stream in `subtype` and, when `audio`, one AAC
// stream. Returns kNone with *out and the stream indices set, or the error with *out null.
int OpenWriter(const std::wstring &path, const GUID &subtype, const RecSize &size, UINT32 fps, bool audio,
               IMFSinkWriter **out, DWORD *video_stream, DWORD *audio_stream)
{
    *out = nullptr;
    bool hevc = subtype == MFVideoFormat_HEVC;
    IMFSinkWriter *writer = nullptr;
    IMFAttributes *attrs = nullptr;
    if (SUCCEEDED(MFCreateAttributes(&attrs, 2))) {
        attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        if (hevc)   // most HEVC encoders are GPU ones, which the sink writer skips by default
            attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }
    HRESULT hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, attrs, &writer);
    SafeRelease(attrs);
    if (FAILED(hr))
        return RecRecorder::kFailed;
    IMFMediaType *out_type = nullptr, *in_type = nullptr;
    hr = MakeType(&out_type, subtype, size.width, size.height, fps, false);
    if (SUCCEEDED(hr))
        hr = writer->AddStream(out_type, video_stream);
    SafeRelease(out_type);
    if (SUCCEEDED(hr)) {
        hr = MakeType(&in_type, MFVideoFormat_RGB32, size.width, size.height, fps, true);
        if (SUCCEEDED(hr))
            hr = writer->SetInputMediaType(*video_stream, in_type, nullptr);
        SafeRelease(in_type);
    }
    if (SUCCEEDED(hr) && audio) {
        hr = MakeAudioType(&out_type, false);
        if (SUCCEEDED(hr))
            hr = writer->AddStream(out_type, audio_stream);
        SafeRelease(out_type);
        if (SUCCEEDED(hr)) {
            hr = MakeAudioType(&in_type, true);
            if (SUCCEEDED(hr))
                hr = writer->SetInputMediaType(*audio_stream, in_type, nullptr);
            SafeRelease(in_type);
        }
    }
    if (SUCCEEDED(hr))
        hr = writer->BeginWriting();
    if (FAILED(hr)) {
        SafeRelease(writer);
        return IsEncoderMissing(hr) ? RecRecorder::kNoEncoder : RecRecorder::kFailed;
    }
    *out = writer;
    return RecRecorder::kNone;
}

// True when only the caller holds `p` (plus `extra` known holders). Release() returns the new
// count; nothing else in this process takes references to our pooled objects except the
// sink writer chain, so the count is stable when it reads as free.
bool OnlyOwner(IUnknown *p, ULONG extra)
{
    p->AddRef();
    return p->Release() == 1 + extra;
}

struct FrameSlot {
    IMFSample *sample = nullptr;
    IMFMediaBuffer *buffer = nullptr;   // also held by `sample`
};

HRESULT MakeSlot(FrameSlot &slot, DWORD bytes)
{
    HRESULT hr = MFCreateMemoryBuffer(bytes, &slot.buffer);
    if (SUCCEEDED(hr))
        hr = MFCreateSample(&slot.sample);
    if (SUCCEEDED(hr))
        hr = slot.sample->AddBuffer(slot.buffer);
    if (FAILED(hr)) {
        SafeRelease(slot.sample);
        SafeRelease(slot.buffer);
    }
    return hr;
}

// A slot of `slots` the pipeline has released, a new one while the pool is not full, else
// nullptr. *hr is the failure of creating a new one.
FrameSlot *TakeSlot(FrameSlot *slots, int capacity, int *count, int *next, DWORD bytes, HRESULT *hr)
{
    *hr = S_OK;
    for (int i = 0; i < *count; i++) {
        FrameSlot &s = slots[(*next + i) % *count];
        if (OnlyOwner(s.sample, 0) && OnlyOwner(s.buffer, 1)) {
            *next = static_cast<int>(&s - slots + 1) % *count;
            return &s;
        }
    }
    if (*count >= capacity)
        return nullptr;
    FrameSlot &s = slots[*count];
    *hr = MakeSlot(s, bytes);
    if (FAILED(*hr))
        return nullptr;
    (*count)++;
    return &s;
}

void FillAudioFormat(WAVEFORMATEX *format)
{
    *format = {};
    format->wFormatTag = WAVE_FORMAT_PCM;
    format->nChannels = static_cast<WORD>(REC_AUDIO_CHANNELS);
    format->nSamplesPerSec = REC_AUDIO_RATE;
    format->wBitsPerSample = 16;
    format->nBlockAlign = static_cast<WORD>(REC_AUDIO_CHANNELS * sizeof(int16_t));
    format->nAvgBytesPerSec = format->nSamplesPerSec * format->nBlockAlign;
}

// An audio client on the default output (loopback: what the PC plays) or input device, set up
// to deliver 48 kHz 16-bit stereo whatever the device runs at.
HRESULT OpenAudioClient(bool loopback, IAudioClient **out)
{
    *out = nullptr;
    IMMDeviceEnumerator *enumerator = nullptr;
    IMMDevice *device = nullptr;
    IAudioClient *client = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (SUCCEEDED(hr))
        hr = enumerator->GetDefaultAudioEndpoint(loopback ? eRender : eCapture, eConsole, &device);
    if (SUCCEEDED(hr))
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(&client));
    if (SUCCEEDED(hr)) {
        WAVEFORMATEX format;
        FillAudioFormat(&format);
        DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (loopback)
            flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, kAudioDeviceBuffer, 0, &format, nullptr);
    }
    SafeRelease(device);
    SafeRelease(enumerator);
    if (FAILED(hr)) {
        SafeRelease(client);
        return hr;
    }
    *out = client;
    return S_OK;
}

struct AudioSource {
    IAudioClient *client = nullptr;
    IAudioCaptureClient *capture = nullptr;
    std::unique_ptr<int16_t[]> storage;
    RecAudioFifo fifo = {};
    bool active = false;

    bool Open(bool loopback)
    {
        storage.reset(new (std::nothrow) int16_t[static_cast<size_t>(kAudioQueueFrames) * REC_AUDIO_CHANNELS]);
        if (!storage)
            return false;
        rec_audio_fifo_init(&fifo, storage.get(), kAudioQueueFrames);
        HRESULT hr = OpenAudioClient(loopback, &client);
        if (SUCCEEDED(hr))
            hr = client->GetService(IID_PPV_ARGS(&capture));
        active = SUCCEEDED(hr);
        if (!active)
            Close();
        return active;
    }

    void Close()
    {
        if (client && active)
            client->Stop();
        SafeRelease(capture);
        SafeRelease(client);
        active = false;
    }

    // Queues every packet the device has ready at the position it was captured. `start_hns` is
    // the recording start and `now_frames` the current time, both on the QPC clock. A device
    // that went away turns the source off (the track continues with silence).
    void Drain(LONGLONG start_hns, int64_t now_frames)
    {
        while (active) {
            UINT32 waiting = 0;
            BYTE *data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 captured_hns = 0;
            HRESULT hr = capture->GetNextPacketSize(&waiting);
            if (SUCCEEDED(hr) && waiting == 0)
                return;
            if (SUCCEEDED(hr))
                hr = capture->GetBuffer(&data, &frames, &flags, nullptr, &captured_hns);
            if (FAILED(hr)) {
                Close();
                return;
            }
            if (hr == AUDCLNT_S_BUFFER_EMPTY || frames == 0) {
                capture->ReleaseBuffer(0);
                return;
            }
            // The device's capture time places the packet; without a usable one it follows
            // what is queued, or sits just before now after a silence.
            int64_t arrival = now_frames - static_cast<int64_t>(frames);
            int64_t end = static_cast<int64_t>(rec_audio_fifo_end(&fifo));
            int64_t pos = end > arrival - static_cast<int64_t>(REC_AUDIO_RATE) ? end : arrival;
            if (captured_hns != 0 && !(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)) {
                int64_t stamped =
                    rec_audio_frames_from_ticks(static_cast<LONGLONG>(captured_hns) - start_hns, kHundredNs);
                int64_t off = stamped - arrival;
                if (off > -2 * static_cast<int64_t>(REC_AUDIO_RATE) && off < static_cast<int64_t>(REC_AUDIO_RATE))
                    pos = stamped;
            }
            rec_audio_fifo_push(&fifo, (flags & AUDCLNT_BUFFERFLAGS_SILENT) ? nullptr
                                                                            : reinterpret_cast<const int16_t *>(data),
                                frames, pos);
            capture->ReleaseBuffer(frames);
        }
    }
};

// The recording's one audio track: up to two sources and the samples that carry their mix.
struct AudioTrack {
    AudioSource system, mic;
    FrameSlot slots[kAudioSlots];
    int slot_count = 0, next_slot = 0;
    DWORD stream = 0;
    int64_t pos = 0;   // timeline frames written so far
    bool enabled = false;

    void Start()
    {
        for (AudioSource *s : { &system, &mic }) {
            if (s->active && FAILED(s->client->Start()))
                s->Close();
        }
    }

    // Reads the devices and writes the mix up to `now_frames - latency`.
    HRESULT Pump(IMFSinkWriter *writer, LONGLONG start_hns, int64_t now_frames, int64_t latency)
    {
        system.Drain(start_hns, now_frames);
        mic.Drain(start_hns, now_frames);
        RecAudioFifo *sources[2] = { system.active || system.fifo.count ? &system.fifo : nullptr,
                                     mic.active || mic.fifo.count ? &mic.fifo : nullptr };
        int64_t target = now_frames - latency;
        while (pos < target) {
            UINT32 n = target - pos > static_cast<int64_t>(kAudioChunkFrames) ? kAudioChunkFrames
                                                                               : static_cast<UINT32>(target - pos);
            HRESULT hr = S_OK;
            FrameSlot extra;   // used only when the encoder holds the whole pool
            FrameSlot *slot = TakeSlot(slots, kAudioSlots, &slot_count, &next_slot, kAudioChunkBytes, &hr);
            if (SUCCEEDED(hr) && !slot) {
                hr = MakeSlot(extra, kAudioChunkBytes);
                slot = &extra;
            }
            BYTE *dst = nullptr;
            if (SUCCEEDED(hr))
                hr = slot->buffer->Lock(&dst, nullptr, nullptr);
            if (SUCCEEDED(hr)) {
                rec_audio_mix(sources, 2, static_cast<uint64_t>(pos), reinterpret_cast<int16_t *>(dst), n);
                slot->buffer->Unlock();
                hr = slot->buffer->SetCurrentLength(n * REC_AUDIO_CHANNELS * sizeof(int16_t));
            }
            if (SUCCEEDED(hr)) {
                slot->sample->DeleteAllItems();
                hr = slot->sample->SetSampleTime(pos * kHundredNs / REC_AUDIO_RATE);
            }
            if (SUCCEEDED(hr))
                hr = slot->sample->SetSampleDuration(static_cast<LONGLONG>(n) * kHundredNs / REC_AUDIO_RATE);
            if (SUCCEEDED(hr))
                hr = writer->WriteSample(stream, slot->sample);
            SafeRelease(extra.sample);
            SafeRelease(extra.buffer);
            if (FAILED(hr))
                return hr;
            pos += n;
        }
        return S_OK;
    }

    void Close()
    {
        system.Close();
        mic.Close();
        for (int i = 0; i < slot_count; i++) {
            SafeRelease(slots[i].sample);
            SafeRelease(slots[i].buffer);
        }
        slot_count = 0;
    }
};

bool FrameOf(HWND window, RECT *frame)
{
    if (!window || !IsWindow(window))
        return false;
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, frame, sizeof(*frame))) &&
        !GetWindowRect(window, frame))
        return false;
    return frame->right > frame->left && frame->bottom > frame->top;
}

// Draws the pointer into `dc`, whose pixels show the screen from (left, top) scaled by
// out/src. The hot spot is looked up only when the cursor shape changes.
struct CursorPainter {
    HCURSOR shape = nullptr;
    int hot_x = 0, hot_y = 0;

    void Draw(HDC dc, int left, int top, int src_w, int src_h, int out_w, int out_h)
    {
        CURSORINFO info = {};
        info.cbSize = sizeof(info);
        if (!GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING) || !info.hCursor)
            return;
        if (info.hCursor != shape) {
            ICONINFO icon = {};
            hot_x = hot_y = 0;
            if (GetIconInfo(info.hCursor, &icon)) {
                hot_x = static_cast<int>(icon.xHotspot);
                hot_y = static_cast<int>(icon.yHotspot);
                if (icon.hbmMask)
                    DeleteObject(icon.hbmMask);
                if (icon.hbmColor)
                    DeleteObject(icon.hbmColor);
            }
            shape = info.hCursor;
        }
        int x = info.ptScreenPos.x - left, y = info.ptScreenPos.y - top;
        if (x < -64 || y < -64 || x > src_w + 64 || y > src_h + 64)
            return;
        if (src_w != out_w || src_h != out_h) {
            x = MulDiv(x, out_w, src_w);
            y = MulDiv(y, out_h, src_h);
        }
        DrawIconEx(dc, x - hot_x, y - hot_y, info.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
    }
};

// Reads the desktop picture of one monitor through DXGI Desktop Duplication: the compositor
// hands over the frame it already has on the GPU, which costs a few milliseconds where a GDI
// BitBlt of the screen takes about 50 ms at 1920 x 1080 (a ceiling of 20 frames a second).
// It serves a rectangle that lies on one unrotated monitor; anything else, and every failure,
// leaves the caller on BitBlt. The last picture is kept in a staging texture, so a frame with
// no screen change costs one map and one copy, and nothing is allocated per frame. Windows
// kept out of captures (the recording frame, Wave's badge) are left out here as well. The
// pointer is not part of the picture: the caller draws it.
struct ScreenDuplicator {
    ID3D11Device *device = nullptr;
    ID3D11DeviceContext *context = nullptr;
    IDXGIOutputDuplication *duplication = nullptr;
    ID3D11Texture2D *staging = nullptr;
    RECT desktop = {};        // the monitor, in virtual-screen pixels
    bool has_image = false;   // `staging` holds a desktop picture
    bool lost = false;        // it worked and then failed: worth opening again

    bool IsOpen() const { return duplication != nullptr; }

    bool Covers(int x, int y, int width, int height) const
    {
        return IsOpen() && x >= desktop.left && y >= desktop.top && x + width <= desktop.right &&
               y + height <= desktop.bottom;
    }

    void Close()
    {
        SafeRelease(staging);
        SafeRelease(duplication);
        SafeRelease(context);
        SafeRelease(device);
        has_image = false;
    }

    // Duplicates the monitor that holds the whole rectangle. False when there is none, it is
    // rotated, or the system refuses (the caller then records with BitBlt).
    bool Open(int x, int y, int width, int height)
    {
        Close();
        IDXGIFactory1 *factory = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
            return false;
        IDXGIAdapter1 *adapter = nullptr;
        for (UINT a = 0; !duplication && factory->EnumAdapters1(a, &adapter) == S_OK; a++) {
            IDXGIOutput *output = nullptr;
            for (UINT o = 0; !duplication && adapter->EnumOutputs(o, &output) == S_OK; o++) {
                DXGI_OUTPUT_DESC desc = {};
                const RECT &area = desc.DesktopCoordinates;
                if (SUCCEEDED(output->GetDesc(&desc)) && desc.AttachedToDesktop && x >= area.left && y >= area.top &&
                    x + width <= area.right && y + height <= area.bottom)
                    OpenOutput(adapter, output, area);
                SafeRelease(output);
            }
            SafeRelease(adapter);
        }
        SafeRelease(factory);
        // `lost` survives a failed reopen (a UAC prompt, a mode change still in progress), so the
        // caller's periodic retry keeps trying instead of staying on BitBlt for good.
        if (IsOpen())
            lost = false;
        return IsOpen();
    }

    // Copies the rectangle (which Covers() accepted) into `dst`: top-down 32-bit rows of
    // `width` pixels. False when no picture is available; the duplication is then closed if it
    // was lost.
    bool Grab(int x, int y, int width, int height, unsigned char *dst)
    {
        if (!IsOpen())
            return false;
        DXGI_OUTDUPL_FRAME_INFO info = {};
        IDXGIResource *resource = nullptr;
        HRESULT hr = duplication->AcquireNextFrame(0, &info, &resource);
        if (SUCCEEDED(hr)) {
            // Keep the frame for as short as possible: copy it on the GPU and give it back.
            ID3D11Texture2D *texture = nullptr;
            if (resource && SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) {
                context->CopyResource(staging, texture);
                has_image = true;
            }
            SafeRelease(texture);
            SafeRelease(resource);
            duplication->ReleaseFrame();
        } else if (hr != DXGI_ERROR_WAIT_TIMEOUT) {   // a timeout: the screen did not change
            Close();
            lost = true;
            return false;
        }
        if (!has_image)
            return false;
        D3D11_MAPPED_SUBRESOURCE map = {};
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &map)) || !map.pData) {
            Close();
            lost = true;
            return false;
        }
        const size_t row_bytes = static_cast<size_t>(width) * 4;
        const unsigned char *src = static_cast<const unsigned char *>(map.pData) +
                                   static_cast<size_t>(y - desktop.top) * map.RowPitch +
                                   static_cast<size_t>(x - desktop.left) * 4;
        for (int row = 0; row < height; row++, src += map.RowPitch, dst += row_bytes)
            std::memcpy(dst, src, row_bytes);
        context->Unmap(staging, 0);
        return true;
    }

private:
    void OpenOutput(IDXGIAdapter1 *adapter, IDXGIOutput *output, const RECT &area)
    {
        static const D3D_FEATURE_LEVEL kLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                                     D3D_FEATURE_LEVEL_10_0 };
        IDXGIOutput1 *output1 = nullptr;
        // The device must live on the adapter that drives this monitor.
        HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, kLevels,
                                       static_cast<UINT>(sizeof(kLevels) / sizeof(kLevels[0])), D3D11_SDK_VERSION,
                                       &device, nullptr, &context);
        if (SUCCEEDED(hr))
            hr = output->QueryInterface(IID_PPV_ARGS(&output1));
        if (SUCCEEDED(hr))
            hr = output1->DuplicateOutput(device, &duplication);
        SafeRelease(output1);
        DXGI_OUTDUPL_DESC desc = {};
        if (SUCCEEDED(hr)) {
            duplication->GetDesc(&desc);
            // A rotated monitor hands over its picture unrotated: leave that to BitBlt.
            const bool upright = desc.Rotation == DXGI_MODE_ROTATION_IDENTITY ||
                                 desc.Rotation == DXGI_MODE_ROTATION_UNSPECIFIED;
            if (!upright || static_cast<LONG>(desc.ModeDesc.Width) != area.right - area.left ||
                static_cast<LONG>(desc.ModeDesc.Height) != area.bottom - area.top)
                hr = E_FAIL;
        }
        if (SUCCEEDED(hr)) {
            D3D11_TEXTURE2D_DESC texture = {};
            texture.Width = desc.ModeDesc.Width;
            texture.Height = desc.ModeDesc.Height;
            texture.MipLevels = 1;
            texture.ArraySize = 1;
            texture.Format = DXGI_FORMAT_B8G8R8A8_UNORM;   // what DuplicateOutput always delivers
            texture.SampleDesc.Count = 1;
            texture.Usage = D3D11_USAGE_STAGING;
            texture.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            hr = device->CreateTexture2D(&texture, nullptr, &staging);
        }
        if (FAILED(hr)) {
            Close();
            return;
        }
        desktop = area;
    }
};

} // namespace

bool RecRecorder::HevcAvailable()
{
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
        return false;
    MFT_REGISTER_TYPE_INFO info = { MFMediaType_Video, MFVideoFormat_HEVC };
    IMFActivate **list = nullptr;
    UINT32 count = 0;
    HRESULT hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER,
                           MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE |
                               MFT_ENUM_FLAG_SORTANDFILTER,
                           nullptr, &info, &list, &count);
    if (SUCCEEDED(hr) && list) {
        for (UINT32 i = 0; i < count; i++)
            list[i]->Release();
        CoTaskMemFree(list);
    }
    MFShutdown();
    return SUCCEEDED(hr) && count > 0;
}

bool RecRecorder::MicrophoneAvailable()
{
    IAudioClient *client = nullptr;
    bool ok = SUCCEEDED(OpenAudioClient(false, &client));
    SafeRelease(client);
    return ok;
}

bool RecRecorder::WindowFrame(void *window, int *x, int *y, int *width, int *height)
{
    RECT frame = {};
    if (!FrameOf(static_cast<HWND>(window), &frame))
        return false;
    *x = frame.left;
    *y = frame.top;
    *width = frame.right - frame.left;
    *height = frame.bottom - frame.top;
    return true;
}

void RecRecorder::CloseReady()
{
    if (ready_) {
        CloseHandle(static_cast<HANDLE>(ready_));
        ready_ = nullptr;
    }
}

RecRecorder::Error RecRecorder::Start(const RecOptions &options)
{
    if (worker_.joinable()) {
        if (Running())   // a timed-out start is still winding down
            return kFailed;
        worker_.join();
    }
    CloseReady();
    stop_.store(false);
    abandoned_.store(false);
    saved_.store(false);
    system_active_.store(false);
    mic_active_.store(false);
    bits_per_second_.store(0);
    frames_.store(0);
    error_.store(kNone);
    init_error_ = kNone;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ready)
        return kFailed;
    ready_ = ready;
    running_.store(true, std::memory_order_release);
    try {
        worker_ = std::thread(&RecRecorder::Run, this, options);
    } catch (...) {
        running_.store(false);
        CloseReady();
        return kFailed;
    }
    // The worker signals once the encoder is open (or failed). Bounded: a stuck driver must not
    // freeze the tray; the worker then stops on its own and the event stays open until joined.
    if (WaitForSingleObject(ready, kStartTimeoutMs) != WAIT_OBJECT_0) {
        abandoned_.store(true);
        stop_.store(true);
        return kTimeout;
    }
    CloseReady();
    if (init_error_ != kNone) {
        worker_.join();
        error_.store(kNone);
        return static_cast<Error>(init_error_);
    }
    return kNone;
}

RecRecorder::Error RecRecorder::Stop()
{
    stop_.store(true);
    if (worker_.joinable()) {
        if (abandoned_.load()) {
            // A start that timed out: the worker may be stuck in a driver call that never
            // returns. Give it a moment, then let it go rather than hang quit/logoff with the
            // tray icon still up. Its event handle is left open on purpose (it may still signal
            // it); the process is about to exit, which ends the thread.
            for (int i = 0; i < 30 && Running(); i++)
                Sleep(100);
            if (Running()) {
                worker_.detach();
                ready_ = nullptr;
                return ErrorCode();
            }
        }
        worker_.join();
    }
    CloseReady();
    return ErrorCode();
}

void RecRecorder::Run(RecOptions options)
{
    HANDLE ready = static_cast<HANDLE>(ready_);
    bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    bool mf = false;
    IMFSinkWriter *writer = nullptr;
    DWORD video_stream = 0;
    HDC screen = nullptr, mem = nullptr, grab_dc = nullptr;
    HBITMAP dib = nullptr, old_bitmap = nullptr, grab_dib = nullptr, old_grab_bitmap = nullptr;
    HANDLE timer = nullptr;
    unsigned char *pixels = nullptr;
    unsigned char *grab_pixels = nullptr;   // where the duplicated desktop rows go
    ScreenDuplicator duplicator;
    FrameSlot slots[kMaxSamples];
    int slot_count = 0, next_slot = 0;
    std::unique_ptr<AudioTrack> audio(new (std::nothrow) AudioTrack);
    const HWND follow = static_cast<HWND>(options.window);
    const UINT32 fps = options.fps < kMinFps ? kMinFps : options.fps > kMaxFps ? kMaxFps : options.fps;
    int src_x = options.x, src_y = options.y;
    const int src_w = options.width, src_h = options.height;
    uint32_t src_uw = static_cast<uint32_t>(src_w > 0 ? src_w : 0), src_uh = static_cast<uint32_t>(src_h > 0 ? src_h : 0);
    RecSize size = rec_fit_size(src_uw, src_uh, options.hevc ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
    int fail = kNone;

    do {
        if (size.width == 0 || size.height == 0 || !com) {
            fail = kFailed;
            break;
        }
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
            fail = kFailed;
            break;
        }
        mf = true;

        // Sound is optional: a device that cannot be opened is left out, and a PC without an
        // AAC encoder records video only.
        if (audio) {
            if (options.system_audio)
                audio->system.Open(true);
            if (options.microphone)
                audio->mic.Open(false);
            audio->enabled = audio->system.active || audio->mic.active;
        }
        for (int attempt = 0; attempt < 4 && !writer; attempt++) {
            bool with_audio = attempt < 2, hevc = (attempt % 2) == 0;
            if ((with_audio && !(audio && audio->enabled)) || (hevc && !options.hevc))
                continue;
            // A HEVC encoder that would not take this stream: record H.264 instead.
            RecSize fit = rec_fit_size(src_uw, src_uh, hevc ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
            DWORD audio_stream = 0;
            fail = OpenWriter(options.path, hevc ? MFVideoFormat_HEVC : MFVideoFormat_H264, fit, fps, with_audio,
                              &writer, &video_stream, &audio_stream);
            if (fail != kNone)
                continue;
            size = fit;
            if (audio) {
                audio->stream = audio_stream;
                if (!with_audio) {
                    audio->Close();
                    audio->enabled = false;
                }
            }
        }
        if (!writer) {
            if (fail == kNone)
                fail = kFailed;
            break;
        }
        fail = kNone;

        // One reusable top-down 32-bit DIB: the frame buffer for the whole recording.
        screen = GetDC(nullptr);
        mem = screen ? CreateCompatibleDC(screen) : nullptr;
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = static_cast<LONG>(size.width);
        bmi.bmiHeader.biHeight = -static_cast<LONG>(size.height);
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        if (mem)
            dib = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) {
            fail = kFailed;
            break;
        }
        pixels = static_cast<unsigned char *>(bits);
        old_bitmap = static_cast<HBITMAP>(SelectObject(mem, dib));
        SetStretchBltMode(mem, HALFTONE);
        // The fast path copies desktop rows straight into the frame buffer; a source that is
        // scaled down goes through a second DIB of the source size first. Without it (or
        // without Desktop Duplication) the loop uses BitBlt from the screen.
        if (static_cast<uint32_t>(src_w) == size.width && static_cast<uint32_t>(src_h) == size.height) {
            grab_pixels = pixels;
        } else {
            bmi.bmiHeader.biWidth = src_w;
            bmi.bmiHeader.biHeight = -src_h;
            void *grab_bits = nullptr;
            grab_dc = CreateCompatibleDC(screen);
            if (grab_dc)
                grab_dib = CreateDIBSection(grab_dc, &bmi, DIB_RGB_COLORS, &grab_bits, nullptr, 0);
            if (grab_dib && grab_bits) {
                old_grab_bitmap = static_cast<HBITMAP>(SelectObject(grab_dc, grab_dib));
                grab_pixels = static_cast<unsigned char *>(grab_bits);
            }
        }
        if (grab_pixels)
            duplicator.Open(src_x, src_y, src_w, src_h);
        // Sleep() wakes on the 15.6 ms system tick, too coarse for 60 fps.
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    } while (false);

    const bool with_sound = fail == kNone && audio && audio->enabled;
    if (fail == kNone) {
        system_active_.store(with_sound && audio->system.active, std::memory_order_release);
        mic_active_.store(with_sound && audio->mic.active, std::memory_order_release);
        bits_per_second_.store(rec_video_bitrate(size.width, size.height, fps) + (with_sound ? kAudioBitrate : 0),
                               std::memory_order_release);
    }
    init_error_ = fail;
    SetEvent(ready);   // Start() reads init_error_ after this and, on failure, joins us

    const int out_w = static_cast<int>(size.width), out_h = static_cast<int>(size.height);
    const DWORD frame_bytes = size.width * 4 * size.height;
    if (fail == kNone) {
        LARGE_INTEGER freq, start, now;
        QueryPerformanceFrequency(&freq);
        if (with_sound)
            audio->Start();
        QueryPerformanceCounter(&start);
        // The capture clients stamp packets with the same counter, in 100 ns units.
        const LONGLONG start_hns =
            start.QuadPart / freq.QuadPart * kHundredNs + start.QuadPart % freq.QuadPart * kHundredNs / freq.QuadPart;
        CursorPainter cursor;
        LONGLONG last_ts = -1;
        const LONGLONG frame_ticks = freq.QuadPart / fps;
        LONGLONG next = 0;   // QPC ticks since `start` at which the next frame is due
        LONGLONG elapsed = 0;
        LONGLONG duplication_retry = 0;   // QPC ticks since `start` before which it is not reopened
        bool write_failed = false;
        while (!stop_.load(std::memory_order_relaxed)) {
            QueryPerformanceCounter(&now);
            elapsed = now.QuadPart - start.QuadPart;
            if (elapsed < next) {
                LONGLONG wait_hns = (next - elapsed) * kHundredNs / freq.QuadPart;
                LARGE_INTEGER due;
                due.QuadPart = -wait_hns;
                if (timer && wait_hns > 0 && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
                    WaitForSingleObject(timer, 200);
                else
                    Sleep(wait_hns > 20000 ? static_cast<DWORD>(wait_hns / 10000 - 1) : 0);
                continue;
            }
            next += frame_ticks;
            if (next < elapsed)   // fell behind: do not burst to catch up
                next = elapsed + frame_ticks;

            if (with_sound &&
                FAILED(audio->Pump(writer, start_hns, rec_audio_frames_from_ticks(elapsed, freq.QuadPart),
                                   kAudioLatencyFrames))) {
                write_failed = true;
                break;
            }

            // A followed window moves the rectangle; the frame size stays the one it started with.
            int live_w = src_w, live_h = src_h;
            bool skip_blit = false;
            if (follow) {
                RECT frame = {};
                if (!IsWindow(follow))
                    break;   // the window closed: the recording ends here
                if (IsIconic(follow) || !FrameOf(follow, &frame)) {
                    skip_blit = true;   // minimized: repeat the last picture
                } else {
                    src_x = frame.left;
                    src_y = frame.top;
                    live_w = frame.right - frame.left < src_w ? frame.right - frame.left : src_w;
                    live_h = frame.bottom - frame.top < src_h ? frame.bottom - frame.top : src_h;
                }
            }
            if (!skip_blit) {
                // Lost, or the followed window is on another monitor now: try again now and then.
                if (grab_pixels && elapsed >= duplication_retry && !duplicator.Covers(src_x, src_y, src_w, src_h) &&
                    (duplicator.lost || follow)) {
                    duplication_retry = elapsed + kDuplicationRetrySeconds * freq.QuadPart;
                    duplicator.Open(src_x, src_y, src_w, src_h);
                }
                if (duplicator.Covers(src_x, src_y, src_w, src_h) &&
                    duplicator.Grab(src_x, src_y, src_w, src_h, grab_pixels)) {
                    if (grab_dc)
                        StretchBlt(mem, 0, 0, out_w, out_h, grab_dc, 0, 0, src_w, src_h, SRCCOPY);
                } else if (src_w == out_w && src_h == out_h) {
                    BitBlt(mem, 0, 0, src_w, src_h, screen, src_x, src_y, SRCCOPY | CAPTUREBLT);
                } else {
                    StretchBlt(mem, 0, 0, out_w, out_h, screen, src_x, src_y, src_w, src_h, SRCCOPY | CAPTUREBLT);
                }
                if (live_w < src_w) {   // the window shrank: black, not what is beside it
                    int edge = MulDiv(live_w, out_w, src_w);
                    PatBlt(mem, edge, 0, out_w - edge, out_h, BLACKNESS);
                }
                if (live_h < src_h) {
                    int edge = MulDiv(live_h, out_h, src_h);
                    PatBlt(mem, 0, edge, out_w, out_h - edge, BLACKNESS);
                }
                if (options.cursor)
                    cursor.Draw(mem, src_x, src_y, src_w, src_h, out_w, out_h);
                GdiFlush();
            }

            LONGLONG ts = elapsed / freq.QuadPart * kHundredNs + elapsed % freq.QuadPart * kHundredNs / freq.QuadPart;
            if (ts <= last_ts)
                ts = last_ts + 1;
            last_ts = ts;

            // A pooled sample the pipeline has released (WriteSample may keep a reference while
            // the encoder works); a new one only while the pool is not full.
            HRESULT hr = S_OK;
            FrameSlot *slot = TakeSlot(slots, kMaxSamples, &slot_count, &next_slot, frame_bytes, &hr);
            if (SUCCEEDED(hr) && !slot)
                continue;   // the encoder holds every sample: drop this frame, do not queue
            BYTE *dst = nullptr;
            if (SUCCEEDED(hr))
                hr = slot->buffer->Lock(&dst, nullptr, nullptr);
            if (SUCCEEDED(hr)) {
                std::memcpy(dst, pixels, frame_bytes);
                slot->buffer->Unlock();
                hr = slot->buffer->SetCurrentLength(frame_bytes);
            }
            if (SUCCEEDED(hr)) {
                slot->sample->DeleteAllItems();   // attributes left by the previous pass
                hr = slot->sample->SetSampleTime(ts);
            }
            if (SUCCEEDED(hr))
                hr = slot->sample->SetSampleDuration(kHundredNs / fps);
            if (SUCCEEDED(hr))
                hr = writer->WriteSample(video_stream, slot->sample);
            if (FAILED(hr)) {
                write_failed = true;
                break;
            }
            frames_.fetch_add(1, std::memory_order_relaxed);
        }
        if (write_failed)
            error_.store(kFailed, std::memory_order_release);
        else if (with_sound && frames_.load() > 0) {
            // The sound up to the last picture, without the mixer's usual delay.
            QueryPerformanceCounter(&now);
            audio->Pump(writer, start_hns, rec_audio_frames_from_ticks(now.QuadPart - start.QuadPart, freq.QuadPart),
                        0);
        }
    }

    if (audio) {
        audio->system.Close();
        audio->mic.Close();
    }
    if (writer) {
        HRESULT hr = frames_.load() > 0 ? writer->Finalize() : S_OK;
        if (FAILED(hr) && error_.load() == kNone)
            error_.store(kFailed, std::memory_order_release);
        saved_.store(SUCCEEDED(hr) && frames_.load() > 0, std::memory_order_release);
        SafeRelease(writer);
    }
    if (audio)
        audio->Close();
    for (int i = 0; i < slot_count; i++) {
        SafeRelease(slots[i].sample);
        SafeRelease(slots[i].buffer);
    }
    if (timer)
        CloseHandle(timer);
    duplicator.Close();
    if (grab_dc && old_grab_bitmap)
        SelectObject(grab_dc, old_grab_bitmap);
    if (grab_dib)
        DeleteObject(grab_dib);
    if (grab_dc)
        DeleteDC(grab_dc);
    if (mem && old_bitmap)
        SelectObject(mem, old_bitmap);
    if (dib)
        DeleteObject(dib);
    if (mem)
        DeleteDC(mem);
    if (screen)
        ReleaseDC(nullptr, screen);
    audio.reset();   // COM objects go before COM does
    if (mf)
        MFShutdown();
    if (com)
        CoUninitialize();
    if (abandoned_.load() && frames_.load() == 0)
        DeleteFileW(options.path.c_str());   // Start() gave up on us: leave no empty file behind
    running_.store(false, std::memory_order_release);
}

} // namespace tmt
