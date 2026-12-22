# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(sweep-core STATIC
  core/sweep_match.c
  core/sweep_system.c
  core/sweep_win.c)
target_include_directories(sweep-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(sweep-core)
# Core stays C99 (portable to MSVC). Sweep is not a hot path, so the OS work
# (directory listing, sizes, Trash) lives in the app layer with high-level APIs.
set_target_properties(sweep-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
