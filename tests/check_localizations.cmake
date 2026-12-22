# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Fails when en and vi Localizable.strings do not define exactly the same keys.
function(read_keys file out)
  file(STRINGS "${file}" lines REGEX "^\"[^\"]+\"[ ]*=")
  set(keys)
  foreach(line IN LISTS lines)
    string(REGEX REPLACE "^\"([^\"]+)\".*" "\\1" key "${line}")
    list(APPEND keys "${key}")
  endforeach()
  list(SORT keys)
  set(${out} "${keys}" PARENT_SCOPE)
endfunction()

read_keys("${RES}/en.lproj/Localizable.strings" en)
read_keys("${RES}/vi.lproj/Localizable.strings" vi)
if(NOT en STREQUAL vi)
  message(FATAL_ERROR "Localization keys differ.\n en: ${en}\n vi: ${vi}")
endif()
list(LENGTH en n)
message(STATUS "Localizations OK (${n} keys)")

# The app name differs per channel ("TMT Utilities Beta"): strings take it as %@.
foreach(lang en vi)
  file(STRINGS "${RES}/${lang}.lproj/Localizable.strings" named REGEX "TMT Utilities")
  if(named)
    message(FATAL_ERROR "${lang}: hardcoded app name, use %@ + TMTAppDisplayName(): ${named}")
  endif()
endforeach()
