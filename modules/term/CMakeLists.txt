# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(term-core STATIC
  core/term_lines.c
  core/term_hex.c
  core/term_config.c
  core/term_history.c
  core/term_plot.c
  core/term_host.c
  core/vt_utf8.c
  core/vt_parser.c
  core/vt_screen.c
  core/askpass_wire.c
  core/ssh_prompt.c
  core/ssh_secret.c
  core/term_rxview.c
  core/sftp_codec.c
  core/sftp_path.c
  core/sftp_xfer.c)
target_include_directories(term-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(term-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(term-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(UNIX AND NOT APPLE)
  target_link_libraries(term-core PUBLIC m)
endif()

if(APPLE)
  add_library(term-platform STATIC
    platform/macos/serial_macos.c
    platform/macos/pty_macos.c
    platform/macos/proc_macos.c)
  target_link_libraries(term-platform PUBLIC term-core "-framework IOKit" "-framework CoreFoundation")
elseif(WIN32)
  add_library(term-platform STATIC
    platform/windows/term_win_util.c
    platform/windows/term_win_ssh.c
    platform/windows/serial_windows.c
    platform/windows/pty_windows.c
    platform/windows/proc_windows.c)
  target_link_libraries(term-platform PUBLIC term-core advapi32)
  target_include_directories(term-platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform/windows)
endif()
if(TARGET term-platform)
  target_include_directories(term-platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform)
  tmt_set_warnings(term-platform)
endif()
