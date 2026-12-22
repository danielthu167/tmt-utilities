// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "WaveVisualizer.h"

#include <d2d1.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <dxgi1_2.h>

#include <cstring>
#include <cwchar>
#include <initializer_list>

extern "C" {
#include "wave_capture.h"
#include "wave_hud.h"
#include "wave_level.h"
}

namespace tmt {
namespace {

const wchar_t kClass[] = L"TMTWaveVisualizer";

const double kHintMs = 3000.0;            // how long the key hint stays up after opening
const double kHudTextIntervalMs = 100.0;  // readout numbers change at a readable rate
const double kDeviceIntervalMs = 2000.0;  // output device name refresh
const float kMargin = 28.0f;
const float kUnsteadyAlpha = 0.45f;       // tempo unknown or still settling
const float kSecondaryAlpha = 0.45f;      // dB numbers, device, time
const float kTempoSize = 40.0f;
const float kMeterWidth = 240.0f, kMeterHeight = 8.0f, kMeterGap = 2.0f;

// The recording badge: a red pill with white text at the top centre (96-dpi units).
const wchar_t kBadgeClass[] = L"TMTWaveRecBadge";
const COLORREF kBadgeColor = RGB(255, 59, 48);
const BYTE kBadgeAlpha = 217;             // 85 %
const int kBadgeTop = 24, kBadgePadX = 12, kBadgePadY = 5, kBadgeFontSize = 13;
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011   // Windows 10 2004 and later
#endif

// Additive over-bright glow: the colour's alpha is an emissive factor, not transparency.
const char kShader[] =
    "cbuffer Scene : register(b0) { float4x4 mvp; };\n"
    "struct VertexIn { float3 position : POSITION; float4 color : COLOR; };\n"
    "struct VertexOut { float4 position : SV_POSITION; float4 color : COLOR; };\n"
    "VertexOut vs_main(VertexIn input) {\n"
    "    VertexOut output;\n"
    "    output.position = mul(mvp, float4(input.position, 1.0));\n"
    "    output.color = input.color;\n"
    "    return output;\n"
    "}\n"
    "float4 ps_main(VertexOut input) : SV_TARGET {\n"
    "    return float4(input.color.rgb * input.color.a, 1.0);\n"
    "}\n";

template <typename T> void SafeRelease(T *&object)
{
    if (object) {
        object->Release();
        object = nullptr;
    }
}

bool NoModifiers()
{
    return GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0 && GetKeyState(VK_SHIFT) >= 0 &&
           GetKeyState(VK_LWIN) >= 0 && GetKeyState(VK_RWIN) >= 0;
}

} // namespace

WaveVisualizer::WaveVisualizer()
{
    wave_scene_init(&scene_);
}

WaveVisualizer::~WaveVisualizer()
{
    Hide();
}

bool WaveVisualizer::Show(HWND notify, const RECT &monitor, const Labels &labels, bool sparkles, bool hud_hidden)
{
    if (hwnd_)
        return true;
    notify_ = notify;
    labels_ = labels;
    hud_hidden_ = hud_hidden;
    scene_.sparkles = sparkles ? 1 : 0;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    width_ = static_cast<UINT>(monitor.right - monitor.left);
    height_ = static_cast<UINT>(monitor.bottom - monitor.top);
    if (monitor.right <= monitor.left || monitor.bottom <= monitor.top)
        return false;
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST, kClass, TMT_APP_NAME_W, WS_POPUP, monitor.left, monitor.top,
                            static_cast<int>(width_), static_cast<int>(height_), nullptr, nullptr, wc.hInstance,
                            this);
    if (!hwnd_)
        return false;
    UINT dpi = GetDpiForWindow(hwnd_);
    scale_ = dpi ? static_cast<float>(dpi) / 96.0f : 1.0f;
    if (!CreateDevice() || !CreatePipeline() || !CreateHud()) {
        Hide();
        return false;
    }

