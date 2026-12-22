# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
string(REPLACE "." "," TMT_VERSION_COMMA "${TMT_VERSION}")
# Refuses (FATAL_ERROR, listing the supported products) a product with no Windows controller.
include(${PROJECT_SOURCE_DIR}/cmake/windows_products.cmake)
tmt_windows_resolve_product(${TMT_PRODUCT} ${TMT_CHANNEL})
if(NOT TMT_WIN_OUTPUT_NAME STREQUAL TMT_OUTPUT_NAME OR NOT TMT_WIN_VERSION STREQUAL TMT_VERSION)
  message(FATAL_ERROR "Windows product '${TMT_WIN_OUTPUT_NAME}' ${TMT_WIN_VERSION} disagrees with the "
    "product profile '${TMT_OUTPUT_NAME}' ${TMT_VERSION}")
endif()
# A module with its own brand art should not ship the Hub's icon by accident.
set(_tmt_module_art "${PROJECT_SOURCE_DIR}/assets/brand/images/${TMT_PRODUCT}/tmt-${TMT_PRODUCT}-logo.png")
set(_tmt_module_icon_cmd "python3 tools/brand/make_app_icon.py --windows --module ${TMT_PRODUCT}")
if(NOT EXISTS "${TMT_WIN_ICON}")
  # A missing module icon already fell back to the Hub's, so the missing file is the Hub's.
  set(_tmt_icon_cmd "python3 tools/brand/make_app_icon.py --windows")
  if(NOT TMT_PRODUCT STREQUAL "hub" AND EXISTS "${_tmt_module_art}")
    string(APPEND _tmt_icon_cmd "\n  ${_tmt_module_icon_cmd}")
  endif()
  message(FATAL_ERROR "Windows app icon missing: ${TMT_WIN_ICON}\n"
    "The .ico files are generated, not tracked. Create them (needs Python 3 with Pillow: "
    "pip install pillow) with:\n  ${_tmt_icon_cmd}")
elseif(NOT TMT_PRODUCT STREQUAL "hub" AND EXISTS "${_tmt_module_art}"
       AND TMT_WIN_ICON MATCHES "/assets/icons/windows/hub/app\\.ico$")
  message(WARNING "${TMT_PRODUCT} has its own brand art but no Windows icon; using the Hub's. "
    "Create it with:\n  ${_tmt_module_icon_cmd}\nthen reconfigure.")
endif()
if(TMT_CHANNEL STREQUAL "beta")
  set(TMT_IS_BETA 1)
else()
  set(TMT_IS_BETA 0)
endif()

# One controller per product. Products.cpp reads TMT_CONTROLLER_<ID> to know which one is compiled.
string(TOUPPER "${TMT_WIN_CONTROLLER_ID}" _tmt_controller_upper)
if(TMT_WIN_CONTROLLER_ID STREQUAL "pulse")
  set(_tmt_controller_sources PulseController.cpp tray_text.c)
  set(_tmt_controller_libs pulse-platform)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "sweep")
  set(_tmt_controller_sources SweepController.cpp SweepWindow.cpp SweepScan.cpp)
  set(_tmt_controller_libs sweep-core ole32 shlwapi shell32 uuid version comctl32 uxtheme gdi32)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "rec")
  set(_tmt_controller_sources RecController.cpp RecRecorder.cpp RecPanel.cpp RecWindows.cpp SnapOverlay.cpp AppPeers.cpp)
  set(_tmt_controller_libs rec-core snap-platform mfplat mfreadwrite mfuuid ole32 gdi32 shell32 uuid dwmapi d3d11 dxgi)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "mic")
  set(_tmt_controller_sources MicController.cpp)
  set(_tmt_controller_libs mic-platform)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "cam")
  set(_tmt_controller_sources CamController.cpp)
  set(_tmt_controller_libs cam-platform)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "wave")
  set(_tmt_controller_sources WaveController.cpp WaveMeterWindow.cpp WaveVisualizer.cpp AppPeers.cpp)
  set(_tmt_controller_libs wave-platform gdi32 gdiplus d3d11 dxgi d2d1 dwrite d3dcompiler dwmapi)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "snap")
  set(_tmt_controller_sources SnapController.cpp SnapOverlay.cpp SnapReceipt.cpp)
  set(_tmt_controller_libs snap-platform)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "clip")
  set(_tmt_controller_sources ClipController.cpp ClipPicker.cpp)
  set(_tmt_controller_libs clip-platform gdi32 msimg32 ole32)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "break")
  set(_tmt_controller_sources BreakController.cpp BreakStore.cpp BreakSignals.cpp BreakScreen.cpp BreakBanner.cpp BreakCard.cpp BreakKiosk.cpp break_hold.c)
  set(_tmt_controller_libs break-core gdi32 comdlg32 shell32 advapi32)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "cal")
  set(_tmt_controller_sources CalController.cpp CalConverter.cpp CalWindow.cpp CalGrid.cpp CalDetail.cpp cal_text.c)
  set(_tmt_controller_libs cal-core gdi32 user32 shell32 advapi32)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "hub")
  set(_tmt_controller_sources HubController.cpp HubApps.cpp AppPeers.cpp)
  set(_tmt_controller_libs shell32 advapi32 ole32 version)
