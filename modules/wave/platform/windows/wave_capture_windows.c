// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#define COBJMACROS
#include "wave_capture.h"
#include "wave_pcm.h"
#include "wave_ring.h"
#include "wave_sample_ring.h"

#include <windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <propidl.h>
#include <string.h>

DEFINE_GUID(IID_IMMNotificationClient, 0x7991eec9, 0x7e89, 0x4d85, 0x83, 0x90, 0x6c, 0x70, 0x3c, 0xec, 0x60, 0xc0);
DEFINE_GUID(IID_IMMDeviceEnumerator, 0xa95664d2, 0x9614, 0x4f35, 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6);
DEFINE_GUID(CLSID_MMDeviceEnumerator, 0xbcde0395, 0xe52f, 0x467c, 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e);
DEFINE_GUID(IID_IAudioClient, 0x1cb9ad4c, 0xdbfa, 0x4c32, 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2);
DEFINE_GUID(IID_IAudioCaptureClient, 0xc8adbd64, 0xe71e, 0x48a0, 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17);
DEFINE_GUID(IID_IAudioMeterInformation, 0xc02216f6, 0x8c67, 0x4b5b, 0x9d, 0x00, 0xd0, 0x08, 0xe7, 0x3e, 0x00, 0x64);

#define WAVE_HOP_FRAMES 1024u
#define WAVE_SCRATCH_SAMPLES (WAVE_MAX_HOP * 8u)

typedef struct {
    IMMNotificationClient iface;
} WaveDeviceNotification;

static WaveRing g_ring;
static WaveSampleRing g_sample_ring;
static HANDLE g_thread;
static HANDLE g_stop;
static volatile LONG g_state = WAVE_CAPTURE_STOPPED;
static volatile LONG g_wanted;
static volatile LONG g_restart_requested;
static volatile LONG g_output_running;
static volatile LONG64 g_io_count;
static double g_sample_rate;
static char g_output_name[256];
static SRWLOCK g_metadata_lock = SRWLOCK_INIT;
static SRWLOCK g_lifecycle_lock = SRWLOCK_INIT;
static volatile LONG g_discard_generation;
static LONG g_consumed_generation; /* UI thread only */
static int g_initialized;

static void request_restart(void)
{
    AcquireSRWLockExclusive(&g_lifecycle_lock);
    if (InterlockedCompareExchange(&g_wanted, 0, 0)) {
        InterlockedExchange(&g_restart_requested, 1);
        InterlockedExchange(&g_state, WAVE_CAPTURE_STOPPED);
        if (g_stop)
            SetEvent(g_stop);
    }
    ReleaseSRWLockExclusive(&g_lifecycle_lock);
}

static HRESULT STDMETHODCALLTYPE notification_query(IMMNotificationClient *self,
                                                    REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMMNotificationClient)) {
        *object = self;
        IMMNotificationClient_AddRef(self);
        return S_OK;
    }
    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE notification_add_ref(IMMNotificationClient *self)
{
    (void)self;
    return 1;
}

static ULONG STDMETHODCALLTYPE notification_release(IMMNotificationClient *self)
{
    (void)self;
    return 1;
}