    // Samples queued before now are stale: start from what plays from here on.
    float discard[WAVE_FFT_SIZE];
    for (int guard = 0; guard < 64 && wave_capture_read_samples(discard, WAVE_FFT_SIZE) != 0; guard++) {
    }
    LARGE_INTEGER seed;
    QueryPerformanceCounter(&seed);
    wave_scene_prepare(&scene_, static_cast<unsigned>(seed.QuadPart), wave_capture_sample_rate());
    shown_ms_ = 0.0;
    hud_text_ms_ = 0.0;
    device_ms_ = kDeviceIntervalMs;   // read the device name on the first frame
    device_name_[0] = '\0';
    SetText(clip_text_, labels_.clip.c_str(), format_clip_);
    SetText(unit_text_, labels_.bpm.c_str(), format_label_);
    SetText(hint_text_, labels_.hint.c_str(), format_hint_);

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);   // the keyboard goes to this window: Esc and H
    SetFocus(hwnd_);
    Frame(0);                     // never a blank first frame
    StartPacer();
    return true;
}

void WaveVisualizer::Hide()
{
    SetRecording(false);
    StopPacer();
    ReleaseGraphics();
    if (hwnd_) {
        HWND hwnd = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(hwnd);
    }
}

bool WaveVisualizer::CreateDevice()
{
    static const D3D_FEATURE_LEVEL kLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                                 D3D_FEATURE_LEVEL_10_0 };
    static const D3D_DRIVER_TYPE kDrivers[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    HRESULT hr = E_FAIL;
    for (D3D_DRIVER_TYPE driver : kDrivers) {
        // BGRA support lets Direct2D draw the readouts on the same back buffer.
        hr = D3D11CreateDevice(nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, kLevels,
                               static_cast<UINT>(sizeof(kLevels) / sizeof(kLevels[0])), D3D11_SDK_VERSION,
                               &device_, nullptr, &context_);
        if (SUCCEEDED(hr))
            break;
    }
    if (FAILED(hr))
        return false;

    IDXGIDevice *dxgi_device = nullptr;
    IDXGIAdapter *adapter = nullptr;
    IDXGIFactory2 *factory = nullptr;
    if (SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(&dxgi_device))) &&
        SUCCEEDED(dxgi_device->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
        DXGI_SWAP_CHAIN_DESC1 desc = {};
        desc.Width = width_;
        desc.Height = height_;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        if (SUCCEEDED(factory->CreateSwapChainForHwnd(device_, hwnd_, &desc, nullptr, nullptr, &swap_chain_)))
            factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
    }
    SafeRelease(factory);
    SafeRelease(adapter);
    SafeRelease(dxgi_device);
    if (!swap_chain_)
        return false;

    ID3D11Texture2D *back_buffer = nullptr;
    if (SUCCEEDED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&back_buffer))))
        device_->CreateRenderTargetView(back_buffer, nullptr, &target_view_);
    SafeRelease(back_buffer);
    return target_view_ != nullptr;
}

bool WaveVisualizer::CreatePipeline()
{
    ID3DBlob *vertex_code = nullptr, *pixel_code = nullptr;
    const size_t length = sizeof(kShader) - 1;
    bool ok = SUCCEEDED(D3DCompile(kShader, length, nullptr, nullptr, nullptr, "vs_main", "vs_4_0", 0, 0,
                                   &vertex_code, nullptr)) &&
              SUCCEEDED(D3DCompile(kShader, length, nullptr, nullptr, nullptr, "ps_main", "ps_4_0", 0, 0,
                                   &pixel_code, nullptr));
    if (ok) {
        static const D3D11_INPUT_ELEMENT_DESC kLayout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        ok = SUCCEEDED(device_->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(),
                                                   nullptr, &vertex_shader_)) &&
             SUCCEEDED(device_->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(),
                                                  nullptr, &pixel_shader_)) &&
             SUCCEEDED(device_->CreateInputLayout(kLayout, 2, vertex_code->GetBufferPointer(),
                                                  vertex_code->GetBufferSize(), &input_layout_));
    }
    SafeRelease(vertex_code);
    SafeRelease(pixel_code);
    if (!ok)
        return false;

    // One fixed vertex buffer for the largest scene, rewritten in place every frame.
    D3D11_BUFFER_DESC vertices = {};
    vertices.ByteWidth = static_cast<UINT>(WAVE_SCENE_MAX_VERTICES * sizeof(WaveSceneVertex));
    vertices.Usage = D3D11_USAGE_DYNAMIC;
    vertices.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vertices.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    D3D11_BUFFER_DESC constants = {};
    constants.ByteWidth = 16 * sizeof(float);
    constants.Usage = D3D11_USAGE_DEFAULT;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    return SUCCEEDED(device_->CreateBuffer(&vertices, nullptr, &vertex_buffer_)) &&
           SUCCEEDED(device_->CreateBuffer(&constants, nullptr, &constants_)) &&
           SUCCEEDED(device_->CreateBlendState(&blend, &blend_)) &&
           SUCCEEDED(device_->CreateRasterizerState(&raster, &rasterizer_));
}

