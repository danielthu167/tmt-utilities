# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Script-mode test for cmake/windows_products.cmake (runs on any OS):
#   cmake -DSRC=<repo> -P check_windows_products.cmake                   all checks
#   cmake -DSRC=<repo> -DEXPECT_REFUSED=<product> -P check_windows_products.cmake
# The second form only resolves that product and is run as a child by the first.
include(${SRC}/cmake/windows_products.cmake)

if(EXPECT_REFUSED)
  tmt_windows_resolve_product(${EXPECT_REFUSED})
  message(FATAL_ERROR "${EXPECT_REFUSED} was not refused")
endif()

function(expect var actual wanted)
  if(NOT "${actual}" STREQUAL "${wanted}")
    message(FATAL_ERROR "${var}: '${actual}' != '${wanted}'")
  endif()
endfunction()

# Every registered Windows product resolves to its own controller, version and executable.
foreach(m pulse break cal mic cam wave hub clip snap term sweep rec)
  string(SUBSTRING "${m}" 0 1 _first)
  string(TOUPPER "${_first}" _first)
  string(SUBSTRING "${m}" 1 -1 _rest)
  tmt_windows_resolve_product(${m})
  if(m STREQUAL "hub")
    file(STRINGS "${SRC}/VERSION" _version LIMIT_COUNT 1)   # the Hub has the root VERSION
    set(_exe "TMT Utilities")
  else()
    file(STRINGS "${SRC}/modules/${m}/VERSION" _version LIMIT_COUNT 1)
    set(_exe "TMT ${_first}${_rest}")
  endif()
  expect(${m}_controller "${TMT_WIN_CONTROLLER_ID}" "${m}")
  expect(${m}_exe "${TMT_WIN_EXE_NAME}" "${_exe}.exe")
  expect(${m}_version "${TMT_WIN_VERSION}" "${_version}")
  tmt_windows_resolve_product(${m} beta)
  expect(${m}_beta_exe "${TMT_WIN_EXE_NAME}" "${_exe} Beta.exe")
endforeach()

# Modules without a Windows controller are refused with the full supported list.
set(_refused)
foreach(m IN LISTS TMT_ALL_MODULES)
  if(NOT m IN_LIST TMT_WINDOWS_PRODUCTS)
    list(APPEND _refused ${m})
  endif()
endforeach()
foreach(p IN LISTS _refused)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -DSRC=${SRC} -DEXPECT_REFUSED=${p} -P ${CMAKE_CURRENT_LIST_FILE}
    RESULT_VARIABLE _rc ERROR_VARIABLE _err OUTPUT_VARIABLE _out)
  if(_rc EQUAL 0)
    message(FATAL_ERROR "${p}: expected a configure-time refusal, got success")
  endif()
  # CMake re-wraps long error text; compare with whitespace collapsed.
  string(REGEX REPLACE "[ \t\r\n]+" " " _err "${_err}")
  # The message expands the list unquoted (pulse;break;... in one string).
  set(_wanted "TMT_PRODUCT='${p}' has no Windows app yet. Supported on Windows: ${TMT_WINDOWS_PRODUCTS}")
  string(FIND "${_err}" "${_wanted}" _at)
  # Full-list match: the text must end right after the list, not continue with another product.
  string(LENGTH "${_wanted}" _len)
  math(EXPR _end "${_at} + ${_len}")
  string(SUBSTRING "${_err}" ${_end} 1 _next)
  if(_at EQUAL -1 OR NOT "${_next}" MATCHES "^[ ]?$")
    message(FATAL_ERROR "${p}: refusal text not as expected:\n${_err}")
  endif()
endforeach()

