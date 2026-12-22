# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(snap-core STATIC
  core/snap_geometry.c
  core/snap_filename.c
  core/snap_loupe.c
  core/snap_window.c
  core/snap_output.c
  core/snap_receipt.c
  core/snap_cli.c
  core/snap_shortcut.c)
target_include_directories(snap-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(snap-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(snap-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(UNIX AND NOT APPLE)
  target_link_libraries(snap-core PUBLIC m)
endif()

if(APPLE)
  add_library(snap-platform STATIC
    platform/macos/snap_macos.m
    platform/macos/snap_live_macos.m)
  target_include_directories(snap-platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform ${CMAKE_CURRENT_SOURCE_DIR}/platform/macos)
  # ScreenCaptureKit exists since 12.3; macOS 14-only symbols are weak-linked
  # automatically under the 13.0 deployment target and guarded by @available.
  target_link_libraries(snap-platform PUBLIC snap-core
    "-framework AppKit" "-framework Accelerate" "-framework ScreenCaptureKit" "-framework ImageIO" "-framework CoreGraphics"
    "-framework CoreMedia" "-framework CoreVideo" "-framework IOSurface")
  set_source_files_properties(platform/macos/snap_macos.m platform/macos/snap_live_macos.m
    PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  tmt_set_warnings(snap-platform)
elseif(WIN32)
  add_library(snap-platform STATIC
    platform/windows/snap_dib_windows.c
    platform/windows/snap_live_windows.c
    platform/windows/snap_overlay_logic.c
    platform/windows/snap_png_windows.c
    platform/windows/snap_receipt_dib.c
    platform/windows/snap_windows.c)
  target_include_directories(snap-platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform ${CMAKE_CURRENT_SOURCE_DIR}/platform/windows)
  target_compile_definitions(snap-platform PRIVATE _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_link_libraries(snap-platform PUBLIC snap-core user32 gdi32 shell32 ole32 windowscodecs dwmapi uuid winmm shcore)
  tmt_set_warnings(snap-platform)
endif()
