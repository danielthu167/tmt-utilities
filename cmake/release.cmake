# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# `cmake --build build --target release`: packages the built app into
# <repo>/release/ as one shareable file per OS.
#   macOS   → <artifact>-<display>-macos-<arch>.dmg (drag-to-install window)
#   Windows → <artifact>-<display>-windows-x64.zip
# Only hdiutil, lipo, ditto, codesign/xcrun and cmake -E are used; no third-party tools.
#
# Expected -D args:
#   TMT_PLATFORM     - macos | windows
#   TMT_ARTIFACT     - file name stem: tmt-utilities (Hub) or tmt-<module>
#   TMT_APP          - path to the built .app bundle (macOS) or .exe (Windows)
#   TMT_ASSETS_DIR   - assets/dmg (background.tiff, DS_Store)
#   TMT_BACKGROUND   - (optional) DMG background; default <TMT_ASSETS_DIR>/background.tiff
#   TMT_DS_STORE     - (optional) Finder layout, with TMT_VOLUME = the volume name it was made
#                      for; default <TMT_ASSETS_DIR>/DS_Store + "TMT Utilities"
#   TMT_DISPLAY      - display version, e.g. v1.3.1 or v1.3.1-beta
#   TMT_RELEASE_DIR  - output directory
#   TMT_STAGE_DIR    - scratch directory for the DMG contents
#   TMT_DSYM         - (macOS, optional) private dSYM → release/symbols/*.dSYM.zip, never in the DMG
#   TMT_SIGN_ID      - (macOS, optional) codesign identity; a Developer ID also signs the DMG
#   TMT_NOTARY_PROFILE - (macOS, optional) notarytool keychain profile; notarize + staple the DMG

if(NOT EXISTS "${TMT_APP}")
  message(FATAL_ERROR "release: app not found: ${TMT_APP}")
endif()
file(MAKE_DIRECTORY "${TMT_RELEASE_DIR}")
if(NOT TMT_ARTIFACT)
  set(TMT_ARTIFACT tmt-utilities)
endif()
if(NOT TMT_BACKGROUND)
  set(TMT_BACKGROUND "${TMT_ASSETS_DIR}/background.tiff")
endif()
# The layout and the volume name go together: DS_Store finds its background by volume name.
if(NOT TMT_DS_STORE)
  set(TMT_DS_STORE "${TMT_ASSETS_DIR}/DS_Store")
  set(TMT_VOLUME "TMT Utilities")
endif()

