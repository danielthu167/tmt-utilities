# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Runs the built Snap app's command line: help, bad options, a missing file, and a real receipt
# from IN to a temporary PNG (the clipboard is never touched: no --copy, --in given).
#   cmake -DEXE=<app exe> -DIN=<png> -DWORK=<dir> -P check_snap_cli.cmake
function(run expect_rc)
  execute_process(COMMAND "${EXE}" ${ARGN} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "${ARGN}: exit ${rc}, expected ${expect_rc}\n${out}\n${err}")
  endif()
  set(_out "${out}" PARENT_SCOPE)
  set(_err "${err}" PARENT_SCOPE)
endfunction()

run(0 help)
string(FIND "${_out}" "--in FILE" _at)
if(_at EQUAL -1)
  message(FATAL_ERROR "help prints no usage:\n${_out}")
endif()
run(2 receipt --zip)
string(FIND "${_err}" "--zip" _at)
if(_at EQUAL -1)
  message(FATAL_ERROR "a bad option is not named:\n${_err}")
endif()
run(2 receipt --out)

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
run(1 receipt --in "${WORK}/missing.png" --out "${WORK}/never.png")
if(EXISTS "${WORK}/never.png")
  message(FATAL_ERROR "a failed receipt wrote a file")
endif()

run(0 receipt --in "${IN}" --out "${WORK}/receipt.png")
string(STRIP "${_out}" _printed)
if(NOT _printed STREQUAL "${WORK}/receipt.png")
  message(FATAL_ERROR "printed '${_printed}', expected ${WORK}/receipt.png")
endif()
file(SIZE "${WORK}/receipt.png" _size)
if(_size LESS 1000)
  message(FATAL_ERROR "receipt.png is only ${_size} bytes")
endif()
file(READ "${WORK}/receipt.png" _magic LIMIT 8 HEX)
if(NOT _magic STREQUAL "89504e470d0a1a0a")
  message(FATAL_ERROR "receipt.png is not a PNG (${_magic})")
endif()

# Relative --in / --out resolve against the current directory, and the printed path is absolute.
file(COPY "${IN}" DESTINATION "${WORK}/rel")
get_filename_component(_in_name "${IN}" NAME)
execute_process(COMMAND "${EXE}" receipt --in "${_in_name}" --out "out.png" WORKING_DIRECTORY "${WORK}/rel"
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
string(STRIP "${out}" out)
if(NOT rc EQUAL 0 OR NOT EXISTS "${WORK}/rel/out.png" OR NOT IS_ABSOLUTE "${out}")
  message(FATAL_ERROR "relative paths: exit ${rc}, printed '${out}'\n${err}")
endif()

# The `tmt` wrapper reaches the same command line (APPS_DIR holds the built bundle; beta name).
if(DEFINED TMT_CLI)
  execute_process(COMMAND env "TMT_APPS_DIR=${APPS_DIR}" "TMT_CHANNEL=${CHANNEL}" sh "${TMT_CLI}" snap receipt
                          --in "${IN}" --out "${WORK}/wrapped.png"
                  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL 0 OR NOT EXISTS "${WORK}/wrapped.png")
    message(FATAL_ERROR "tmt snap receipt: exit ${rc}\n${out}\n${err}")
  endif()
  # No app name, an unknown app, `tmt snap` alone or with a stray option: usage, never the GUI app.
  foreach(bad "" "nope" "snap" "snap;--in;x.png")
    execute_process(COMMAND env "TMT_APPS_DIR=${APPS_DIR}" "TMT_CHANNEL=${CHANNEL}" sh "${TMT_CLI}" ${bad}
                    RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
    if(NOT rc EQUAL 2)
      message(FATAL_ERROR "tmt '${bad}': exit ${rc}, expected 2")
    endif()
  endforeach()
endif()
file(REMOVE_RECURSE "${WORK}")
message(STATUS "Snap command line OK")
