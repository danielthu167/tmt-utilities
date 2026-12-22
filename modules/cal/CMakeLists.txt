# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(cal-core STATIC
  core/cal_date.c
  core/cal_astro.c
  core/cal_lunar.c
  core/cal_canchi.c
  core/cal_term.c
  core/cal_holiday.c)
target_include_directories(cal-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(cal-core)
if(UNIX AND NOT APPLE)
  target_link_libraries(cal-core PUBLIC m)
endif()
# Core stays C99 (portable to MSVC) and holds all calendar math; UI in the app layer.
set_target_properties(cal-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