bool WaveVisualizer::CreateHud()
{
    IDXGISurface *surface = nullptr;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_factory_)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown **>(&dwrite_))) ||
        FAILED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&surface))))
        return false;
    // The target's dpi is the monitor scale, so everything below is laid out in 96-dpi units.
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE),
        96.0f * scale_, 96.0f * scale_);
    HRESULT hr = d2d_factory_->CreateDxgiSurfaceRenderTarget(surface, &props, &hud_target_);
    SafeRelease(surface);
    if (FAILED(hr) || FAILED(hud_target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &brush_)))
        return false;
    hud_target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    struct {
        IDWriteTextFormat **format;
        float size;
        DWRITE_FONT_WEIGHT weight;
    } const kFormats[] = {
        { &format_small_, 11.0f, DWRITE_FONT_WEIGHT_NORMAL },
        { &format_label_, 12.0f, DWRITE_FONT_WEIGHT_NORMAL },
        { &format_clip_, 12.0f, DWRITE_FONT_WEIGHT_BOLD },
        { &format_tempo_, kTempoSize, DWRITE_FONT_WEIGHT_LIGHT },
        { &format_hint_, 14.0f, DWRITE_FONT_WEIGHT_MEDIUM },
    };
    for (const auto &entry : kFormats) {
        if (FAILED(dwrite_->CreateTextFormat(L"Segoe UI", nullptr, entry.weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, entry.size, L"en-us", entry.format)))
            return false;
        (*entry.format)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return true;
}

void WaveVisualizer::ReleaseGraphics()
{
    for (HudText *slot : { &peak_text_, &clip_text_, &tempo_text_, &unit_text_, &source_text_, &clock_text_,
                           &hint_text_ }) {
        SafeRelease(slot->layout);
        slot->text[0] = L'\0';
    }
    SafeRelease(format_small_);
    SafeRelease(format_label_);
    SafeRelease(format_clip_);
    SafeRelease(format_tempo_);
    SafeRelease(format_hint_);
    SafeRelease(brush_);
    SafeRelease(hud_target_);
    SafeRelease(dwrite_);
    SafeRelease(d2d_factory_);
    if (context_)
        context_->ClearState();
    SafeRelease(rasterizer_);
    SafeRelease(blend_);
    SafeRelease(input_layout_);
    SafeRelease(pixel_shader_);
    SafeRelease(vertex_shader_);
    SafeRelease(constants_);
    SafeRelease(vertex_buffer_);
    SafeRelease(target_view_);
    SafeRelease(swap_chain_);
    SafeRelease(context_);
    SafeRelease(device_);
}

// Rebuilds a readout's layout only when its text changed.
void WaveVisualizer::SetText(HudText &slot, const wchar_t *text, IDWriteTextFormat *format)
{
    if (!dwrite_ || !format || (slot.layout && std::wcscmp(slot.text, text) == 0))
        return;
    SafeRelease(slot.layout);
    wcsncpy_s(slot.text, text, _TRUNCATE);
    slot.width = slot.height = slot.baseline = 0.0f;
    if (FAILED(dwrite_->CreateTextLayout(slot.text, static_cast<UINT32>(std::wcslen(slot.text)), format, 4096.0f,
                                         512.0f, &slot.layout)))
        return;
    DWRITE_TEXT_METRICS metrics = {};
    DWRITE_LINE_METRICS line = {};
    UINT32 lines = 0;
    if (SUCCEEDED(slot.layout->GetMetrics(&metrics))) {
        slot.width = metrics.widthIncludingTrailingWhitespace;
        slot.height = metrics.height;
    }
    if (SUCCEEDED(slot.layout->GetLineMetrics(&line, 1, &lines)) && lines > 0)
        slot.baseline = line.baseline;
}

