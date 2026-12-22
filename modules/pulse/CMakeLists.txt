# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(pulse-core STATIC
  core/monitor.c
  core/format.c
  core/metrics_calc.c
  core/net_accum.c
  core/net_select.c
  core/pulse_history.c
  core/proc_table.c
  core/net_apps.c
  core/usage_ledger.c
  core/whoami.c)
target_include_directories(pulse-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
if(UNIX AND NOT APPLE)
  target_link_libraries(pulse-core PUBLIC m)
endif()
tmt_set_warnings(pulse-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(pulse-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)

if(APPLE)
  add_library(pulse-platform STATIC
    platform/macos/cpu_macos.c
    platform/macos/memory_macos.c
    platform/macos/network_macos.c
    platform/macos/temperature_macos.c
    platform/macos/platform_macos.c
    platform/macos/sampler_macos.c
    platform/macos/procs_macos.c
    platform/macos/netapps_macos.c
    platform/macos/netinfo_macos.c)
  target_include_directories(pulse-platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/macos)
  target_link_libraries(pulse-platform PUBLIC
    pulse-core
    "-framework CoreFoundation"
    "-framework IOKit"
    "-framework SystemConfiguration")
  tmt_set_warnings(pulse-platform)

  add_executable(pulse-probe tools/pulse_probe.c)
  target_link_libraries(pulse-probe PRIVATE pulse-platform)
  tmt_set_warnings(pulse-probe)
elseif(WIN32)
  add_library(pulse-platform STATIC
    platform/windows/calc_windows.c
    platform/windows/cpu_windows.c
    platform/windows/memory_windows.c
    platform/windows/network_windows.c
    platform/windows/temperature_windows.c
    platform/windows/platform_windows.c
    platform/windows/sampler_windows.c
    platform/windows/procs_windows.c
    platform/windows/netapps_windows.c
    platform/windows/netinfo_windows.c
    platform/windows/publicip_windows.c)
  target_include_directories(pulse-platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/windows)
  target_compile_definitions(pulse-platform PRIVATE _WIN32_WINNT=0x0A00)
  target_link_libraries(pulse-platform PUBLIC pulse-core iphlpapi ws2_32 pdh psapi advapi32 winhttp)
  tmt_set_warnings(pulse-platform)

  add_executable(pulse-probe tools/pulse_probe.c)
  target_link_libraries(pulse-probe PRIVATE pulse-platform)
  tmt_set_warnings(pulse-probe)
endif()