static HRESULT STDMETHODCALLTYPE notification_state(IMMNotificationClient *self,
                                                    LPCWSTR id, DWORD state)
{
    (void)self;
    (void)id;
    (void)state;
    if (InterlockedCompareExchange(&g_state, 0, 0) == WAVE_CAPTURE_FAILED)
        request_restart();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE notification_added(IMMNotificationClient *self, LPCWSTR id)
{
    (void)self;
    (void)id;
    if (InterlockedCompareExchange(&g_state, 0, 0) == WAVE_CAPTURE_FAILED)
        request_restart();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE notification_removed(IMMNotificationClient *self, LPCWSTR id)
{
    (void)self;
    (void)id;
    request_restart();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE notification_default(IMMNotificationClient *self,
                                                      EDataFlow flow, ERole role, LPCWSTR id)
{
    (void)self;
    (void)id;
    if (flow == eRender && (role == eConsole || role == eMultimedia))
        request_restart();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE notification_property(IMMNotificationClient *self,
                                                       LPCWSTR id, const PROPERTYKEY key)
{
    (void)self;
    (void)id;
    (void)key;
    return S_OK;
}

/* Not const: the COM C bindings declare lpVtbl as a non-const pointer. */
static IMMNotificationClientVtbl kNotificationVtbl = {
    notification_query, notification_add_ref, notification_release,
    notification_state, notification_added, notification_removed,
    notification_default, notification_property
};
static WaveDeviceNotification g_notification = {{&kNotificationVtbl}};

static WavePcmFormat pcm_format(const WAVEFORMATEX *format)
{
    if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        return WAVE_PCM_F32;
    if (format->wFormatTag == WAVE_FORMAT_PCM) {
        if (format->wBitsPerSample == 16) return WAVE_PCM_S16;
        if (format->wBitsPerSample == 24) return WAVE_PCM_S24;
        return WAVE_PCM_S32;
    }
    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        const WAVEFORMATEXTENSIBLE *ext = (const WAVEFORMATEXTENSIBLE *)format;
        if (IsEqualGUID(&ext->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) return WAVE_PCM_F32;
        if (format->wBitsPerSample == 16) return WAVE_PCM_S16;
        if (format->wBitsPerSample == 24) return WAVE_PCM_S24;
        return WAVE_PCM_S32;
    }
    return WAVE_PCM_F32;
}

static void publish_metadata(IMMDevice *device, double sample_rate)
{
    IPropertyStore *store = NULL;
    PROPVARIANT value;
    char output_name[256] = {0};
    PropVariantInit(&value);
    if (SUCCEEDED(IMMDevice_OpenPropertyStore(device, STGM_READ, &store)) &&
        SUCCEEDED(IPropertyStore_GetValue(store, &PKEY_Device_FriendlyName, &value)) &&
        value.vt == VT_LPWSTR)
        WideCharToMultiByte(CP_UTF8, 0, value.pwszVal, -1, output_name,
                            sizeof(output_name), NULL, NULL);
    PropVariantClear(&value);
    if (store)
        IPropertyStore_Release(store);
    AcquireSRWLockExclusive(&g_metadata_lock);
    g_sample_rate = sample_rate;
    strncpy_s(g_output_name, sizeof(g_output_name), output_name, _TRUNCATE);
    ReleaseSRWLockExclusive(&g_metadata_lock);
}

static void clear_metadata(void)
{
    AcquireSRWLockExclusive(&g_metadata_lock);
    g_sample_rate = 0.0;
    g_output_name[0] = '\0';
    ReleaseSRWLockExclusive(&g_metadata_lock);
}

/* Called only after the worker has released its capture objects. Closing our
 * own thread handle is safe; it is not a wait and does not end this thread. */
static void release_worker_handles(void)
{
    CloseHandle(g_stop);
    CloseHandle(g_thread);
    g_stop = NULL;
    g_thread = NULL;
}

static int retire_if_stopped(void)
{
    int retired = 0;
    AcquireSRWLockExclusive(&g_lifecycle_lock);
    if (!InterlockedCompareExchange(&g_wanted, 0, 0)) {
        InterlockedExchange(&g_state, WAVE_CAPTURE_STOPPED);
        release_worker_handles();
        retired = 1;
    }
    ReleaseSRWLockExclusive(&g_lifecycle_lock);
    return retired;
}

static DWORD WINAPI capture_thread(void *unused)
{
    (void)unused;
    HRESULT com_result = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(com_result)) {
        AcquireSRWLockExclusive(&g_lifecycle_lock);
        InterlockedExchange(&g_state, InterlockedCompareExchange(&g_wanted, 0, 0) ?
                            WAVE_CAPTURE_FAILED : WAVE_CAPTURE_STOPPED);
        release_worker_handles();
        ReleaseSRWLockExclusive(&g_lifecycle_lock);
        return 0;
    }

    for (;;) {
        IMMDeviceEnumerator *enumerator = NULL;
        IMMDevice *device = NULL;
        IAudioClient *client = NULL;
        IAudioCaptureClient *capture = NULL;
        IAudioMeterInformation *meter = NULL;
        WAVEFORMATEX *format = NULL;
        float converted[WAVE_SCRATCH_SAMPLES];
        float mono[WAVE_MAX_HOP];
        WaveBin bins[8];
        WaveReducer reducer;
        int notification_registered = 0;
        int client_started = 0;
        int setup_failed = 0;
        unsigned device_check = 0;

        ResetEvent(g_stop);
        InterlockedExchange(&g_restart_requested, 0);
        if (!InterlockedCompareExchange(&g_wanted, 0, 0) && retire_if_stopped())
            break;
        /* The worker never changes either consumer position. The UI discards
         * the previous cycle on its next read, including after device changes. */
        InterlockedIncrement(&g_discard_generation);
        clear_metadata();
        if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                    &IID_IMMDeviceEnumerator, (void **)&enumerator))) {
            setup_failed = 1;
            goto cycle_done;
        }
        if (SUCCEEDED(IMMDeviceEnumerator_RegisterEndpointNotificationCallback(
                enumerator, &g_notification.iface)))
            notification_registered = 1;
        else {
            setup_failed = 1;
            goto cycle_done;
        }
        if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(
                enumerator, eRender, eConsole, &device)) ||
            FAILED(IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_INPROC_SERVER,
                                      NULL, (void **)&client)) ||
            FAILED(IAudioClient_GetMixFormat(client, &format))) {
            setup_failed = 1;
            goto cycle_done;
        }
        publish_metadata(device, format->nSamplesPerSec);
        if (FAILED(IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED,
                                           AUDCLNT_STREAMFLAGS_LOOPBACK,
                                           10000000, 0, format, NULL)) ||
            FAILED(IAudioClient_GetService(client, &IID_IAudioCaptureClient,
                                           (void **)&capture)) ||
            FAILED(IAudioClient_Start(client))) {
            setup_failed = 1;
            goto cycle_done;
        }
        client_started = 1;
        IMMDevice_Activate(device, &IID_IAudioMeterInformation, CLSCTX_INPROC_SERVER,
                           NULL, (void **)&meter);
        wave_reducer_init(&reducer, WAVE_HOP_FRAMES, format->nSamplesPerSec);
        AcquireSRWLockExclusive(&g_lifecycle_lock);
        if (InterlockedCompareExchange(&g_wanted, 0, 0) &&
            !InterlockedCompareExchange(&g_restart_requested, 0, 0))
            InterlockedExchange(&g_state, WAVE_CAPTURE_RUNNING);
        ReleaseSRWLockExclusive(&g_lifecycle_lock);

        while (InterlockedCompareExchange(&g_wanted, 0, 0)) {
            DWORD wake = WaitForSingleObject(g_stop, 10);
            if (wake == WAIT_OBJECT_0) {
                ResetEvent(g_stop);
                if (!InterlockedCompareExchange(&g_wanted, 0, 0))
                    break;
                if (InterlockedCompareExchange(&g_restart_requested, 0, 0))
                    break;
            }
            InterlockedIncrement64(&g_io_count);
            if (++device_check >= 100) {
                IMMDevice *current = NULL;
                LPWSTR old_id = NULL, current_id = NULL;
                device_check = 0;
                if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(
                        enumerator, eRender, eConsole, &current))) {
                    IMMDevice_GetId(device, &old_id);
                    IMMDevice_GetId(current, &current_id);
                    if (!old_id || !current_id || wcscmp(old_id, current_id) != 0)
                        request_restart();
                    if (old_id) CoTaskMemFree(old_id);
                    if (current_id) CoTaskMemFree(current_id);
                    IMMDevice_Release(current);
                    if (InterlockedCompareExchange(&g_restart_requested, 0, 0))
                        break;
                }
            }
            if (meter) {
                float peak = 0.0f;
                if (SUCCEEDED(IAudioMeterInformation_GetPeakValue(meter, &peak)))
                    InterlockedExchange(&g_output_running, peak > 0.0005f);
            }
            UINT32 packets = 0;
            if (FAILED(IAudioCaptureClient_GetNextPacketSize(capture, &packets))) {
                request_restart();
                break;
            }
            while (packets && InterlockedCompareExchange(&g_wanted, 0, 0) &&
                   !InterlockedCompareExchange(&g_restart_requested, 0, 0)) {
                BYTE *data = NULL;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(IAudioCaptureClient_GetBuffer(
                        capture, &data, &frames, &flags, NULL, NULL))) {
                    request_restart();
                    break;
                }
                UINT32 offset = 0;
                while (offset < frames) {
                    UINT32 chunk = frames - offset;
                    if (chunk > WAVE_MAX_HOP)
                        chunk = WAVE_MAX_HOP;
                    if ((size_t)chunk * format->nChannels > WAVE_SCRATCH_SAMPLES)
                        chunk = WAVE_SCRATCH_SAMPLES / format->nChannels;
                    if (chunk == 0)
                        break;
                    size_t samples = (size_t)chunk * format->nChannels;
                    const BYTE *source = data ?
                        data + (size_t)offset * format->nBlockAlign : NULL;
                    wave_pcm_to_float(source, pcm_format(format), samples,
                                      (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0,
                                      converted);
                    for (UINT32 frame = 0; frame < chunk; frame++) {
                        double sum = 0.0;
                        for (WORD channel = 0; channel < format->nChannels; channel++)
                            sum += converted[(size_t)frame * format->nChannels + channel];
                        mono[frame] = (float)(sum / format->nChannels);
                    }
                    wave_sample_ring_push(&g_sample_ring, mono, chunk);
                    size_t count = wave_reducer_push(&reducer, converted, chunk,
                                                     format->nChannels, bins, 8);
                    wave_ring_push(&g_ring, bins, count);
                    offset += chunk;
                }
                IAudioCaptureClient_ReleaseBuffer(capture, frames);
                if (FAILED(IAudioCaptureClient_GetNextPacketSize(capture, &packets))) {
                    request_restart();
                    break;
                }
            }
        }

