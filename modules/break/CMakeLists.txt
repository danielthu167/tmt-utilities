# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(break-core STATIC
  core/break_format.c
  core/break_timer.c
  core/break_stats.c
  core/break_content.c
  core/break_fullscreen.c)
target_include_directories(break-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(break-core)
# Core stays C99 (portable to MSVC). Break is not a hot path: idle, call, sharing and fullscreen
# signals and every window live in the app layer.
set_target_properties(break-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
