# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(hub-core STATIC
  core/hub_catalog.c
  core/hub_defaults.c
  core/hub_ipc.c
  core/hub_migrate.c
  core/hub_wire.c
  core/circuit_geom.c)
target_include_directories(hub-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(hub-core)
# Hub is not a hot path: only the app catalog is shared C; detecting and opening apps uses
# AppKit (macOS) / Win32 (later) in the app layer.
set_target_properties(hub-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