void WaveVisualizer::UpdateHudTexts()
{
    wchar_t text[160];
    char hold[16], rms[16], rate[24], timecode[24];

    wave_level_format_db(wave_scene_hold_db(&scene_), hold, sizeof(hold));
    wave_level_format_db(wave_scene_rms_db(&scene_), rms, sizeof(rms));
    std::swprintf(text, 160, L"%ls %5hs   %ls %5hs  %ls", labels_.peak.c_str(), hold, labels_.rms.c_str(), rms,
                  labels_.dbfs.c_str());
    SetText(peak_text_, text, format_small_);

    unsigned bpm = wave_scene_bpm(&scene_);
    if (bpm)
        std::swprintf(text, 160, L"%u", bpm);
    else
        wcscpy_s(text, L"---");
    SetText(tempo_text_, text, format_tempo_);

    wchar_t device[128] = L"";
    MultiByteToWideChar(CP_UTF8, 0, device_name_, -1, device, 128);
    device[127] = L'\0';
    wave_hud_format_rate(wave_capture_sample_rate(), rate, sizeof(rate));
    if (device[0] && rate[0])
        std::swprintf(text, 160, L"%ls \u00B7 %hs", device, rate);
    else if (device[0])
        std::swprintf(text, 160, L"%ls", device);
    else
        std::swprintf(text, 160, L"%hs", rate);
    SetText(source_text_, text, format_label_);

    wave_format_timecode(shown_ms_, timecode, sizeof(timecode));
    std::swprintf(text, 160, L"%hs", timecode);
    SetText(clock_text_, text, format_label_);
    if (recording_)
        UpdateBadgeText();
}

// --- Recording badge --------------------------------------------------------------------

void WaveVisualizer::SetRecording(bool recording)
{
    if (recording == recording_)
        return;
    recording_ = recording;
    record_ms_ = 0.0;
    if (recording && hwnd_)
        CreateBadge();
    else
        DestroyBadge();
}

// Builds the badge text for the current recording time; repaints only when it changed.
void WaveVisualizer::UpdateBadgeText()
{
    char timecode[24];
    wchar_t time[24], text[96];
    wave_format_timecode(record_ms_, timecode, sizeof(timecode));
    std::swprintf(time, 24, L"%hs", timecode);
    std::swprintf(text, 96, labels_.recording.c_str(), time);
    if (std::wcscmp(text, badge_text_) == 0)
        return;
    std::wcscpy(badge_text_, text);
    if (badge_)
        InvalidateRect(badge_, nullptr, FALSE);
}

void WaveVisualizer::CreateBadge()
{
    if (badge_ || !hwnd_)
        return;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = BadgeProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kBadgeClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    badge_font_ = CreateFontW(-static_cast<int>(kBadgeFontSize * scale_ + 0.5f), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
                              FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    badge_text_[0] = L'\0';
    UpdateBadgeText();
    // Sized once for this text: the clock's digits change, its length does not.
    SIZE size = { 200, 20 };
    if (HDC dc = GetDC(hwnd_)) {
        HGDIOBJ old = badge_font_ ? SelectObject(dc, badge_font_) : nullptr;
        GetTextExtentPoint32W(dc, badge_text_, static_cast<int>(std::wcslen(badge_text_)), &size);
        if (old)
            SelectObject(dc, old);
        ReleaseDC(hwnd_, dc);
    }
    const int pad_x = static_cast<int>(kBadgePadX * scale_), pad_y = static_cast<int>(kBadgePadY * scale_);
    const int width = size.cx + 2 * pad_x + static_cast<int>(8 * scale_), height = size.cy + 2 * pad_y;
    RECT screen = {};
    GetWindowRect(hwnd_, &screen);
    // Owned by the fullscreen window, so it stays above it; never takes the keyboard or the mouse.
    HWND badge = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                 kBadgeClass, L"", WS_POPUP, (screen.left + screen.right - width) / 2,
                                 screen.top + static_cast<int>(kBadgeTop * scale_), width, height, hwnd_, nullptr,
                                 wc.hInstance, this);
    // A badge that would end up in the recording of this screen is not shown at all.
    if (!badge || !SetWindowDisplayAffinity(badge, WDA_EXCLUDEFROMCAPTURE)) {
        if (badge)
            DestroyWindow(badge);
        DestroyBadge();
        return;
    }
    SetLayeredWindowAttributes(badge, 0, kBadgeAlpha, LWA_ALPHA);
    if (HRGN pill = CreateRoundRectRgn(0, 0, width + 1, height + 1, height, height))
        SetWindowRgn(badge, pill, FALSE);   // the window owns the region from here on
    badge_ = badge;
    ShowWindow(badge_, SW_SHOWNOACTIVATE);
}

