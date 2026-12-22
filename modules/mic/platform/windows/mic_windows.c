// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#define COBJMACROS
#include "mic_platform.h"
#include "mic_state.h"

#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <propidl.h>
#include <propsys.h>

DEFINE_GUID(IID_IAudioEndpointVolumeCallback, 0x657804fa, 0xd6ad, 0x4496, 0x8a, 0x60, 0x35, 0x27, 0x52, 0xaf,
            0x4f, 0x89);
DEFINE_GUID(IID_IAudioEndpointVolume, 0x5cdf2c82, 0x841e, 0x4546, 0x97, 0x22, 0x0c, 0xf7, 0x40, 0x78, 0x22, 0x9a);
DEFINE_GUID(IID_IMMNotificationClient, 0x7991eec9, 0x7e89, 0x4d85, 0x83, 0x90, 0x6c, 0x70, 0x3c, 0xec, 0x60, 0xc0);
DEFINE_GUID(IID_IMMDeviceEnumerator, 0xa95664d2, 0x9614, 0x4f35, 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6);
DEFINE_GUID(CLSID_MMDeviceEnumerator, 0xbcde0395, 0xe52f, 0x467c, 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e);

/* PKEY_Device_EnumeratorName: the bus driver of the endpoint's device ("USB", "ROOT", ...). */
static const PROPERTYKEY kEnumeratorName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 24};

#define MIC_MSG_ENDPOINT (WM_APP + 1)
#define MIC_MSG_DEVICE (WM_APP + 2)

typedef struct {
    IAudioEndpointVolumeCallback iface;
} MicVolumeCallback;

typedef struct {
    IMMDevice *device;
    IAudioEndpointVolume *volume;
    MicVolumeCallback callback;
    uint32_t key;
    int callback_registered;
    int volume_fallback;
} MicDeviceRecord;

typedef struct {
    IMMNotificationClient iface;
} MicDeviceNotification;

static MicChangeCallback g_cb;
static void *g_ctx;
static HWND g_window;
static int g_com_initialized;
static int g_requested_muted = -1;
static int g_scan_incomplete;
static IMMDeviceEnumerator *g_enumerator;
static MicDeviceRecord g_devices[MIC_MAX_DEVICES];
static size_t g_device_count;
static MicVolumeStash g_stash;

static void post_change(UINT message)
{
    if (g_window)
        PostMessageW(g_window, message, 0, 0);
}

static HRESULT STDMETHODCALLTYPE volume_query(IAudioEndpointVolumeCallback *self,
                                              REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IAudioEndpointVolumeCallback)) {
        *object = self;
        IAudioEndpointVolumeCallback_AddRef(self);
        return S_OK;
    }
    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE volume_add_ref(IAudioEndpointVolumeCallback *self)
{
    (void)self;
    return 1;
}

static ULONG STDMETHODCALLTYPE volume_release(IAudioEndpointVolumeCallback *self)
{
    (void)self;
    return 1;
}

static HRESULT STDMETHODCALLTYPE volume_notify(IAudioEndpointVolumeCallback *self,
                                               PAUDIO_VOLUME_NOTIFICATION_DATA data)
{
    (void)self;
    (void)data;
    post_change(MIC_MSG_ENDPOINT);
    return S_OK;
}

/* Not const: the COM C bindings declare lpVtbl as a non-const pointer. */
static IAudioEndpointVolumeCallbackVtbl kVolumeVtbl = {
    volume_query, volume_add_ref, volume_release, volume_notify
};

static HRESULT STDMETHODCALLTYPE device_query(IMMNotificationClient *self, REFIID iid,
                                              void **object)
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

static ULONG STDMETHODCALLTYPE device_add_ref(IMMNotificationClient *self)
{
    (void)self;
    return 1;
}

static ULONG STDMETHODCALLTYPE device_release(IMMNotificationClient *self)
{
    (void)self;
    return 1;
}