cycle_done:
        if (setup_failed) {
            AcquireSRWLockExclusive(&g_lifecycle_lock);
            if (InterlockedCompareExchange(&g_wanted, 0, 0))
                InterlockedExchange(&g_state, WAVE_CAPTURE_FAILED);
            ReleaseSRWLockExclusive(&g_lifecycle_lock);
        }
        if (client_started)
            IAudioClient_Stop(client);
        if (meter) IAudioMeterInformation_Release(meter);
        if (capture) IAudioCaptureClient_Release(capture);
        if (format) CoTaskMemFree(format);
        if (client) IAudioClient_Release(client);
        if (device) IMMDevice_Release(device);
        if (notification_registered)
            IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(
                enumerator, &g_notification.iface);
        if (enumerator) IMMDeviceEnumerator_Release(enumerator);

        int restart_requested = InterlockedExchange(&g_restart_requested, 0);
        InterlockedExchange(&g_output_running, 0);
        clear_metadata();
        if (!InterlockedCompareExchange(&g_wanted, 0, 0) && retire_if_stopped())
            break;
        if (!setup_failed)
            InterlockedExchange(&g_state, WAVE_CAPTURE_STOPPED);
        if (!restart_requested) {
            WaitForSingleObject(g_stop, 1000);
            ResetEvent(g_stop);
        }
    }

    CoUninitialize();
    return 0;
}