void WaveVisualizer::DestroyBadge()
{
    if (badge_) {
        HWND badge = badge_;
        badge_ = nullptr;
        DestroyWindow(badge);
    }
    if (badge_font_) {
        DeleteObject(badge_font_);
        badge_font_ = nullptr;
    }
}

void WaveVisualizer::PaintBadge(HDC dc)
{
    RECT rect = {};
    GetClientRect(badge_, &rect);
    HBRUSH fill = CreateSolidBrush(kBadgeColor);
    FillRect(dc, &rect, fill);
    DeleteObject(fill);
    HGDIOBJ old = badge_font_ ? SelectObject(dc, badge_font_) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, badge_text_, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (old)
        SelectObject(dc, old);
}

LRESULT CALLBACK WaveVisualizer::BadgeProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto *self = reinterpret_cast<WaveVisualizer *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && self->badge_ == hwnd) {
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            self->PaintBadge(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (msg == WM_ERASEBKGND)
            return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool WaveVisualizer::Frame(unsigned elapsed_ms)
{
    if (!hwnd_ || !context_ || !swap_chain_)
        return true;
    wave_scene_tick(&scene_, elapsed_ms, wave_capture_sample_rate(), wave_capture_read_samples);
    shown_ms_ += elapsed_ms;
    if (recording_)
        record_ms_ += elapsed_ms;
    hud_text_ms_ += elapsed_ms;
    device_ms_ += elapsed_ms;
    if (device_ms_ >= kDeviceIntervalMs) {
        device_ms_ = 0.0;
        if (wave_capture_output_name(device_name_, sizeof(device_name_)) != 0)
            device_name_[0] = '\0';
    }
    if (hud_text_ms_ >= kHudTextIntervalMs || !peak_text_.layout) {
        hud_text_ms_ = 0.0;
        UpdateHudTexts();
    }
    DrawScene();
    if (!DrawHud())
        return false;
    // The pacing thread already waited for the compositor: present without blocking.
    HRESULT hr = swap_chain_->Present(0, 0);
    return hr != DXGI_ERROR_DEVICE_REMOVED && hr != DXGI_ERROR_DEVICE_RESET;
}

void WaveVisualizer::DrawScene()
{
    static const float kBlack[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f };
    // A flip-model present unbinds the back buffer: bind it again every frame.
    context_->OMSetRenderTargets(1, &target_view_, nullptr);
    context_->RSSetViewports(1, &viewport);
    context_->ClearRenderTargetView(target_view_, kBlack);

    // The scene writes its triangles straight into the mapped buffer (write-only).
    size_t count = 0;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context_->Map(vertex_buffer_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        count = wave_scene_vertices(&scene_, static_cast<WaveSceneVertex *>(mapped.pData), WAVE_SCENE_MAX_VERTICES);
        context_->Unmap(vertex_buffer_, 0);
    }
    if (count == 0)
        return;
    float mvp[16];
    wave_scene_mvp(&scene_, static_cast<float>(width_) / static_cast<float>(height_ ? height_ : 1), mvp);
    context_->UpdateSubresource(constants_, 0, nullptr, mvp, 0, 0);

    const UINT stride = sizeof(WaveSceneVertex), offset = 0;
    context_->IASetInputLayout(input_layout_);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->IASetVertexBuffers(0, 1, &vertex_buffer_, &stride, &offset);
    context_->VSSetShader(vertex_shader_, nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, &constants_);
    context_->PSSetShader(pixel_shader_, nullptr, 0);
    context_->OMSetBlendState(blend_, nullptr, 0xFFFFFFFFu);
    context_->RSSetState(rasterizer_);
    context_->Draw(static_cast<UINT>(count), 0);
}

void WaveVisualizer::DrawLayout(const HudText &slot, float x, float y, float r, float g, float b, float alpha)
{
    if (!slot.layout)
        return;
    brush_->SetColor(D2D1::ColorF(r, g, b, alpha));
    hud_target_->DrawTextLayout(D2D1::Point2F(x, y), slot.layout, brush_);
}

bool WaveVisualizer::DrawHud()
{
    const bool hint = shown_ms_ < kHintMs;
    if (hud_hidden_ && !hint)
        return true;   // nothing over the terrain
    const float width = static_cast<float>(width_) / scale_, height = static_cast<float>(height_) / scale_;
    const float kR = 0.0f, kG = 0.898f, kB = 1.0f;   // readout colour
    hud_target_->BeginDraw();
    hud_target_->SetTransform(D2D1::Matrix3x2F::Identity());

    if (!hud_hidden_) {
        // Top-right: the tempo is the hero; dim until it is steady. Beat dots in the accent colour.
        const unsigned bpm = wave_scene_bpm(&scene_);
        const float tempo_alpha = bpm && wave_scene_beat_stable(&scene_) ? 1.0f : kUnsteadyAlpha;
        const float tempo_y = kMargin - 8.0f;
        const float unit_x = width - kMargin - unit_text_.width;
        DrawLayout(tempo_text_, unit_x - 6.0f - tempo_text_.width, tempo_y, kR, kG, kB, tempo_alpha);
        DrawLayout(unit_text_, unit_x, tempo_y + tempo_text_.baseline - unit_text_.baseline, kR, kG, kB,
                   kSecondaryAlpha);
        float ar = kR, ag = kG, ab = kB;
        wave_scene_accent(&scene_, &ar, &ag, &ab);
        brush_->SetColor(D2D1::ColorF(ar, ag, ab, tempo_alpha));
        const unsigned phase = wave_scene_beat_phase(&scene_) % 4u;
        const float dots_y = tempo_y + tempo_text_.height + 8.0f;
        for (unsigned i = 0; i < 4u; i++) {
            D2D1_ELLIPSE dot = D2D1::Ellipse(
                D2D1::Point2F(width - kMargin - 5.0f - static_cast<float>(3u - i) * 16.0f, dots_y), 4.5f, 4.5f);
            if (bpm && i == phase)
                hud_target_->FillEllipse(dot, brush_);
            else
                hud_target_->DrawEllipse(dot, brush_, 1.2f);
        }

        // Top-left: LED meter (RMS, peak hold, clip lamp), level with the top of the tempo digits.
        const float meter_y = tempo_y + tempo_text_.baseline - 0.7f * kTempoSize;
        const int lit = wave_hud_segments_for_db(wave_scene_rms_db(&scene_));
        const int hold = wave_hud_segments_for_db(wave_scene_hold_db(&scene_)) - 1;
        const bool clipping = wave_scene_clipping(&scene_) != 0;
        const float segment =
            (kMeterWidth - kMeterGap * static_cast<float>(WAVE_HUD_SEGMENTS - 1)) / static_cast<float>(WAVE_HUD_SEGMENTS);
        for (int i = 0; i < WAVE_HUD_SEGMENTS; i++) {
            const float db = wave_hud_db_for_segment(i);
            D2D1_COLOR_F color = db >= WAVE_HUD_RED_DB ? D2D1::ColorF(1.0f, 0.231f, 0.188f)
                               : db >= WAVE_HUD_AMBER_DB ? D2D1::ColorF(1.0f, 0.584f, 0.0f)
                                                         : D2D1::ColorF(0.204f, 0.78f, 0.349f);
            if (i == WAVE_HUD_SEGMENTS - 1)
                color = D2D1::ColorF(1.0f, 0.231f, 0.188f, clipping ? 1.0f : 0.15f);
            else if (i == hold)
                color.a = 1.0f;
            else if (i < lit)
                color.a = 0.85f;
            else
                color = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f);
            const float x = kMargin + static_cast<float>(i) * (segment + kMeterGap);
            brush_->SetColor(color);
            hud_target_->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(x, meter_y, x + segment, meter_y + kMeterHeight), 1.5f, 1.5f), brush_);
        }
        DrawLayout(peak_text_, kMargin, meter_y + kMeterHeight + 8.0f, kR, kG, kB, kSecondaryAlpha);
        if (clipping)
            DrawLayout(clip_text_, kMargin + kMeterWidth + 10.0f, meter_y + kMeterHeight / 2.0f - clip_text_.height / 2.0f,
                       1.0f, 0.231f, 0.188f, 1.0f);

        // Bottom corners: output device and sample rate, time since opening.
        DrawLayout(source_text_, kMargin, height - kMargin - source_text_.height, kR, kG, kB, kSecondaryAlpha);
        if (!recording_)   // it would only be burnt into the video
            DrawLayout(clock_text_, width - kMargin - clock_text_.width, height - kMargin - clock_text_.height, kR, kG,
                       kB, kSecondaryAlpha);
    }
    if (hint)
        DrawLayout(hint_text_, (width - hint_text_.width) / 2.0f, height - kMargin - hint_text_.height, kR, kG, kB,
                   0.7f);
    return hud_target_->EndDraw() != D2DERR_RECREATE_TARGET;
}

