// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <deque>
#include <functional>
#include <mutex>
#include <string>

extern "C" {
#include "hub_ipc.h"
#include "hub_wire.h"
}

namespace tmt {

// Window class of every link window.
const wchar_t kHubLinkClass[] = L"TMTHubLink";

// The local Hub channel on Windows. Every TMT app owns one message-only window of class
// TMTHubLink titled with its channel app name ("TMT Pulse", "TMT Pulse Beta", "TMT Utilities"),
// so prod and beta never reach each other. A message is a WM_COPYDATA: dwData is the HubMessage,
// lpData the hub_wire payload, and wParam the window the sender names as its own.
//
// What a message proves: nothing. Any program running as the same user can send one (as with
// the macOS distributed notifications), and it chooses all three values, wParam included.
// So status is never taken from a message. ANNOUNCE and REC_STATE only say "ask me": the
// receiver finds the app's link window itself, checks that it belongs to the installed exe
// (image path, AppPeers.h) and reads the status with Query(), whose answer is the return value
// of a message that process handled. Requests (REQUEST, SET_ICON, SET_LANGUAGE, REC_*) are
// acted on whoever sent them: they can show or hide a tray icon and end a quick recording, and
// Rec starts one only while a window of the installed TMT Wave is in the foreground.
// Not covered: a program that runs code inside a TMT app's process answers as that app.
//
// The WM_COPYDATA handler only decodes and queues the message (in this process; the posted
// message that wakes the window carries no data); the work, and any reply, runs from there, so
// two apps never block each other. Query() is the one synchronous call: its handler reads
// three values and returns.
struct HubLinkStatus {
    bool icon = true;                    // the app's tray icon is shown
    HubAppState state = HUB_STATE_NONE;  // Mic / Cam
    bool recording = false;              // Rec: a recording is running
};

class HubLink {
public:
    // Receives each accepted message on the UI thread. Without one the link answers like a
    // module app (REQUEST/SET_ICON -> ANNOUNCE, SET_LANGUAGE -> LANGUAGE_DEFERRED). `sender` is
    // the window the message names as its origin: a claim, not a fact (see above).
    using Handler = std::function<void(HubMessage message, const HubWire &wire, HWND sender)>;
    // Module side: whether the app's tray icon is shown, and how the Hub's switch changes it.
    using IconGetter = std::function<bool()>;
    using IconSetter = std::function<void(bool shown)>;

    HubLink() = default;
    HubLink(const HubLink &) = delete;
    HubLink &operator=(const HubLink &) = delete;
    ~HubLink() { Destroy(); }

    // Creates the window; a module (no handler) announces itself once the loop runs.
    bool Create(HINSTANCE instance, Handler handler = nullptr);
    // Module side, before Create: SET_ICON calls `set`; every ANNOUNCE reports `get`.
    void SetIconHandlers(IconGetter get, IconSetter set)
    {
        icon_get_ = std::move(get);
        icon_set_ = std::move(set);
    }
    // Module side, before Create: receives the messages between module apps (REC_TOGGLE,
    // REC_STOP, REC_STATE) on the UI thread. Without one they are dropped.
    void SetPeerHandler(Handler handler) { peer_handler_ = std::move(handler); }
    void Destroy();
    HWND window() const { return hwnd_; }

    // Sends to the app whose link window is titled `target_name`. False when it is not running,
    // hangs, or the payload does not encode. `from` goes in wParam.
    static bool Send(const std::wstring &target_name, HubMessage message, const HubWire &wire, HWND from);

    // Sends to one link window (found and checked by the caller). False when it hangs or the
    // payload does not encode.
    static bool SendTo(HWND target, HubMessage message, const HubWire &wire, HWND from);
    // Asks a module's link window (found and checked by the caller) for its status. False when
    // it hangs or is not a link window that answers (a Hub, an app older than this call).
    static bool Query(HWND target, HubLinkStatus *out);
    // Module side: this app's own link window (the `from` of what it sends), or nullptr.
    static HWND ModuleWindow();

    // "TMT Utilities" (+ " Beta" on the beta channel).
    static std::wstring HubName();

    // Module side (Mic, Cam): the state every ANNOUNCE reports, HUB_STATE_NONE until set. A
    // change is announced to the Hub at once when the link is up. May be called from any thread.
    static void SetModuleState(HubAppState state);
    // Module side (Rec): whether a recording runs, as Query() reports it. Any thread.
    static void SetModuleRecording(bool recording);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    struct Pending {
        HubMessage message;
        HubWire wire;
        HWND sender;
    };

    void Dispatch(HubMessage message, const HubWire &wire, HWND sender);
    void Announce();
    bool Enqueue(const Pending &pending);

    HWND hwnd_ = nullptr;
    std::mutex lock_;              // guards queue_
    std::deque<Pending> queue_;    // decoded messages waiting for the wake-up message
    Handler handler_;
    Handler peer_handler_;
    IconGetter icon_get_;
    IconSetter icon_set_;
};

} // namespace tmt
