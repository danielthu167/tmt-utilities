# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Fails when a published file leaks internal or personal content: task ids, internal
# tooling paths, local user paths, personal emails or private keys. The repository is
# public, so everything it ships must be safe to read by anyone.
#   cmake -DROOT=<dir> -P check_public_hygiene.cmake
# ROOT defaults to the source tree. Files marked `export-ignore` in .gitattributes are
# internal-only (never exported) and are skipped.
cmake_policy(VERSION 3.20)   # `cmake -P` sets no policies (IN_LIST needs CMP0057)
if(NOT ROOT)
  get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()

set(_files)
if(EXISTS "${ROOT}/.git")
  # Tracked plus new, not-yet-committed files, so a leak fails before it is committed.
  execute_process(COMMAND git ls-files --cached --others --exclude-standard
    WORKING_DIRECTORY "${ROOT}" OUTPUT_VARIABLE _out RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "git ls-files failed in ${ROOT}")
  endif()
  string(REPLACE "\n" ";" _files "${_out}")
else()
  file(GLOB_RECURSE _files RELATIVE "${ROOT}" "${ROOT}/*")
endif()

# Build trees are not published: skip every folder that holds a CMakeCache.txt (a build folder
# git does not ignore, or any build folder of a tree downloaded without .git).
set(_build_dirs)
foreach(_f IN LISTS _files)
  if(_f MATCHES "^(.*/)?CMakeCache\\.txt$" AND NOT CMAKE_MATCH_1 STREQUAL "")
    list(APPEND _build_dirs "${CMAKE_MATCH_1}")
  endif()
endforeach()

# This check names the patterns; .gitignore legitimately lists the internal folders.
set(_skip tests/check_public_hygiene.cmake .gitignore)
# Internal-only files never leave the private repo. Exact paths only (no globs).
if(EXISTS "${ROOT}/.gitattributes")
  file(STRINGS "${ROOT}/.gitattributes" _attrs REGEX "^[^#].*[ \t]export-ignore")
  foreach(_line IN LISTS _attrs)
    string(REGEX REPLACE "[ \t]+export-ignore.*" "" _path "${_line}")
    list(APPEND _skip "${_path}")
  endforeach()
endif()

set(_patterns
  "TASK-[0-9]+"
  "BEGIN [A-Z ]*PRIVATE KEY")
# The maintainer's own names and paths are listed in a file that is not published; it appends
# to _patterns. A clone without it checks the patterns above.
include("${CMAKE_CURRENT_LIST_DIR}/hygiene_private_patterns.cmake" OPTIONAL)

set(_hits)
foreach(_f IN LISTS _files)
  if(_f STREQUAL "" OR _f IN_LIST _skip)
    continue()
  endif()
  if(_f MATCHES "\\.(png|jpg|jpeg|icns|tiff|ico)$" OR _f MATCHES "DS_Store$")
    continue()
  endif()
  if(NOT EXISTS "${ROOT}/${_f}" OR IS_DIRECTORY "${ROOT}/${_f}")
    continue()
  endif()
  set(_in_build OFF)
  foreach(_d IN LISTS _build_dirs)
    string(FIND "${_f}" "${_d}" _at)
    if(_at EQUAL 0)
      set(_in_build ON)
    endif()
  endforeach()
  if(_in_build)
    continue()
  endif()
  foreach(_p IN LISTS _patterns)
    file(STRINGS "${ROOT}/${_f}" _m REGEX "${_p}")
    if(_m)
      list(APPEND _hits "${_f}: ${_p}")
    endif()
  endforeach()
  # Every source file carries the licence header in its first lines.
  get_filename_component(_name "${_f}" NAME)
  if((_f MATCHES "\\.(c|h|m|cpp|cmake|py|sh)$" OR _f MATCHES "\\.h\\.in$"
      OR _name STREQUAL "CMakeLists.txt") AND NOT _f MATCHES "^tests/fixtures/")
    file(STRINGS "${ROOT}/${_f}" _head LIMIT_COUNT 3)
    if(NOT _head MATCHES "SPDX-License-Identifier: Apache-2\\.0")
      list(APPEND _hits "${_f}: missing SPDX-License-Identifier header")
    endif()
  endif()
endforeach()

if(_hits)
  list(JOIN _hits "\n  " _msg)
  message(FATAL_ERROR "Internal or personal content in published files:\n  ${_msg}")
endif()
list(LENGTH _files _n)
message(STATUS "Public hygiene OK (${_n} files)")