void WaveVisualizer::StartPacer()
{
    StopPacer();
    pacer_stop_.store(false);
    frame_pending_.store(false);
    pacer_ = std::thread([this] { PacerMain(); });
}

void WaveVisualizer::StopPacer()
{
    pacer_stop_.store(true);
    if (pacer_.joinable())
        pacer_.join();   // at most one composed frame away
}

// Runs on its own thread: sleeps until the compositor has shown a frame, then asks the UI
// thread for the next one. One request at a time, so a slow frame never builds a backlog.
void WaveVisualizer::PacerMain()
{
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const HWND notify = notify_;
    while (!pacer_stop_.load()) {
        LARGE_INTEGER before, after;
        QueryPerformanceCounter(&before);
        if (FAILED(DwmFlush()))
            Sleep(16);
        QueryPerformanceCounter(&after);
        // The flush returns at once while the display is off: never spin.
        const LONGLONG elapsed_ms = (after.QuadPart - before.QuadPart) * 1000 / frequency.QuadPart;
        if (elapsed_ms < 4)
            Sleep(static_cast<DWORD>(4 - elapsed_ms));
        if (pacer_stop_.load())
            break;
        if (!frame_pending_.exchange(true) && !PostMessageW(notify, kMsgFrame, 0, 0))
            frame_pending_.store(false);
    }
}

LRESULT CALLBACK WaveVisualizer::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto *self = reinterpret_cast<WaveVisualizer *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self && self->hwnd_ == hwnd ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT WaveVisualizer::Handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_KEYDOWN:
        if (lp & 0x40000000)   // auto-repeat
            return 0;
        if (wp == VK_ESCAPE) {
            PostMessageW(notify_, kMsgClose, 0, 0);
        } else if (wp == 'H' && NoModifiers()) {
            hud_hidden_ = !hud_hidden_;
            PostMessageW(notify_, kMsgHudToggled, hud_hidden_ ? 1 : 0, 0);
        } else if (wp == 'R' && NoModifiers()) {
            PostMessageW(notify_, kMsgRecordKey, 0, 0);
        }
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_CLOSE:
        PostMessageW(notify_, kMsgClose, 0, 0);   // the owner hides it
        return 0;
    case WM_DISPLAYCHANGE:
        // The monitor it covers changed size or went away: close instead of guessing.
        PostMessageW(notify_, kMsgClose, 0, 0);
        return 0;
    case WM_SETCURSOR:
        SetCursor(nullptr);   // nothing to point at
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        ValidateRect(hwnd_, nullptr);   // frames come from Frame(), not from paint requests
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace tmt
