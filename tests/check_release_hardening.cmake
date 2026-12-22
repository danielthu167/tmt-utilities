# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Checks the built, signed app for the release hardening (TMT_HARDEN):
# hardened runtime, stripped local symbols, no absolute source paths, and a real
# dSYM kept outside the bundle.
#
#   cmake -DAPP=<bundle> -DEXE=<name> -DSRC=<source root> -DDSYM_DIR=<build>/symbols
#         [-DREQUIRE_HELPERS=<name;...>] -P check_release_hardening.cmake

set(_exe "${APP}/Contents/MacOS/${EXE}")
set(_dwarf "${DSYM_DIR}/${EXE}.dSYM/Contents/Resources/DWARF/${EXE}")
foreach(path "${_exe}" "${_dwarf}")
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "missing: ${path}")
  endif()
endforeach()

# codesign -d prints to stderr.
execute_process(COMMAND codesign -dvvv "${APP}" ERROR_VARIABLE _sig OUTPUT_QUIET RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0 OR NOT _sig MATCHES "flags=[^\n]*runtime")
  message(FATAL_ERROR "hardened runtime flag missing:\n${_sig}")
endif()
# REQUIRE_HELPERS (optional list): helpers the product must bundle in Contents/MacOS.
foreach(_req IN LISTS REQUIRE_HELPERS)
  if(NOT EXISTS "${APP}/Contents/MacOS/${_req}")
    message(FATAL_ERROR "required helper missing: ${APP}/Contents/MacOS/${_req}")
  endif()
endforeach()

# Nested helpers next to the main exe (Term's tmt-term-askpass) carry the runtime too.
file(GLOB _helpers "${APP}/Contents/MacOS/*")
foreach(_helper IN LISTS _helpers)
  get_filename_component(_name "${_helper}" NAME)
  if(_name STREQUAL "${EXE}")
    continue()
  endif()
  execute_process(COMMAND codesign -dvvv "${_helper}" ERROR_VARIABLE _hsig OUTPUT_QUIET RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0 OR NOT _hsig MATCHES "flags=[^\n]*runtime")
    message(FATAL_ERROR "hardened runtime flag missing on ${_helper}:\n${_hsig}")
  endif()
endforeach()
execute_process(COMMAND codesign --verify --strict --deep "${APP}" RESULT_VARIABLE _rc ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "codesign --verify failed: ${_err}")
endif()

# Stripped: no local text symbols left. (Hidden visibility makes _main local too;
# the entry point is LC_MAIN, so dropping it is harmless.)
execute_process(COMMAND nm "${_exe}" OUTPUT_VARIABLE _nm RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "nm failed on ${_exe}")
endif()
string(REGEX MATCHALL "\n[0-9a-f]+ t [^\n]+" _locals "\n${_nm}")
list(LENGTH _locals _local_count)
string(REGEX MATCHALL "\n" _lines "${_nm}")
list(LENGTH _lines _after)
execute_process(COMMAND nm "${_dwarf}" OUTPUT_VARIABLE _nm_full RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "nm failed on ${_dwarf}")
endif()
string(REGEX MATCHALL "\n" _lines "${_nm_full}")
list(LENGTH _lines _before)
message(STATUS "symbols: ${_before} (dSYM) -> ${_after} (shipped exe)")
if(_local_count GREATER 0)
  list(GET _locals 0 _first)
  message(FATAL_ERROR "${_local_count} local symbols not stripped, e.g.${_first}")
endif()
if(NOT _after LESS _before)
  message(FATAL_ERROR "shipped exe has no fewer symbols than the dSYM (${_after} >= ${_before})")
endif()

# -ffile-prefix-map: the absolute source root must not appear in the binary.
# Plain substring search: SRC may hold regex characters.
file(STRINGS "${_exe}" _strings)
string(FIND "${_strings}" "${SRC}/" _at)
if(_at GREATER -1)
  message(FATAL_ERROR "absolute source path ${SRC}/ found in binary")
endif()

# The dSYM must hold real debug info (dsymutil on a stripped exe yields an empty one).
execute_process(COMMAND dwarfdump --debug-info "${_dwarf}" OUTPUT_VARIABLE _dwarf_info RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0 OR NOT _dwarf_info MATCHES "DW_TAG_compile_unit")
  message(FATAL_ERROR "dSYM has no debug info: ${_dwarf}")
endif()

# GLOB_RECURSE with directories lists every folder it walks, so filter by name.
file(GLOB_RECURSE _inside LIST_DIRECTORIES true "${APP}/*")
list(FILTER _inside INCLUDE REGEX "\\.dSYM$")
if(_inside)
  message(FATAL_ERROR "dSYM inside the bundle: ${_inside}")
endif()
message(STATUS "release hardening OK")
