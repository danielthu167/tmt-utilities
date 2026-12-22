// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <vector>

#include "ModuleController.h"
#include "SweepWindow.h"

namespace tmt {

// Sweep: the tray side. A click on the icon opens the Sweep window (installed programs, the
// checklist of what one leaves behind); the menu also offers picking an app as a file and the
// Windows "Apps & features" page. All the work is in SweepWindow and SweepScan.
class SweepController : public ModuleController {
public:
    SweepController() = default;
    ~SweepController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    bool OnTrayClick() override;

private:
    HWND window_ = nullptr;     // the host's window
    bool com_inited_ = false;
    SweepWindow sweep_;
};

} // namespace tmt
