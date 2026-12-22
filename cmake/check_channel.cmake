# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Build-time (non-fatal) heads-up: if the resolved channel is "prod" but the
# tree has uncommitted changes and the channel was not explicitly forced with
# -DTMT_RELEASE_CHANNEL, the build is stale (cmake/version.cmake resolves the
# channel at *configure* time, so editing files afterwards without
# re-running cmake leaves a build that still calls itself "prod").
#
# Never fatal here: the real gate is the install-time guard in
# app/macos/CMakeLists.txt. This just warns early, during `cmake --build`.
#
# Expected -D args:
#   TMT_SOURCE_DIR      - repo root (WORKING_DIRECTORY for `git status`)
#   TMT_CHANNEL         - the channel resolved at configure time (prod|beta)
#   TMT_CHANNEL_FORCED  - TRUE/FALSE: was -DTMT_RELEASE_CHANNEL set explicitly?

if(NOT TMT_CHANNEL STREQUAL "prod")
  return()
endif()

if(TMT_CHANNEL_FORCED)
  return()
endif()

find_program(_tmt_check_git git)
if(NOT _tmt_check_git)
  return()
endif()

execute_process(
  COMMAND "${_tmt_check_git}" status --porcelain --untracked-files=normal
  WORKING_DIRECTORY "${TMT_SOURCE_DIR}"
  OUTPUT_VARIABLE _tmt_check_dirty
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET)

if(NOT _tmt_check_dirty STREQUAL "")
  message(WARNING "channel is prod but the tree has uncommitted changes — re-run cmake")
endif()