static void init_once(void)
{
    if (!g_initialized) {
        wave_ring_init(&g_ring);
        wave_sample_ring_init(&g_sample_ring);
        g_initialized = 1;
    }
}

int wave_capture_supported(void) { return 1; }

int wave_capture_start(void)
{
    init_once();
    AcquireSRWLockExclusive(&g_lifecycle_lock);
    if (g_thread) {
        /* A start during asynchronous teardown reuses the retiring worker.
         * Its final locked wanted check either observes us or retires first. */
        if (!InterlockedExchange(&g_wanted, 1)) {
            InterlockedExchange(&g_restart_requested, 1);
            SetEvent(g_stop);
        }
        ReleaseSRWLockExclusive(&g_lifecycle_lock);
        return 0;
    }
    g_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_stop) {
        ReleaseSRWLockExclusive(&g_lifecycle_lock);
        return -1;
    }
    wave_ring_skip(&g_ring);
    wave_sample_ring_skip(&g_sample_ring);
    InterlockedExchange(&g_wanted, 1);
    InterlockedExchange(&g_restart_requested, 0);
    InterlockedExchange(&g_state, WAVE_CAPTURE_STOPPED);
    g_thread = CreateThread(NULL, 0, capture_thread, NULL, 0, NULL);
    if (!g_thread) {
        CloseHandle(g_stop);
        g_stop = NULL;
        InterlockedExchange(&g_wanted, 0);
        InterlockedExchange(&g_state, WAVE_CAPTURE_FAILED);
        ReleaseSRWLockExclusive(&g_lifecycle_lock);
        return -1;
    }
    ReleaseSRWLockExclusive(&g_lifecycle_lock);
    return 0;
}