static HRESULT STDMETHODCALLTYPE device_state(IMMNotificationClient *self, LPCWSTR id,
                                              DWORD state)
{
    (void)self;
    (void)id;
    (void)state;
    post_change(MIC_MSG_DEVICE);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE device_added(IMMNotificationClient *self, LPCWSTR id)
{
    (void)self;
    (void)id;
    post_change(MIC_MSG_DEVICE);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE device_removed(IMMNotificationClient *self, LPCWSTR id)
{
    (void)self;
    (void)id;
    post_change(MIC_MSG_DEVICE);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE default_changed(IMMNotificationClient *self, EDataFlow flow,
                                                 ERole role, LPCWSTR id)
{
    (void)self;
    (void)role;
    (void)id;
    if (flow == eCapture || flow == eAll)
        post_change(MIC_MSG_DEVICE);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE property_changed(IMMNotificationClient *self, LPCWSTR id,
                                                  const PROPERTYKEY key)
{
    (void)self;
    (void)id;
    (void)key;
    post_change(MIC_MSG_DEVICE);
    return S_OK;
}

static IMMNotificationClientVtbl kDeviceVtbl = {
    device_query, device_add_ref, device_release, device_state, device_added,
    device_removed, default_changed, property_changed
};
static MicDeviceNotification g_notification = {{&kDeviceVtbl}};

static uint32_t device_key(IMMDevice *device)
{
    LPWSTR id = NULL;
    char utf8[512];
    uint32_t key = 0;
    if (SUCCEEDED(IMMDevice_GetId(device, &id)) && id) {
        if (WideCharToMultiByte(CP_UTF8, 0, id, -1, utf8, sizeof(utf8), NULL, NULL) > 0)
            key = mic_device_key(utf8);
        CoTaskMemFree(id);
    }
    return key;
}

/* Virtual inputs (cables, mixers, streaming apps) relay audio from the real
 * microphones, which are muted anyway. Unknown counts as a real device. */
static int device_is_virtual(IMMDevice *device)
{
    IPropertyStore *store = NULL;
    PROPVARIANT value;
    char utf8[64];
    int is_virtual = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(device, STGM_READ, &store)))
        return 0;
    PropVariantInit(&value);
    if (SUCCEEDED(IPropertyStore_GetValue(store, &kEnumeratorName, &value)) && value.vt == VT_LPWSTR &&
        value.pwszVal &&
        WideCharToMultiByte(CP_UTF8, 0, value.pwszVal, -1, utf8, sizeof(utf8), NULL, NULL) > 0)
        is_virtual = mic_enumerator_is_virtual(utf8);
    PropVariantClear(&value);
    IPropertyStore_Release(store);
    return is_virtual;
}

static void clear_devices(void)
{
    for (size_t i = 0; i < g_device_count; i++) {
        MicDeviceRecord *record = &g_devices[i];
        if (record->callback_registered)
            IAudioEndpointVolume_UnregisterControlChangeNotify(record->volume,
                                                               &record->callback.iface);
        if (record->volume)
            IAudioEndpointVolume_Release(record->volume);
        if (record->device)
            IMMDevice_Release(record->device);
    }
    ZeroMemory(g_devices, sizeof(g_devices));
    g_device_count = 0;
}

static int rescan_devices(void)
{
    IMMDeviceCollection *collection = NULL;
    UINT count = 0;
    clear_devices();
    g_scan_incomplete = 0;
    if (!g_enumerator || FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(
            g_enumerator, eCapture, DEVICE_STATE_ACTIVE, &collection))) {
        g_scan_incomplete = 1;
        return -1;
    }
    if (FAILED(IMMDeviceCollection_GetCount(collection, &count))) {
        g_scan_incomplete = 1;
        IMMDeviceCollection_Release(collection);
        return -1;
    }
    for (UINT i = 0; i < count; i++) {
        IMMDevice *device = NULL;
        IAudioEndpointVolume *volume = NULL;
        if (g_device_count >= MIC_MAX_DEVICES) {
            g_scan_incomplete = 1;
            continue;
        }
        if (FAILED(IMMDeviceCollection_Item(collection, i, &device))) {
            g_scan_incomplete = 1;
            continue;
        }
        if (device_is_virtual(device)) {
            IMMDevice_Release(device);
            continue;
        }
        if (FAILED(IMMDevice_Activate(device, &IID_IAudioEndpointVolume,
                                     CLSCTX_INPROC_SERVER, NULL, (void **)&volume))) {
            IMMDevice_Release(device);
            g_scan_incomplete = 1;
            continue;
        }
        MicDeviceRecord *record = &g_devices[g_device_count++];
        record->device = device;
        record->volume = volume;
        record->key = device_key(device);
        record->callback.iface.lpVtbl = &kVolumeVtbl;
        if (SUCCEEDED(IAudioEndpointVolume_RegisterControlChangeNotify(
                volume, &record->callback.iface)))
            record->callback_registered = 1;
        else
            g_scan_incomplete = 1;
    }
    IMMDeviceCollection_Release(collection);
    return 0;
}

static MicDeviceReading read_record(MicDeviceRecord *record)
{
    MicDeviceReading reading = {0};
    BOOL muted = FALSE;
    float scalar = 0.0f;
    reading.id = record->key;
    reading.has_mute = !record->volume_fallback &&
        SUCCEEDED(IAudioEndpointVolume_GetMute(record->volume, &muted));
    reading.mute = muted != FALSE;
    reading.has_volume = SUCCEEDED(
        IAudioEndpointVolume_GetMasterVolumeLevelScalar(record->volume, &scalar));
    reading.volume = scalar;
    return reading;
}

static int apply_record(MicDeviceRecord *record, int muted)
{
    MicDeviceReading reading = read_record(record);
    if (reading.has_mute) {
        if (SUCCEEDED(IAudioEndpointVolume_SetMute(record->volume, muted != 0, NULL)))
            return 1;
        record->volume_fallback = 1;
        reading.has_mute = 0;
    }
    if (!reading.has_volume)
        return record->volume_fallback ? -1 : 0;

    float saved = 0.0f;
    int has_stash = mic_stash_get(&g_stash, record->key, &saved);
    float target = 0.0f;
    if (!mic_volume_reconcile_target(muted, reading.volume, has_stash, saved, &target))
        return 1;
    if (muted && mic_stash_put(&g_stash, record->key, reading.volume) != 0)
        return -1;
    if (FAILED(IAudioEndpointVolume_SetMasterVolumeLevelScalar(record->volume, target, NULL)))
        return -1;
    if (!muted && has_stash)
        mic_stash_remove(&g_stash, record->key);
    return 1;
}

static int apply_all(int muted)
{
    size_t controllable = 0;
    int failed = 0;
    for (size_t i = 0; i < g_device_count; i++) {
        MicDeviceReading reading = read_record(&g_devices[i]);
        int can_control = mic_reading_can_control(&reading) || g_devices[i].volume_fallback;
        int result = apply_record(&g_devices[i], muted);
        if (can_control || result != 0)
            controllable++;
        if (result < 0 || (can_control && result == 0))
            failed++;
    }
    return mic_control_result(controllable, g_scan_incomplete, failed);
}

static size_t current_readings(MicDeviceReading *readings)
{
    size_t used = 0;
    for (size_t i = 0; i < g_device_count; i++) {
        MicDeviceReading reading = read_record(&g_devices[i]);
        if (mic_reading_can_control(&reading))
            readings[used++] = reading;
    }
    return used;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    (void)lparam;
    if (message == MIC_MSG_DEVICE) {
        rescan_devices();
        if (g_requested_muted == 1)
            apply_all(g_requested_muted);
    }
    if (message == MIC_MSG_DEVICE || message == MIC_MSG_ENDPOINT) {
        /* Keep tray mute enforced, but let Sound Settings mute an endpoint
         * after explicit tray unmute. Notifications only refresh that state. */
        if (message == MIC_MSG_ENDPOINT && g_requested_muted == 1)
            apply_all(g_requested_muted);
        if (g_cb)
            g_cb(g_ctx);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int mic_platform_supported(void) { return 1; }

int mic_platform_start(MicChangeCallback cb, void *ctx)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr))
        g_com_initialized = 1;
    else if (hr != RPC_E_CHANGED_MODE)
        return -1;

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"TMTMicNotify";
    RegisterClassW(&wc);
    g_window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
                               HWND_MESSAGE, NULL, wc.hInstance, NULL);
    if (!g_window)
        goto failed;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IMMDeviceEnumerator, (void **)&g_enumerator)))
        goto failed;
    if (FAILED(IMMDeviceEnumerator_RegisterEndpointNotificationCallback(
            g_enumerator, &g_notification.iface)))
        goto failed;

    mic_stash_clear(&g_stash);
    g_cb = cb;
    g_ctx = ctx;
    if (rescan_devices() != 0)
        goto failed;
    return 0;