# Windows backends are not compiled on macOS, so keep source-level contracts for
# the notification and recovery paths that the portable build cannot exercise.
file(READ "${SRC}/modules/mic/platform/windows/mic_windows.c" _mic_windows)
foreach(_token IMMNotificationClient IAudioEndpointVolumeCallback
               RegisterEndpointNotificationCallback RegisterControlChangeNotify)
  string(FIND "${_mic_windows}" "${_token}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "mic Windows backend missing ${_token}")
  endif()
endforeach()
foreach(_token "int can_control = mic_reading_can_control" "if (can_control || result != 0)"
               "if (result < 0 || (can_control && result == 0))")
  string(FIND "${_mic_windows}" "${_token}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "mic Windows backend must count capabilities separately from apply failures")
  endif()
endforeach()

string(FIND "${_mic_windows}" "static LRESULT CALLBACK window_proc" _notify_begin)
string(FIND "${_mic_windows}" "int mic_platform_supported" _notify_end)
math(EXPR _notify_length "${_notify_end} - ${_notify_begin}")
string(SUBSTRING "${_mic_windows}" ${_notify_begin} ${_notify_length} _mic_notify)
if(NOT _mic_notify MATCHES "rescan_devices\\(\\);[ \t\r\n]*if \\(g_requested_muted == 1\\)" OR
   NOT _mic_notify MATCHES "message == MIC_MSG_ENDPOINT && g_requested_muted == 1")
  message(FATAL_ERROR "mic notifications must enforce only a requested mute, preserving external mute after tray unmute")
endif()
if(_mic_notify MATCHES "g_requested_muted >= 0")
  message(FATAL_ERROR "mic notifications must not re-apply the requested unmuted state")
endif()
string(REGEX MATCH "int mic_platform_set_muted\\(int muted\\)[\r\n]*\\{[^}]*\\}" _mic_set_muted "${_mic_windows}")
if(NOT _mic_set_muted MATCHES "apply_all\\(g_requested_muted\\)")
  message(FATAL_ERROR "explicit mic unmute must continue to apply the requested state")
endif()

file(READ "${SRC}/modules/wave/platform/windows/wave_capture_windows.c" _wave_windows)
foreach(_token IMMNotificationClient RegisterEndpointNotificationCallback
               UnregisterEndpointNotificationCallback
               "LPWSTR old_id = NULL, current_id = NULL")
  string(FIND "${_wave_windows}" "${_token}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "wave Windows backend missing ${_token}")
  endif()
endforeach()
string(FIND "${_wave_windows}" "InterlockedCompareExchange(&g_restart_requested, 0, 0)" _at)
if(_at EQUAL -1)
  message(FATAL_ERROR "wave restart path must observe the flag before cleanup consumes it")
endif()
foreach(_token SRWLOCK AcquireSRWLockExclusive AcquireSRWLockShared)
  string(FIND "${_wave_windows}" "${_token}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "wave metadata snapshot missing synchronization: ${_token}")
  endif()
endforeach()

file(READ "${SRC}/app/windows/WaveController.cpp" _wave_controller)
string(FIND "${_wave_windows}" "static void init_once" _worker_end)
string(SUBSTRING "${_wave_windows}" 0 ${_worker_end} _worker)
if(_worker MATCHES "wave_(sample_)?ring_skip")
  message(FATAL_ERROR "wave worker must not change consumer-owned ring positions")
endif()
string(REGEX MATCH "void wave_capture_stop\\(void\\)[\r\n]*\\{[^}]*\\}" _stop "${_wave_windows}")
if(_stop MATCHES "WaitForSingleObject")
  message(FATAL_ERROR "wave stop must queue teardown without waiting on the UI thread")
endif()
foreach(_token "wave_windows_drain" "wave_windows_watchdog_tick" "WAVE_WD_GIVE_UP"
               "ReplaceAll(next, L\"%%\", L\"%\")")
  string(FIND "${_wave_controller}" "${_token}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "wave controller missing recovery/queue contract: ${_token}")
  endif()
endforeach()
string(FIND "${_wave_controller}" "if (!SetTimer" _at)
if(_at EQUAL -1)
  message(FATAL_ERROR "wave controller must fail creation when SetTimer fails")
endif()

file(READ "${SRC}/modules/cam/platform/windows/cam_windows.c" _cam_windows)
foreach(_token "if (!g_device_notify)" "RegNotifyChangeKeyValue" REG_QWORD ERROR_SUCCESS)
  string(FIND "${_cam_windows}" "${_token}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "cam Windows backend missing listener validation: ${_token}")
  endif()
endforeach()
message(STATUS "Windows products OK (supported: ${TMT_WINDOWS_PRODUCTS})")