void wave_capture_stop(void)
{
    AcquireSRWLockExclusive(&g_lifecycle_lock);
    InterlockedExchange(&g_wanted, 0);
    if (g_stop)
        SetEvent(g_stop);
    InterlockedExchange(&g_restart_requested, 0);
    InterlockedExchange(&g_output_running, 0);
    InterlockedExchange(&g_state, WAVE_CAPTURE_STOPPED);
    ReleaseSRWLockExclusive(&g_lifecycle_lock);
    wave_ring_skip(&g_ring);
    wave_sample_ring_skip(&g_sample_ring);
}

void wave_capture_restart(void)
{
    if (!InterlockedCompareExchange(&g_wanted, 0, 0))
        return;
    request_restart();
    wave_ring_skip(&g_ring);
    wave_sample_ring_skip(&g_sample_ring);
    wave_capture_start();
}

uint64_t wave_capture_io_count(void)
{
    return (uint64_t)InterlockedCompareExchange64(&g_io_count, 0, 0);
}

WaveCaptureState wave_capture_state(void)
{
    return (WaveCaptureState)InterlockedCompareExchange(&g_state, 0, 0);
}

static int sync_consumer_rings(void)
{
    LONG generation = InterlockedCompareExchange(&g_discard_generation, 0, 0);
    if (generation == g_consumed_generation && wave_capture_state() == WAVE_CAPTURE_RUNNING)
        return 0;
    wave_ring_skip(&g_ring);
    wave_sample_ring_skip(&g_sample_ring);
    g_consumed_generation = generation;
    return 1;
}

size_t wave_capture_read(WaveBin *out, size_t cap)
{
    sync_consumer_rings();
    size_t count = wave_ring_pop(&g_ring, out, cap);
    return sync_consumer_rings() ? 0 : count;
}

int wave_capture_output_running(void)
{
    return InterlockedCompareExchange(&g_output_running, 0, 0) != 0;
}

size_t wave_capture_read_samples(float *out, size_t cap)
{
    sync_consumer_rings();
    size_t count = wave_sample_ring_pop(&g_sample_ring, out, cap);
    return sync_consumer_rings() ? 0 : count;
}

double wave_capture_sample_rate(void)
{
    AcquireSRWLockShared(&g_metadata_lock);
    double sample_rate = g_sample_rate;
    ReleaseSRWLockShared(&g_metadata_lock);
    return sample_rate;
}

int wave_capture_output_name(char *buf, size_t cap)
{
    if (!buf || !cap)
        return -1;
    AcquireSRWLockShared(&g_metadata_lock);
    strncpy_s(buf, cap, g_output_name, _TRUNCATE);
    int result = g_output_name[0] ? 0 : -1;
    ReleaseSRWLockShared(&g_metadata_lock);
    return result;
}
