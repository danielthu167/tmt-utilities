// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <memory>
#include <string>

#include "ModuleController.h"

namespace tmt {

// The controller for a product id (`pulse`, ...), or null when this build carries no
// controller with that id.
std::unique_ptr<ModuleController> CreateController(const std::wstring &product_id);

} // namespace tmt
