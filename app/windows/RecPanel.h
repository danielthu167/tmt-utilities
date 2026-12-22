// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace tmt {

// The small start panel: what to record (screen, window, area), which sounds, and Record.
// It only reports what the user chose; the controller owns the picking and the recording.
// Esc or the close box closes it, Enter records.
class RecPanel {
public:
    enum Mode { Screen = 0, Window = 1, Area = 2 };
    struct Events {
        std::function<void(Mode)> mode;      // a mode button was clicked (also the current one: pick again)
        std::function<void()> audio;         // a sound checkbox changed
        std::function<void()> record;
        std::function<void()> close;         // the handler destroys the panel
    };

    RecPanel() = default;
    RecPanel(const RecPanel &) = delete;
    RecPanel &operator=(const RecPanel &) = delete;
    ~RecPanel() { Destroy(); }

    bool Create(Mode mode, bool system_audio, bool microphone, Events events);
    void Destroy();
    bool IsOpen() const { return window_ != nullptr; }
    HWND Handle() const { return window_; }
    void SetVisible(bool visible);
    void SetSummary(const std::wstring &text);
    void SetRecordEnabled(bool enabled);

    Mode mode() const { return mode_; }
    bool system_audio() const { return system_audio_; }
    bool microphone() const { return microphone_; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK ChildProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT OnCommand(int id);
    HWND AddButton(int id, const std::wstring &text, DWORD style, int x, int y, int width, int height);

    HWND window_ = nullptr;
    HWND summary_ = nullptr, record_ = nullptr;
    HFONT font_ = nullptr;
    Mode mode_ = Screen;
    bool system_audio_ = true, microphone_ = false;
    Events events_;
};

} // namespace tmt