failed:
    mic_platform_stop();
    return -1;
}

void mic_platform_stop(void)
{
    clear_devices();
    if (g_enumerator) {
        IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(
            g_enumerator, &g_notification.iface);
        IMMDeviceEnumerator_Release(g_enumerator);
        g_enumerator = NULL;
    }
    if (g_window) {
        DestroyWindow(g_window);
        g_window = NULL;
    }
    g_cb = NULL;
    g_ctx = NULL;
    g_requested_muted = -1;
    g_scan_incomplete = 0;
    if (g_com_initialized) {
        CoUninitialize();
        g_com_initialized = 0;
    }
}

int mic_platform_is_muted(void)
{
    MicDeviceReading readings[MIC_MAX_DEVICES];
    return mic_readings_all_muted(readings, current_readings(readings));
}

int mic_platform_any_muted(void)
{
    MicDeviceReading readings[MIC_MAX_DEVICES];
    return mic_readings_any_muted(readings, current_readings(readings));
}

int mic_platform_has_input(void)
{
    MicDeviceReading readings[MIC_MAX_DEVICES];
    return current_readings(readings) != 0;
}

int mic_platform_set_muted(int muted)
{
    g_requested_muted = muted != 0;
    int result = apply_all(g_requested_muted);
    post_change(MIC_MSG_ENDPOINT);
    return result;
}
