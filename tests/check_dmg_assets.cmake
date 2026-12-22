# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Fails when the DMG Finder layout (assets/dmg/DS_Store) leaks a local path.
# The layout's background alias/bookmark records the image it was made in, as ASCII
# and as UTF-16BE, so both encodings are searched.
#
#   cmake -DDS_STORE=<assets/dmg/DS_Store> -P check_dmg_assets.cmake

if(NOT EXISTS "${DS_STORE}")
  message(FATAL_ERROR "DS_Store not found: ${DS_STORE}")
endif()
file(READ "${DS_STORE}" _hex HEX)

set(_leaks "")
foreach(token "/Users/" "-Users-" "scratchpad" "claude-" "/private/tmp/claude")
  string(HEX "${token}" _ascii)
  string(REGEX REPLACE "(..)" "00\\1" _utf16 "${_ascii}")
  foreach(encoding ascii utf16)
    # Only a match on a byte boundary (even hex offset) counts.
    set(_rest "${_hex}")
    while(TRUE)
      string(FIND "${_rest}" "${_${encoding}}" _at)
      if(_at EQUAL -1)
        break()
      endif()
      math(EXPR _odd "${_at} % 2")
      if(_odd EQUAL 0)
        list(APPEND _leaks "'${token}' (${encoding})")
        break()
      endif()
      # _at is odd, so _at + 1 is even: _rest keeps starting on a byte boundary.
      math(EXPR _next "${_at} + 1")
      string(SUBSTRING "${_rest}" ${_next} -1 _rest)
    endwhile()
  endforeach()
endforeach()

if(_leaks)
  list(JOIN _leaks ", " _leaks)
  message(FATAL_ERROR "DS_Store leaks local paths: ${_leaks}. Regenerate with tools/dmg/make-ds-store.sh.")
endif()
message(STATUS "DS_Store clean")
