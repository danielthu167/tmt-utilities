// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <atomic>
#include <string>
#include <thread>

extern "C" {
#include "wave_scene.h"
}

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11Buffer;
struct ID3D11VertexShader;
struct ID3D11PixelShader;
struct ID3D11InputLayout;
struct ID3D11BlendState;
struct ID3D11RasterizerState;
struct IDXGISwapChain1;
struct ID2D1Factory;
struct ID2D1RenderTarget;
struct ID2D1SolidColorBrush;
struct IDWriteFactory;
struct IDWriteTextFormat;
struct IDWriteTextLayout;

namespace tmt {

// Wave's fullscreen visualizer: the scrolling spectrum terrain with sparkles (the scene comes
// from the portable core, drawn here with Direct3D 11 and additive blending) and the corner
// readouts (LED level meter, peak / RMS in dBFS, tempo with beat dots, output device, time)
// drawn over it with Direct2D. It covers one monitor, takes the keyboard while shown (Esc or
// a double-click closes it, H hides the readouts, R asks the owner to record this screen) and
// owns every graphics object only while shown. While a recording runs a small "REC" badge sits
// at the top centre in its own window, which is kept out of screen captures. A small pacing thread waits for the compositor and posts one frame request per
// composed frame; all drawing happens on the UI thread.
class WaveVisualizer {
public:
    // Posted to the notify window.
    static constexpr UINT kMsgFrame = WM_APP + 41;       // time to call Frame()
    static constexpr UINT kMsgClose = WM_APP + 42;       // the user asked to close
    static constexpr UINT kMsgHudToggled = WM_APP + 43;  // wParam: 1 when the readouts are now hidden
    static constexpr UINT kMsgRecordKey = WM_APP + 44;   // R was pressed (no modifiers, no repeat)

    struct Labels {
        std::wstring peak, rms, dbfs, clip, bpm, hint;
        std::wstring recording;   // the badge, with %ls for the recording time
    };

    WaveVisualizer();
    WaveVisualizer(const WaveVisualizer &) = delete;
    WaveVisualizer &operator=(const WaveVisualizer &) = delete;
    ~WaveVisualizer();

    // Opens on `monitor` (a monitor rectangle in screen pixels). False when the graphics
    // device or the window cannot be made; nothing is left open then.
    bool Show(HWND notify, const RECT &monitor, const Labels &labels, bool sparkles, bool hud_hidden);
    void Hide();
    bool visible() const { return hwnd_ != nullptr; }
    HWND window() const { return hwnd_; }
    void SetSparkles(bool enabled) { scene_.sparkles = enabled ? 1 : 0; }
    void SetHudHidden(bool hidden) { hud_hidden_ = hidden; }
    // Shows or removes the recording badge and restarts its clock. While it is set the time
    // readout in the corner is hidden: it would only be burnt into the video.
    void SetRecording(bool recording);
    bool recording() const { return recording_; }
    // The badge window; nullptr when there is none (not recording, or it could not be kept
    // out of screen captures and was therefore not shown).
    HWND badge() const { return badge_; }

    // The notify window got kMsgFrame: the pacing thread may post the next one.
    void FrameDelivered() { frame_pending_.store(false); }
    // Advances the scene by `elapsed_ms` and presents one frame. False when the graphics
    // device was lost: the caller hides the visualizer.
    bool Frame(unsigned elapsed_ms);

private:
    struct HudText {
        wchar_t text[160] = L"";
        IDWriteTextLayout *layout = nullptr;
        float width = 0.0f, height = 0.0f, baseline = 0.0f;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK BadgeProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void CreateBadge();
    void DestroyBadge();
    void UpdateBadgeText();
    void PaintBadge(HDC dc);
    bool CreateDevice();
    bool CreatePipeline();
    bool CreateHud();
    void ReleaseGraphics();
    void SetText(HudText &slot, const wchar_t *text, IDWriteTextFormat *format);
    void UpdateHudTexts();
    void DrawScene();
    bool DrawHud();
    void DrawLayout(const HudText &slot, float x, float y, float r, float g, float b, float alpha);
    void StartPacer();
    void StopPacer();
    void PacerMain();

    HWND hwnd_ = nullptr;
    HWND notify_ = nullptr;
    Labels labels_;
    bool hud_hidden_ = false;
    UINT width_ = 0, height_ = 0;   // pixels
    float scale_ = 1.0f;            // monitor scale: the readouts are laid out in 96-dpi units
    double shown_ms_ = 0.0;
    double hud_text_ms_ = 0.0;      // since the readout texts were last rebuilt
    double device_ms_ = 0.0;        // since the output device name was last read
    char device_name_[128] = "";
    bool recording_ = false;
    double record_ms_ = 0.0;        // since the recording badge went up
    HWND badge_ = nullptr;
    HFONT badge_font_ = nullptr;
    wchar_t badge_text_[96] = L"";

    WaveScene scene_;

    ID3D11Device *device_ = nullptr;
    ID3D11DeviceContext *context_ = nullptr;
    IDXGISwapChain1 *swap_chain_ = nullptr;
    ID3D11RenderTargetView *target_view_ = nullptr;
    ID3D11Buffer *vertex_buffer_ = nullptr;
    ID3D11Buffer *constants_ = nullptr;
    ID3D11VertexShader *vertex_shader_ = nullptr;
    ID3D11PixelShader *pixel_shader_ = nullptr;
    ID3D11InputLayout *input_layout_ = nullptr;
    ID3D11BlendState *blend_ = nullptr;
    ID3D11RasterizerState *rasterizer_ = nullptr;

    ID2D1Factory *d2d_factory_ = nullptr;
    ID2D1RenderTarget *hud_target_ = nullptr;
    ID2D1SolidColorBrush *brush_ = nullptr;
    IDWriteFactory *dwrite_ = nullptr;
    IDWriteTextFormat *format_small_ = nullptr;    // peak / RMS numbers
    IDWriteTextFormat *format_label_ = nullptr;    // device, time, BPM unit
    IDWriteTextFormat *format_clip_ = nullptr;
    IDWriteTextFormat *format_tempo_ = nullptr;
    IDWriteTextFormat *format_hint_ = nullptr;
    HudText peak_text_, clip_text_, tempo_text_, unit_text_, source_text_, clock_text_, hint_text_;

    std::thread pacer_;
    std::atomic<bool> pacer_stop_{false};
    std::atomic<bool> frame_pending_{false};
};

} // namespace tmt
