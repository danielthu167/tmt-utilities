// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "Products.h"

#ifdef TMT_CONTROLLER_PULSE
#include "PulseController.h"
#endif
#ifdef TMT_CONTROLLER_BREAK
#include "BreakController.h"
#endif
#ifdef TMT_CONTROLLER_CAL
#include "CalController.h"
#endif
#ifdef TMT_CONTROLLER_MIC
#include "MicController.h"
#endif
#ifdef TMT_CONTROLLER_CAM
#include "CamController.h"
#endif
#ifdef TMT_CONTROLLER_WAVE
#include "WaveController.h"
#endif
#ifdef TMT_CONTROLLER_SWEEP
#include "SweepController.h"
#endif
#ifdef TMT_CONTROLLER_REC
#include "RecController.h"
#endif
#ifdef TMT_CONTROLLER_HUB
#include "HubController.h"
#endif
#ifdef TMT_CONTROLLER_CLIP
#include "ClipController.h"
#endif
#ifdef TMT_CONTROLLER_SNAP
#include "SnapController.h"
#endif
#ifdef TMT_CONTROLLER_TERM
#include "TermController.h"
#endif

namespace tmt {

// Which controllers are compiled in is decided by CMake: app/windows/CMakeLists.txt adds the
// controller's sources for the product (cmake/windows_products.cmake) and defines
// TMT_CONTROLLER_<ID> for it through target_compile_definitions.
std::unique_ptr<ModuleController> CreateController(const std::wstring &product_id)
{
#ifdef TMT_CONTROLLER_PULSE
    if (product_id == L"pulse")
        return std::make_unique<PulseController>(product_id);
#endif
#ifdef TMT_CONTROLLER_BREAK
    if (product_id == L"break")
        return std::make_unique<BreakController>(product_id);
#endif
#ifdef TMT_CONTROLLER_CAL
    if (product_id == L"cal")
        return std::make_unique<CalController>(product_id);
#endif
#ifdef TMT_CONTROLLER_MIC
    if (product_id == L"mic")
        return std::make_unique<MicController>();
#endif
#ifdef TMT_CONTROLLER_CAM
    if (product_id == L"cam")
        return std::make_unique<CamController>();
#endif
#ifdef TMT_CONTROLLER_WAVE
    if (product_id == L"wave")
        return std::make_unique<WaveController>();
#endif
#ifdef TMT_CONTROLLER_SWEEP
    if (product_id == L"sweep")
        return std::make_unique<SweepController>();
#endif
#ifdef TMT_CONTROLLER_REC
    if (product_id == L"rec")
        return std::make_unique<RecController>(product_id);
#endif
#ifdef TMT_CONTROLLER_HUB
    if (product_id == L"hub")
        return std::make_unique<HubController>();
#endif
#ifdef TMT_CONTROLLER_CLIP
    if (product_id == L"clip")
        return std::make_unique<ClipController>();
#endif
#ifdef TMT_CONTROLLER_SNAP
    if (product_id == L"snap")
        return std::make_unique<SnapController>();
#endif
#ifdef TMT_CONTROLLER_TERM
    if (product_id == L"term")
        return std::make_unique<TermController>(product_id);
#endif
    (void)product_id;
    return nullptr;
}

} // namespace tmt
