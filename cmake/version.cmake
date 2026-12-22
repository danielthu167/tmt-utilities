# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Reads the product's version (Hub: VERSION, module app: modules/<m>/VERSION) and resolves
# the release channel (prod | beta).
if(TMT_PRODUCT STREQUAL "hub")
  set(TMT_VERSION_FILE "${PROJECT_SOURCE_DIR}/VERSION")
else()
  set(TMT_VERSION_FILE "${PROJECT_SOURCE_DIR}/modules/${TMT_PRODUCT}/VERSION")
endif()
file(STRINGS "${TMT_VERSION_FILE}" TMT_VERSION LIMIT_COUNT 1)
string(STRIP "${TMT_VERSION}" TMT_VERSION)
if(NOT TMT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "${TMT_VERSION_FILE} must contain plain X.Y.Z, got '${TMT_VERSION}'")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TMT_VERSION_FILE}")

# Shown in the macOS About panel (Info.plist) and the Windows file properties.
set(TMT_COPYRIGHT "© 2026 Thu Tran (TMT Electronic)")

set(TMT_RELEASE_CHANNEL "" CACHE STRING "Release channel: prod or beta (empty = detect from git)")

set(TMT_CHANNEL "${TMT_RELEASE_CHANNEL}")
if(TMT_CHANNEL STREQUAL "")
  set(_tmt_branch "$ENV{CI_COMMIT_REF_NAME}")
  if(_tmt_branch STREQUAL "")
    find_package(Git QUIET)
    if(GIT_FOUND)
      execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --abbrev-ref HEAD
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE _tmt_branch
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    endif()
  endif()
  # Uncommitted source changes mean work in progress: always "beta", so a
  # build made while coding never replaces or shares settings, history and
  # permissions with the installed prod app. Build output is ignored.
  set(_tmt_dirty "")
  if(GIT_FOUND AND "$ENV{CI_COMMIT_REF_NAME}" STREQUAL "")
    execute_process(
      COMMAND ${GIT_EXECUTABLE} status --porcelain --untracked-files=normal
      WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
      OUTPUT_VARIABLE _tmt_dirty
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET)
  endif()
  # Released code (clean `main`) → prod. Anything else — `beta` (the integration
  # branch), feature branches, detached HEAD, a dirty tree — → beta. Prod is built
  # from main after beta is merged into it.
  if(_tmt_dirty STREQUAL "" AND _tmt_branch STREQUAL "main")
    set(TMT_CHANNEL prod)
  else()
    set(TMT_CHANNEL beta)
  endif()
  # Re-run configure when git state changes, so the channel stays accurate.
  # Resolve the real git dir (not just "${PROJECT_SOURCE_DIR}/.git", which is
  # a *file* — not a directory — in a worktree checkout) so HEAD/index are
  # watched wherever git actually keeps them.
  if(GIT_FOUND)
    set(_tmt_gitdir "")
    execute_process(
      COMMAND ${GIT_EXECUTABLE} rev-parse --absolute-git-dir
      WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
      OUTPUT_VARIABLE _tmt_gitdir
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET)
    if(NOT _tmt_gitdir STREQUAL "" AND EXISTS "${_tmt_gitdir}/index")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${_tmt_gitdir}/HEAD" "${_tmt_gitdir}/index")
    endif()
  endif()
endif()

if(TMT_CHANNEL STREQUAL "beta")
  # Shown to users (About, Windows version info): always prefixed with "v".
  # Info.plist keeps the plain X.Y.Z that macOS requires.
  set(TMT_VERSION_DISPLAY "v${TMT_VERSION}-beta")
  set(TMT_BUNDLE_ID "${TMT_PRODUCT_BUNDLE_BASE}.beta")
  set(TMT_APP_NAME "${TMT_PRODUCT_NAME} Beta")
elseif(TMT_CHANNEL STREQUAL "prod")
  set(TMT_VERSION_DISPLAY "v${TMT_VERSION}")
  set(TMT_BUNDLE_ID "${TMT_PRODUCT_BUNDLE_BASE}")
  set(TMT_APP_NAME "${TMT_PRODUCT_NAME}")
else()
  message(FATAL_ERROR "TMT_RELEASE_CHANNEL must be prod or beta, got '${TMT_CHANNEL}'")
endif()
# Product identity comes from cmake/products.cmake (TMT_PRODUCT).
set(TMT_OUTPUT_NAME "${TMT_APP_NAME}")