if(TMT_PLATFORM STREQUAL "macos")
  get_filename_component(_app_name "${TMT_APP}" NAME)
  get_filename_component(_exe_name "${TMT_APP}" NAME_WE)

  # "arm64", or "arm64-x86_64" for a universal build.
  execute_process(
    COMMAND lipo -archs "${TMT_APP}/Contents/MacOS/${_exe_name}"
    OUTPUT_VARIABLE _archs
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0 OR _archs STREQUAL "")
    message(FATAL_ERROR "release: lipo -archs failed for ${TMT_APP}")
  endif()
  string(REPLACE " " "-" _arch "${_archs}")

  # Never package an unhardened app: a strip that failed once is not retried until the
  # exe relinks, so re-check the bundle itself (same checks as ctest check_release_hardening).
  if(TMT_HARDEN)
    execute_process(
      COMMAND ${CMAKE_COMMAND} "-DAPP=${TMT_APP}" "-DEXE=${TMT_EXE}" "-DSRC=${TMT_SOURCE_DIR}"
              "-DDSYM_DIR=${TMT_SYMBOLS_DIR}" -P "${TMT_SOURCE_DIR}/tests/check_release_hardening.cmake"
      RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "release: app is not hardened; delete the exe and rebuild")
    endif()
  endif()

  set(_out "${TMT_RELEASE_DIR}/${TMT_ARTIFACT}-${TMT_DISPLAY}-macos-${_arch}.dmg")

  # Staging folder = the app plus an /Applications symlink, so the opened DMG
  # is a drag-to-install window.
  file(REMOVE_RECURSE "${TMT_STAGE_DIR}")
  file(MAKE_DIRECTORY "${TMT_STAGE_DIR}")
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${TMT_APP}" "${TMT_STAGE_DIR}/${_app_name}"
    RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "release: copying ${TMT_APP} failed")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E create_symlink /Applications "${TMT_STAGE_DIR}/Applications")

  # Window look: background picture + saved Finder layout (app left, Applications right).
  # DS_Store refers to the background through the volume name, so TMT_VOLUME must be the name
  # its layout was made for; the version lives in the file name. Regenerate both with
  # assets/dmg/make_background.m and the steps in assets/dmg/README.md.
  file(MAKE_DIRECTORY "${TMT_STAGE_DIR}/.background")
  configure_file("${TMT_BACKGROUND}" "${TMT_STAGE_DIR}/.background/background.tiff" COPYONLY)
  configure_file("${TMT_DS_STORE}" "${TMT_STAGE_DIR}/.DS_Store" COPYONLY)

  file(REMOVE "${_out}")
  execute_process(
    COMMAND hdiutil create -volname "${TMT_VOLUME}" -fs HFS+
            -srcfolder "${TMT_STAGE_DIR}" -format UDZO -ov "${_out}"
    OUTPUT_QUIET
    RESULT_VARIABLE _rc)
  file(REMOVE_RECURSE "${TMT_STAGE_DIR}")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "release: hdiutil create failed")
  endif()

  if(TMT_SIGN_ID MATCHES "^Developer ID Application")
    execute_process(COMMAND codesign --force --sign "${TMT_SIGN_ID}" --timestamp "${_out}" RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "release: signing the DMG failed")
    endif()
    if(NOT TMT_NOTARY_PROFILE STREQUAL "")
      execute_process(COMMAND xcrun notarytool submit "${_out}" --keychain-profile "${TMT_NOTARY_PROFILE}" --wait
                      RESULT_VARIABLE _rc)
      if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "release: notarization failed")
      endif()
      execute_process(COMMAND xcrun stapler staple "${_out}" RESULT_VARIABLE _rc)
      if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "release: stapling failed")
      endif()
    endif()
  endif()
  if(TMT_NOTARY_PROFILE STREQUAL "" OR NOT TMT_SIGN_ID MATCHES "^Developer ID Application")
    message(STATUS "notarization skipped: (needs a Developer ID identity and TMT_NOTARY_PROFILE)")
  endif()

  # Debug symbols stay private: zipped next to the DMG, never inside it.
  if(TMT_DSYM AND EXISTS "${TMT_DSYM}")
    set(_sym_dir "${TMT_RELEASE_DIR}/symbols")
    file(MAKE_DIRECTORY "${_sym_dir}")
    set(_sym "${_sym_dir}/${TMT_ARTIFACT}-${TMT_DISPLAY}-macos-${_arch}.dSYM.zip")
    file(REMOVE "${_sym}")
    execute_process(COMMAND ditto -c -k --keepParent "${TMT_DSYM}" "${_sym}" RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "release: zipping the dSYM failed")
    endif()
    message(STATUS "dSYM: ${_sym}")
  endif()
else()
  get_filename_component(_exe_dir "${TMT_APP}" DIRECTORY)
  get_filename_component(_exe_file "${TMT_APP}" NAME)
  set(_out "${TMT_RELEASE_DIR}/${TMT_ARTIFACT}-${TMT_DISPLAY}-windows-x64.zip")
  file(REMOVE "${_out}")
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E tar cf "${_out}" --format=zip "${_exe_file}"
    WORKING_DIRECTORY "${_exe_dir}"
    RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "release: zip failed")
  endif()
endif()

message(STATUS "release: ${_out}")
