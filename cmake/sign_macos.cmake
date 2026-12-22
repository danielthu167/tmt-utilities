# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Signs the macOS app bundle. Used by the tmt-utilities-sign target and by
# `cmake --install`. Signing only: the dSYM and strip happen at link time
# (POST_BUILD in app/macos/CMakeLists.txt), so re-running this is always safe.
#
#   cmake -DAPP=<bundle> -DIDENTITY=<codesign identity or -> -DHARDEN=ON|OFF
#         [-DENTITLEMENTS=<plist>] [-DEXE=<main exe name>] -P sign_macos.cmake
#
# EXE: every other file in Contents/MacOS is signed first as a nested helper.
# ENTITLEMENTS (applied with HARDEN only) grants hardened-runtime exceptions such as audio input.
# HARDEN adds the hardened runtime. A "Developer ID Application: ..." identity also gets a
# secure timestamp (required for notarization); ad-hoc and local identities cannot have one.

set(_args --force --sign "${IDENTITY}")
if(HARDEN)
  list(APPEND _args --options runtime)
  if(ENTITLEMENTS)
    list(APPEND _args --entitlements "${ENTITLEMENTS}")
  endif()
endif()
if(IDENTITY MATCHES "^Developer ID Application")
  list(APPEND _args --timestamp)
endif()

# Nested helpers (e.g. Term's tmt-term-askpass) next to the main exe are signed first,
# with the same identity/runtime but none of the app's entitlements.
if(EXE)
  set(_helper_args ${_args})
  list(FIND _helper_args --entitlements _at)
  if(_at GREATER -1)
    list(REMOVE_AT _helper_args ${_at})
    list(REMOVE_AT _helper_args ${_at})
  endif()
  file(GLOB _helpers LIST_DIRECTORIES true "${APP}/Contents/MacOS/*")
  foreach(_helper IN LISTS _helpers)
    get_filename_component(_name "${_helper}" NAME)
    if(_name STREQUAL "${EXE}" OR IS_DIRECTORY "${_helper}")
      continue()
    endif()
    execute_process(COMMAND codesign ${_helper_args} "${_helper}" RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "codesign failed for ${_helper}")
    endif()
  endforeach()
endif()

execute_process(COMMAND codesign ${_args} "${APP}" RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "codesign failed for ${APP}")
endif()
execute_process(COMMAND codesign --verify --strict "${APP}" RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "codesign --verify failed for ${APP}")
endif()
