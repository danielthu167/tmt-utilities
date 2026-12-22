# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(rec-core STATIC
  core/rec_filename.c
  core/rec_time.c
  core/rec_size.c
  core/rec_session.c
  core/rec_quick.c
  core/rec_audio.c
  core/rec_budget.c)
target_include_directories(rec-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(rec-core)
# Core stays C99 (portable to MSVC); recording itself lives in the app layer.
set_target_properties(rec-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
