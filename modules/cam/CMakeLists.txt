# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(cam-core STATIC
  core/cam_state.c)
target_include_directories(cam-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(cam-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(cam-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)

if(APPLE)
  add_library(cam-platform STATIC
    platform/macos/cam_macos.c)
  target_link_libraries(cam-platform PUBLIC cam-core "-framework CoreMediaIO" "-framework CoreFoundation")
elseif(WIN32)
  add_library(cam-platform STATIC
    platform/windows/cam_windows.c)
  target_link_libraries(cam-platform PUBLIC cam-core advapi32 setupapi user32)
endif()
if(TARGET cam-platform)
  target_include_directories(cam-platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform)
  tmt_set_warnings(cam-platform)
endif()
