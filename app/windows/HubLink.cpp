// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "HubLink.h"

#include <atomic>
#include <cstring>
#include <utility>

#include "Strings.h"

namespace tmt {
namespace {

// Wake-up only: the messages wait in queue_. Any program can post this, so it carries nothing.
const UINT kDeliver = WM_APP + 20;
const UINT kAnnounceState = WM_APP + 21;   // posted by SetModuleState: announce on the UI thread
const UINT kQuery = WM_APP + 22;           // sent by Query: the answer is the return value
const DWORD kSendTimeoutMs = 200;
// More waiting messages than any TMT app sends in one go: the rest of a flood is refused.
const size_t kQueueMax = 64;

// A Query answer: the marker in the upper half of the low 32 bits, then the status.
const DWORD_PTR kQueryMarker = 0x544D0000;
const DWORD_PTR kQueryMarkerMask = 0xFFFF0000;
const DWORD_PTR kQueryStateMask = 0xFF;
const DWORD_PTR kQueryIcon = 0x100;
const DWORD_PTR kQueryRecording = 0x200;

// Module side: what SetModuleState / SetModuleRecording last set, and the link window that
// announces it.
std::atomic<int> g_module_state{HUB_STATE_NONE};
std::atomic<bool> g_module_recording{false};
std::atomic<HWND> g_module_window{nullptr};

// Only the messages the Windows side handles.
bool Accepts(ULONG_PTR value, HubMessage *out)
{
    switch (value) {
    case HUB_MSG_ANNOUNCE:
    case HUB_MSG_REQUEST:
    case HUB_MSG_SET_ICON:
    case HUB_MSG_REC_TOGGLE:
    case HUB_MSG_REC_STOP:
    case HUB_MSG_REC_STATE:
    case HUB_MSG_SET_LANGUAGE:
    case HUB_MSG_LANGUAGE_DEFERRED:
        *out = static_cast<HubMessage>(value);
        return true;
    default:
        return false;
    }
}

} // namespace

std::wstring HubLink::HubName()
{
#if TMT_IS_BETA
    return L"TMT Utilities Beta";
#else
    return L"TMT Utilities";
#endif
}

bool HubLink::Create(HINSTANCE instance, Handler handler)
{
    handler_ = std::move(handler);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kHubLinkClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    hwnd_ = CreateWindowExW(0, kHubLinkClass, TMT_APP_NAME_W, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
    if (!hwnd_)
        return false;
    if (!handler_) {
        // A module announces itself at start, from the message loop rather than from Create.
        Pending start = {HUB_MSG_REQUEST, HubWire(), nullptr};
        hub_wire_init(&start.wire);
        Enqueue(start);
        g_module_window.store(hwnd_);
    }
    return true;
}

// Queues one message and wakes the window. False when the queue is full or the wake-up could
// not be posted (the message is then not kept).
bool HubLink::Enqueue(const Pending &pending)
{
    if (!hwnd_)
        return false;
    {
        std::lock_guard<std::mutex> guard(lock_);
        if (queue_.size() >= kQueueMax)
            return false;
        queue_.push_back(pending);
    }
    if (PostMessageW(hwnd_, kDeliver, 0, 0))
        return true;
    std::lock_guard<std::mutex> guard(lock_);
    if (!queue_.empty())
        queue_.pop_back();
    return false;
}

void HubLink::SetModuleRecording(bool recording)
{
    g_module_recording.store(recording);
}

void HubLink::SetModuleState(HubAppState state)
{
    if (g_module_state.exchange(static_cast<int>(state)) == static_cast<int>(state))
        return;
    if (HWND window = g_module_window.load())
        PostMessageW(window, kAnnounceState, 0, 0);
}

void HubLink::Destroy()
{
    if (hwnd_) {
        HWND hwnd = hwnd_;
        hwnd_ = nullptr;
        HWND expected = hwnd;
        g_module_window.compare_exchange_strong(expected, nullptr);
        DestroyWindow(hwnd);
        std::lock_guard<std::mutex> guard(lock_);
        queue_.clear();
    }
}

bool HubLink::Send(const std::wstring &target_name, HubMessage message, const HubWire &wire, HWND from)
{
    HWND target = FindWindowExW(HWND_MESSAGE, nullptr, kHubLinkClass, target_name.c_str());
    return target && SendTo(target, message, wire, from);
}

HWND HubLink::ModuleWindow()
{
    return g_module_window.load();
}

bool HubLink::SendTo(HWND target, HubMessage message, const HubWire &wire, HWND from)
{
    char bytes[HUB_WIRE_MAX_BYTES];
    int len = hub_wire_encode(&wire, bytes, sizeof(bytes));
    if (len < 0 || !target)
        return false;
    COPYDATASTRUCT data = {};
    data.dwData = static_cast<ULONG_PTR>(message);
    data.cbData = static_cast<DWORD>(len);
    data.lpData = bytes;
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(target, WM_COPYDATA, reinterpret_cast<WPARAM>(from), reinterpret_cast<LPARAM>(&data),
                               SMTO_ABORTIFHUNG, kSendTimeoutMs, &result) != 0;
}

bool HubLink::Query(HWND target, HubLinkStatus *out)
{
    DWORD_PTR result = 0;
    if (!target || !out ||
        !SendMessageTimeoutW(target, kQuery, 0, 0, SMTO_ABORTIFHUNG, kSendTimeoutMs, &result) ||
        (result & kQueryMarkerMask) != kQueryMarker || (result & kQueryStateMask) > static_cast<DWORD_PTR>(HUB_STATE_CAM_IN_USE))
        return false;
    out->icon = (result & kQueryIcon) != 0;
    out->recording = (result & kQueryRecording) != 0;
    out->state = static_cast<HubAppState>(result & kQueryStateMask);
    return true;
}

LRESULT CALLBACK HubLink::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto *self = reinterpret_cast<HubLink *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->Handle(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT HubLink::Handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_COPYDATA) {
        const auto *data = reinterpret_cast<const COPYDATASTRUCT *>(lp);
        HubMessage message;
        if (!data || !data->lpData || data->cbData > HUB_WIRE_MAX_BYTES || !Accepts(data->dwData, &message))
            return FALSE;
        Pending pending;
        pending.message = message;
        pending.sender = reinterpret_cast<HWND>(wp);   // what the sender claims, nothing more
        if (hub_wire_decode(static_cast<const char *>(data->lpData), data->cbData, &pending.wire) != 0)
            return FALSE;
        // Decode only here; the work runs from the wake-up message (see the class comment).
        return Enqueue(pending) ? TRUE : FALSE;
    }
    if (msg == kQuery) {
        // Module side only: the status this process stands for, straight from its own state.
        if (handler_)
            return 0;
        DWORD_PTR answer = kQueryMarker | (static_cast<DWORD_PTR>(g_module_state.load()) & kQueryStateMask);
        if (!icon_get_ || icon_get_())
            answer |= kQueryIcon;
        if (g_module_recording.load())
            answer |= kQueryRecording;
        return static_cast<LRESULT>(answer);
    }
    if (msg == kAnnounceState) {
        if (!handler_)
            Announce();
        return 0;
    }
    if (msg == kDeliver) {
        // wParam and lParam are ignored on purpose; a stray wake-up finds nothing queued.
        std::deque<Pending> ready;
        {
            std::lock_guard<std::mutex> guard(lock_);
            ready.swap(queue_);
        }
        for (const Pending &pending : ready) {
            if (!hwnd_)
                break;   // a handler shut the link down
            Dispatch(pending.message, pending.wire, pending.sender);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void HubLink::Dispatch(HubMessage message, const HubWire &wire, HWND sender)
{
    if (handler_) {
        handler_(message, wire, sender);
        return;
    }
    // Module side. SET_ICON shows or hides the tray icon (the Hub's switch) and the answer
    // reports the new state; the language follows the OS UI language, so a language change is
    // always deferred.
    switch (message) {
    case HUB_MSG_SET_ICON: {
        const char *icon = hub_wire_get(&wire, HUB_KEY_ICON);
        if (icon && icon_set_)
            icon_set_(std::strcmp(icon, "0") != 0);
        Announce();
        break;
    }
    case HUB_MSG_REQUEST:
        Announce();
        break;
    case HUB_MSG_SET_LANGUAGE: {
        HubWire reply;
        hub_wire_init(&reply);
        hub_wire_set(&reply, HUB_KEY_APP, WideToUtf8(TMT_PRODUCT_ID_W).c_str());
        HubLink::Send(HubName(), HUB_MSG_LANGUAGE_DEFERRED, reply, hwnd_);
        break;
    }
    case HUB_MSG_REC_TOGGLE:
    case HUB_MSG_REC_STOP:
    case HUB_MSG_REC_STATE:
        if (peer_handler_)
            peer_handler_(message, wire, sender);
        break;
    default:
        break;
    }
}

void HubLink::Announce()
{
    HubWire wire;
    hub_wire_init(&wire);
    hub_wire_set(&wire, HUB_KEY_APP, WideToUtf8(TMT_PRODUCT_ID_W).c_str());
    hub_wire_set(&wire, HUB_KEY_ICON, !icon_get_ || icon_get_() ? "1" : "0");
    hub_wire_set(&wire, HUB_KEY_STATE, hub_state_name(static_cast<HubAppState>(g_module_state.load())));
    HubLink::Send(HubName(), HUB_MSG_ANNOUNCE, wire, hwnd_);
}

} // namespace tmt
