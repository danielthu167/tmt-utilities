# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(mic-core STATIC
  core/mic_state.c)
target_include_directories(mic-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(mic-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(mic-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)

if(APPLE)
  add_library(mic-platform STATIC
    platform/macos/mic_macos.c)
  target_link_libraries(mic-platform PUBLIC mic-core "-framework CoreAudio")
elseif(WIN32)
  add_library(mic-platform STATIC
    platform/windows/mic_windows.c)
  target_link_libraries(mic-platform PUBLIC mic-core ole32 uuid user32)
endif()
if(TARGET mic-platform)
  target_include_directories(mic-platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform)
  tmt_set_warnings(mic-platform)
endif()
