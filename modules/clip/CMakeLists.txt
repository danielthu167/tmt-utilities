# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(clip-core STATIC
  core/clip_color.c
  core/clip_dib.c
  core/clip_format.c
  core/clip_hash.c
  core/clip_history.c
  core/clip_kind.c
  core/clip_paste.c
  core/clip_remote.c
  core/clip_search.c
  core/clip_selection.c
  core/clip_store.c
  core/clip_terminal.c
  core/clip_text.c)
target_include_directories(clip-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(clip-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(clip-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
# clip_color uses <math.h>; libm is separate outside Apple/MSVC runtimes.
if(UNIX AND NOT APPLE)
  target_link_libraries(clip-core PUBLIC m)
endif()

if(APPLE)
  add_library(clip-platform STATIC
    platform/macos/clip_files_macos.c
    platform/macos/ClipPasteboardWatcher.m
    platform/macos/ClipTerminalPaste.m)
  target_include_directories(clip-platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform ${CMAKE_CURRENT_SOURCE_DIR}/platform/macos)
  target_link_libraries(clip-platform PUBLIC clip-core "-framework AppKit" "-framework ImageIO"
    "-framework UniformTypeIdentifiers")
  set_source_files_properties(platform/macos/ClipPasteboardWatcher.m PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  tmt_set_warnings(clip-platform)
  set_source_files_properties(platform/macos/ClipTerminalPaste.m PROPERTIES COMPILE_OPTIONS -fobjc-arc)
elseif(WIN32)
  add_library(clip-platform STATIC
    platform/windows/clip_files_windows.c
    platform/windows/clip_hdrop_windows.c
    platform/windows/clip_image_windows.c
    platform/windows/clip_secret_windows.c
    platform/windows/clip_watcher_windows.c)
  target_include_directories(clip-platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform ${CMAKE_CURRENT_SOURCE_DIR}/platform/windows)
  target_compile_definitions(clip-platform PRIVATE _WIN32_WINNT=0x0A00 UNICODE _UNICODE
    "TMT_BUNDLE_ID=\"${TMT_BUNDLE_ID}\"")
  target_link_libraries(clip-platform PUBLIC clip-core user32 shell32 crypt32 advapi32 ole32 windowscodecs)
  tmt_set_warnings(clip-platform)
endif()