elseif(TMT_WIN_CONTROLLER_ID STREQUAL "term")
  set(_tmt_controller_sources TermController.cpp TermWindow.cpp TermView.cpp TermSsh.cpp TermVault.cpp TermDialogs.cpp TermAskpass.cpp TermSshAuth.cpp
    TermSftpConn.cpp TermSftpWorker.cpp TermSftpWindow.cpp TermPlotWindow.cpp)
  set(_tmt_controller_libs term-platform gdi32 comctl32 comdlg32 bcrypt crypt32 ole32)
else()
  message(FATAL_ERROR "No Windows sources registered for controller '${TMT_WIN_CONTROLLER_ID}'")
endif()

set(_tmt_host_sources
  main.cpp
  TrayApp.cpp
  TrayIcons.cpp
  Products.cpp
  Settings.cpp
  Strings.cpp
  HubLink.cpp
  ${_tmt_controller_sources})
add_executable(tmt-utilities WIN32
  ${_tmt_host_sources}
  ${PROJECT_SOURCE_DIR}/resources/windows/app.rc)
set_target_properties(tmt-utilities PROPERTIES OUTPUT_NAME "${TMT_WIN_OUTPUT_NAME}")
target_include_directories(tmt-utilities PRIVATE
  ${CMAKE_BINARY_DIR}/generated
  ${PROJECT_SOURCE_DIR}/resources/windows
  ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(tmt-utilities PRIVATE
  UNICODE _UNICODE _WIN32_WINNT=0x0A00 NOMINMAX
  )
# These definitions are C/C++ only. Visual Studio also passes target definitions to rc.exe,
# where wide-string literals conflict with the narrow strings needed by VERSIONINFO.
set_source_files_properties(${_tmt_host_sources} PROPERTIES
  COMPILE_DEFINITIONS
    "TMT_APP_NAME_W=L\"${TMT_APP_NAME}\";TMT_PRODUCT_ID_W=L\"${TMT_WIN_CONTROLLER_ID}\";TMT_IS_BETA=${TMT_IS_BETA};TMT_CONTROLLER_${_tmt_controller_upper}")
# rc.exe gets its own defines (VERSIONINFO needs narrow numeric + wide strings).
set_source_files_properties(${PROJECT_SOURCE_DIR}/resources/windows/app.rc PROPERTIES
  COMPILE_DEFINITIONS "TMT_VERSION_COMMA=${TMT_VERSION_COMMA},0;TMT_APP_NAME_W=\"${TMT_APP_NAME}\";TMT_APP_VERSION_DISPLAY_W=\"${TMT_VERSION_DISPLAY}\";TMT_APP_ICON_PATH=\"${TMT_WIN_ICON}\""
  OBJECT_DEPENDS "${TMT_WIN_ICON}")
# hub-core: the wire codec, message names and catalog used by HubLink (every product) and the Hub.
target_link_libraries(tmt-utilities PRIVATE ${_tmt_controller_libs} hub-core shell32 user32 gdi32 advapi32 comctl32)
if(MSVC)
  # RC (COMPILE_LANGUAGE:RC) does not understand /utf-8; guard so app.rc is unaffected.
  target_compile_options(tmt-utilities PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>")
  # DEPENDENTLOADFLAG 0x800: imported DLLs load from System32 only, never from the folder the
  # exe was started in (a copy planted beside a downloaded exe).
  target_link_options(tmt-utilities PRIVATE /MANIFEST:NO /DEPENDENTLOADFLAG:0x800)
endif()
tmt_set_warnings(tmt-utilities)

# `cmake --install build` copies the exe into one shared per-user folder (the Windows
# counterpart of /Applications). Every TMT app goes into the same folder because the Hub finds
# the module apps next to its own exe. No admin rights are needed.
file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/Programs/TMT Utilities" _tmt_win_default_install_dir)
set(TMT_INSTALL_DIR "${_tmt_win_default_install_dir}" CACHE PATH "Where cmake --install puts the app")
# Only released (prod) apps are installed; a beta build runs from its build folder.
if(TMT_IS_BETA)
  install(CODE "message(FATAL_ERROR \"Refusing to install a beta build; only prod apps are installed (pass -DTMT_RELEASE_CHANNEL=prod).\")")
endif()
install(TARGETS tmt-utilities RUNTIME DESTINATION "${TMT_INSTALL_DIR}")
