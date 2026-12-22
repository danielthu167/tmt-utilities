// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <commctrl.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "SweepScan.h"

namespace tmt {

// The Sweep window: installed programs on the left (search, icons), and for the selected one
// the checklist of what it left behind, with sizes. It starts a program's own uninstaller and
// moves ticked leftovers to the Recycle Bin, both only after a confirmation.
class SweepWindow {
public:
    SweepWindow() = default;
    ~SweepWindow() { Destroy(); }
    SweepWindow(const SweepWindow &) = delete;
    SweepWindow &operator=(const SweepWindow &) = delete;

    // Opens the window, or brings the open one to the front.
    bool Show();
    void Destroy();
    // Opens the window and asks for an executable or a shortcut.
    void ChooseApp();

private:
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);

    void CreateControls();
    void ApplyFont();
    void Layout();
    int Scale(int value) const;

    void ReloadApps();
    void FillApps();
    void SelectApp(const SweepApp &app);
    void OpenPath(const std::wstring &path);
    void StartScan();
    void FillItems();
    void UpdateState();
    void Recheck();
    void SyncCurrent();
    void OnIconsLoaded(LPARAM lp);
    void OnRemoved(LPARAM lp);

    void OnAppsNotify(NMHDR *header);
    void OnItemsNotify(NMHDR *header);
    void OnSelectAll();
    void OnUninstall();
    void OnRemove();

    HWND hwnd_ = nullptr;
    HWND search_ = nullptr, apps_list_ = nullptr, choose_ = nullptr, refresh_ = nullptr, summary_ = nullptr;
    HWND hint_ = nullptr, items_list_ = nullptr, select_all_ = nullptr, total_ = nullptr;
    HWND uninstall_ = nullptr, remove_ = nullptr;
    HFONT font_ = nullptr;

    std::vector<SweepApp> apps_;       // every Uninstall entry (hidden ones too)
    std::vector<int> app_icons_;       // image list index per apps_ entry
    SweepApp current_;                 // the program the checklist is about
    bool has_current_ = false;
    std::vector<SweepItem> items_;

    bool filling_ = false;             // list notifications caused by our own changes
    bool scanning_ = false;
    bool pending_uninstall_ = false;   // an uninstaller was started for current_
    bool uninstaller_exited_ = false;
    bool just_uninstalled_ = false;
    bool removing_ = false;            // a worker is removing rows; the window is disabled
    unsigned generation_ = 0;          // drops results of scans that were overtaken
    unsigned icon_generation_ = 0;     // drops icons read for an older program list
    unsigned uninstall_serial_ = 0;
};

} // namespace tmt
