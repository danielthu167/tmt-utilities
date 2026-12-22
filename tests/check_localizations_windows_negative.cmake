# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Proves check_localizations_windows.cmake catches broken tables: copies app.rc and
# resource.h to WORK, breaks them one way at a time and requires each copy to be refused.
#   cmake -DRC_DIR=<resources/windows> -DWORK=<dir> -DCHECK=<check script> -P ...
cmake_policy(VERSION 3.20)
file(MAKE_DIRECTORY "${WORK}")
file(READ "${RC_DIR}/app.rc" rc)
file(READ "${RC_DIR}/resource.h" header)

function(expect_refused label rc_text header_text pattern)
  file(WRITE "${WORK}/app.rc" "${rc_text}")
  file(WRITE "${WORK}/resource.h" "${header_text}")
  execute_process(COMMAND ${CMAKE_COMMAND} -DRC=${WORK}/app.rc -P ${CHECK}
    RESULT_VARIABLE rc_code ERROR_VARIABLE err OUTPUT_VARIABLE out)
  if(rc_code EQUAL 0)
    message(FATAL_ERROR "${label}: broken tables were accepted")
  endif()
  string(REGEX REPLACE "[ \t\r\n]+" " " err "${err}")
  if(NOT err MATCHES "${pattern}")
    message(FATAL_ERROR "${label}: refused for another reason:\n${err}")
  endif()
endfunction()

# Sanity: the untouched copy passes, so the refusals below come from the damage only.
file(WRITE "${WORK}/app.rc" "${rc}")
file(WRITE "${WORK}/resource.h" "${header}")
execute_process(COMMAND ${CMAKE_COMMAND} -DRC=${WORK}/app.rc -P ${CHECK} RESULT_VARIABLE ok ERROR_VARIABLE err)
if(NOT ok EQUAL 0)
  message(FATAL_ERROR "unmodified copy rejected:\n${err}")
endif()

# 1. An ID only in en-US: drop a Pulse line from the vi-VN table.
string(REGEX REPLACE "\n  IDS_PULSE_MENU_UPLOAD[ \t]+L\"Tải lên[^\n]*" "" a "${rc}")
expect_refused("id only in en-US" "${a}" "${header}" "IDS_PULSE_MENU_UPLOAD: missing in vi-VN")

# 2. An ID only in vi-VN: drop a shared line from the en-US table.
string(REGEX REPLACE "\n  IDS_SHARED_ERROR_STARTUP[ \t]+L\"%ls could not start\\.\"" "" b "${rc}")
expect_refused("id only in vi-VN" "${b}" "${header}" "IDS_SHARED_ERROR_STARTUP: missing in en-US")

# 3. An ID outside its group's range.
string(REGEX REPLACE "(IDS_PULSE_TOOLTIP_CPU[ \t]+)100" "\\1 150" c "${header}")
expect_refused("id outside range" "${rc}" "${c}" "IDS_PULSE_TOOLTIP_CPU=150: outside PULSE range 100-149")

# 4. A new group without a declared range.
string(REPLACE "// Pulse\n" "// Pulse\nLANGUAGE LANG_ENGLISH, SUBLANG_ENGLISH_US\nSTRINGTABLE\nBEGIN\n  IDS_NORANGE_TITLE L\"Sample\"\nEND\nLANGUAGE LANG_VIETNAMESE, SUBLANG_VIETNAMESE_VIETNAM\nSTRINGTABLE\nBEGIN\n  IDS_NORANGE_TITLE L\"Sample\"\nEND\n" d "${rc}")
expect_refused("group without range" "${d}" "${header}" "group NORANGE: no TMT_IDS_NORANGE_FIRST")
message(STATUS "Windows localization check refuses all 4 broken variants")
