# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
cmake_minimum_required(VERSION 3.20)

set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")

# Windows: link the C/C++ runtime into the exe, so the released zip runs on a PC without the
# Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(tmt-utilities LANGUAGES C)
if(APPLE)
  enable_language(OBJC)
endif()
if(WIN32)
  enable_language(CXX RC)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()

# build/compile_commands.json lets clangd/IDEs resolve include paths.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(cmake/products.cmake)
tmt_resolve_product(${TMT_PRODUCT})
include(cmake/version.cmake)

option(TMT_BUILD_TESTS "Build unit tests" ON)

# Release hardening: hidden symbols, debug info kept only in a private dSYM, no absolute
# source paths in the binary. The macOS app adds dead_strip, strip -x and the hardened
# runtime (app/macos/CMakeLists.txt). MSVC equivalents are not wired up yet.
option(TMT_HARDEN "Release hardening: hidden visibility, dead_strip, strip, hardened runtime" ON)
# Debug builds stay debuggable in place (no strip, real source paths).
set(TMT_HARDEN_ACTIVE OFF)
if(TMT_HARDEN AND NOT MSVC AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(TMT_HARDEN_ACTIVE ON)
  set(CMAKE_C_VISIBILITY_PRESET hidden)
  set(CMAKE_OBJC_VISIBILITY_PRESET hidden)
  add_compile_options(
    "$<$<COMPILE_LANGUAGE:C,OBJC>:-g;-ffile-prefix-map=${PROJECT_SOURCE_DIR}=.;-ffile-prefix-map=${CMAKE_BINARY_DIR}=build>")
endif()

function(tmt_set_warnings target)
  if(MSVC)
    # rc.exe (COMPILE_LANGUAGE:RC) does not understand MSVC C/C++ flags.
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:/W4>")
    # C4996 flags standard C99 calls (strcpy, fopen, ...) as "unsafe" and asks for the
    # MSVC-only *_s variants, which the portable core cannot use. Every other warning stays.
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    # OBJC is also compiled on macOS; guard applies there too even though a
    # non-MSVC toolchain never compiles RC.
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX,OBJC>:-Wall;-Wextra>")
  endif()
endfunction()

configure_file(cmake/tmt_version.h.in ${CMAKE_BINARY_DIR}/generated/tmt_version.h @ONLY)

add_subdirectory(modules/pulse)
add_subdirectory(modules/clip)
add_subdirectory(modules/snap)
add_subdirectory(modules/sweep)
add_subdirectory(modules/mic)
add_subdirectory(modules/cam)
add_subdirectory(modules/wave)
add_subdirectory(modules/rec)
add_subdirectory(modules/term)
add_subdirectory(modules/break)
add_subdirectory(modules/cal)
add_subdirectory(modules/hub)

# EXISTS guard keeps configure working while a host app dir is not present yet.
if(APPLE AND EXISTS ${PROJECT_SOURCE_DIR}/app/macos/CMakeLists.txt)
  add_subdirectory(app/macos)
elseif(WIN32 AND EXISTS ${PROJECT_SOURCE_DIR}/app/windows/CMakeLists.txt)
  add_subdirectory(app/windows)
endif()

# `cmake --build build --target release` → shareable package in <repo>/release/.
if(TARGET tmt-utilities)
  if(APPLE)
    set(_tmt_release_platform macos)
    set(_tmt_release_app "$<TARGET_BUNDLE_DIR:tmt-utilities>")
  else()
    set(_tmt_release_platform windows)
    set(_tmt_release_app "$<TARGET_FILE:tmt-utilities>")
  endif()
  # Notarization needs a Developer ID identity (TMT_CODESIGN_IDENTITY) and a notarytool
  # keychain profile (`xcrun notarytool store-credentials <profile>`); empty skips it.
  set(TMT_NOTARY_PROFILE "" CACHE STRING "notarytool keychain profile for the release DMG; empty = no notarization")
  # Per-product DMG look (assets/dmg/<slug>/), else the shared one. A product's own DS_Store is
  # made for a volume named after the product (tools/dmg/make-ds-store.sh <slug>), so the
  # volume name follows it.
  set(_tmt_dmg_dir ${PROJECT_SOURCE_DIR}/assets/dmg/${TMT_PRODUCT_SLUG})
  set(_tmt_dmg_background ${PROJECT_SOURCE_DIR}/assets/dmg/background.tiff)
  if(EXISTS ${_tmt_dmg_dir}/background.tiff)
    set(_tmt_dmg_background ${_tmt_dmg_dir}/background.tiff)
  endif()
  set(_tmt_dmg_layout ${PROJECT_SOURCE_DIR}/assets/dmg/DS_Store)
  set(_tmt_dmg_volume "TMT Utilities")
  if(EXISTS ${_tmt_dmg_dir}/DS_Store)
    set(_tmt_dmg_layout ${_tmt_dmg_dir}/DS_Store)
    set(_tmt_dmg_volume "${TMT_PRODUCT_NAME}")
  endif()
  add_custom_target(release
    COMMAND ${CMAKE_COMMAND}
            -DTMT_PLATFORM=${_tmt_release_platform}
            -DTMT_ARTIFACT=tmt-${TMT_PRODUCT_SLUG}
            -DTMT_DSYM=${CMAKE_BINARY_DIR}/symbols/${TMT_OUTPUT_NAME}.dSYM
            -DTMT_SIGN_ID=${TMT_CODESIGN_SIGN_AS}
            -DTMT_NOTARY_PROFILE=${TMT_NOTARY_PROFILE}
            -DTMT_HARDEN=${TMT_HARDEN_ACTIVE}
            -DTMT_SOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DTMT_EXE=${TMT_OUTPUT_NAME}
            -DTMT_SYMBOLS_DIR=${CMAKE_BINARY_DIR}/symbols
            -DTMT_APP=${_tmt_release_app}
            -DTMT_ASSETS_DIR=${PROJECT_SOURCE_DIR}/assets/dmg
            -DTMT_BACKGROUND=${_tmt_dmg_background}
            -DTMT_DS_STORE=${_tmt_dmg_layout}
            -DTMT_VOLUME=${_tmt_dmg_volume}
            -DTMT_DISPLAY=${TMT_VERSION_DISPLAY}
            -DTMT_RELEASE_DIR=${PROJECT_SOURCE_DIR}/release
            -DTMT_STAGE_DIR=${CMAKE_BINARY_DIR}/release-stage
            -P ${PROJECT_SOURCE_DIR}/cmake/release.cmake
    VERBATIM)
  # The DMG must hold the signed bundle.
  if(TARGET tmt-utilities-sign)
    add_dependencies(release tmt-utilities-sign)
  else()
    add_dependencies(release tmt-utilities)
  endif()
endif()

if(TMT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

message(STATUS "${TMT_APP_NAME} ${TMT_VERSION_DISPLAY} (product: ${TMT_PRODUCT}, channel: ${TMT_CHANNEL})")
