// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Only HWND, HICON and UINT are used, so this header has no module core dependency. Off Windows
// (a syntax check on another OS) small stand-ins replace <windows.h>.
#ifdef _WIN32
#include <windows.h>
#else
typedef void *HWND;
typedef void *HICON;
typedef unsigned int UINT;
#endif

struct HubWire;   // modules/hub/core/hub_wire.h: the payload of a peer message

namespace tmt {

// One tray menu row. The host turns a tree of these into a popup menu.
struct MenuEntry {
    enum Kind { Item, Separator, Submenu };
    Kind kind = Item;
    UINT id = 0;              // command id returned to OnCommand (Item)
    std::wstring text;        // Item and Submenu
    bool checked = false;
    bool grayed = false;
    std::vector<MenuEntry> children;   // Submenu

    static MenuEntry MakeItem(UINT id, std::wstring text, bool checked = false, bool grayed = false)
    {
        MenuEntry e;
        e.id = id;
        e.text = std::move(text);
        e.checked = checked;
        e.grayed = grayed;
        return e;
    }
    static MenuEntry MakeSeparator()
    {
        MenuEntry e;
        e.kind = Separator;
        return e;
    }
    static MenuEntry MakeSubmenu(std::wstring text, std::vector<MenuEntry> children)
    {
        MenuEntry e;
        e.kind = Submenu;
        e.text = std::move(text);
        e.children = std::move(children);
        return e;
    }
};

// What a controller may ask of the host.
class ModuleHost {
public:
    virtual ~ModuleHost() = default;
    // The controller's Tooltip() changed. May be called from any thread.
    virtual void TooltipChanged() = 0;
    // The controller's TrayIcon() changed. May be called from any thread; the host re-reads
    // TrayIcon() on its UI thread.
    virtual void IconChanged() = 0;
    // The product icon at the tray's size for the current DPI (owned by the host, valid until
    // the next IconChanged()); nullptr while it is not loaded. UI thread only.
    virtual HICON BaseIcon() const = 0;
};

// One tray app's module logic. The host (TrayApp) owns the window, the tray icon, the message
// loop, the startup entry and About; a controller owns everything the module adds.
class ModuleController {
public:
    virtual ~ModuleController() = default;
    // Starts the module. `window` is the host's hidden window (owner for dialogs).
    virtual bool Create(ModuleHost *host, HWND window) = 0;
    // Stops background work. Idempotent; called on logoff and before the window goes away.
    virtual void Shutdown() = 0;
    // Writes the tray tooltip (NUL-terminated, at most `capacity` units including the NUL)
    // into `out` without allocating; called on every changed tick, possibly from a worker
    // thread. Returns false, leaving `out` untouched, when there is no text yet (the host
    // keeps the current tip). Returns true with an empty string for "show the app name".
    virtual bool Tooltip(wchar_t *out, size_t capacity) = 0;
    // Module rows at the top of the tray menu (the host adds startup, About and Exit).
    virtual std::vector<MenuEntry> MenuEntries() = 0;
    // A menu command the host does not own; ids that are not the module's are ignored.
    virtual void OnCommand(UINT id) = 0;
    // A left-click (select / key-select) on the tray icon. Return true when the module handled
    // it (for example by opening its own window); false lets the host open the tray menu.
    // A right-click always opens the menu and does not call this.
    virtual bool OnTrayClick() { return false; }
    // A message from another TMT app that is not the Hub's business: `message` is a HubMessage
    // (the HUB_MSG_REC_* ones between Wave and Rec), `sender` the window the message names as
    // its origin. Anyone running as the user can send these: check before acting on one.
    virtual void OnPeerMessage(int /*message*/, const HubWire * /*wire*/, HWND /*sender*/) {}
    // The system resumed from sleep.
    virtual void OnResume() {}
    // The system clock or time zone changed (WM_TIMECHANGE).
    virtual void OnTimeChange() {}
    // The tray icon to show, owned by the controller and valid until the controller calls
    // IconChanged() again or shuts down; nullptr shows the product icon. UI thread only.
    // Rebuild it from host->BaseIcon() inside OnIconReset(): the base icon changes size when
    // Explorer restarts.
    virtual HICON TrayIcon() { return nullptr; }
    // The host reloaded its base icon (Explorer restarted); drop icons built from the old one.
    virtual void OnIconReset() {}
};

} // namespace tmt
