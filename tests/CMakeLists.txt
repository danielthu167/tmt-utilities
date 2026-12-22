# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
function(tmt_add_c_test name)
  add_executable(${name} ${name}.c)
  target_link_libraries(${name} PRIVATE ${ARGN})
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  tmt_set_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

tmt_add_c_test(test_format pulse-core)
tmt_add_c_test(test_metrics_calc pulse-core)
tmt_add_c_test(test_monitor pulse-core)
tmt_add_c_test(test_net_accum pulse-core)
tmt_add_c_test(test_net_select pulse-core)
tmt_add_c_test(test_usage_ledger pulse-core)
tmt_add_c_test(test_whoami pulse-core)
tmt_add_c_test(test_pulse_history pulse-core)
tmt_add_c_test(test_proc_table pulse-core)
tmt_add_c_test(test_net_apps pulse-core)
tmt_add_c_test(test_clip_hash clip-core)
tmt_add_c_test(test_clip_history clip-core)
tmt_add_c_test(test_clip_kind clip-core)
tmt_add_c_test(test_clip_store clip-core)
tmt_add_c_test(test_clip_text clip-core)
tmt_add_c_test(test_clip_terminal clip-core)
tmt_add_c_test(test_clip_paste clip-core)
tmt_add_c_test(test_clip_color clip-core)
tmt_add_c_test(test_clip_search clip-core)
tmt_add_c_test(test_clip_selection clip-core)
tmt_add_c_test(test_clip_remote clip-core)
tmt_add_c_test(test_clip_dib clip-core)
tmt_add_c_test(test_clip_format clip-core)
tmt_add_c_test(test_snap_geometry snap-core)
tmt_add_c_test(test_snap_filename snap-core)
tmt_add_c_test(test_snap_loupe snap-core)
tmt_add_c_test(test_snap_window snap-core)
tmt_add_c_test(test_snap_output snap-core)
tmt_add_c_test(test_snap_receipt snap-core)
tmt_add_c_test(test_snap_cli snap-core)
tmt_add_c_test(test_snap_shortcut snap-core)
tmt_add_c_test(test_sweep_match sweep-core)
tmt_add_c_test(test_sweep_system sweep-core)
tmt_add_c_test(test_sweep_win sweep-core)
tmt_add_c_test(test_sweep_groups sweep-core)
tmt_add_c_test(test_mic_state mic-core)
tmt_add_c_test(test_cam_state cam-core)
tmt_add_c_test(test_wave_bins wave-core)
tmt_add_c_test(test_wave_meter wave-core)
tmt_add_c_test(test_wave_fft wave-core)
tmt_add_c_test(test_wave_beat wave-core)
tmt_add_c_test(test_wave_level wave-core)
tmt_add_c_test(test_wave_color wave-core)
tmt_add_c_test(test_wave_particles wave-core)
tmt_add_c_test(test_wave_watchdog wave-core)
tmt_add_c_test(test_wave_scene wave-core)
tmt_add_c_test(test_wave_hud wave-core)
tmt_add_c_test(test_wave_ring wave-ring)
tmt_add_c_test(test_wave_sample_ring wave-sample-ring)
tmt_add_c_test(test_wave_pcm wave-ring)
target_link_libraries(test_wave_pcm PRIVATE wave-sample-ring)
tmt_add_c_test(test_rec_filename rec-core)
tmt_add_c_test(test_rec_time rec-core)
tmt_add_c_test(test_rec_size rec-core)
tmt_add_c_test(test_rec_session rec-core)
tmt_add_c_test(test_rec_quick rec-core)
tmt_add_c_test(test_rec_audio rec-core)
tmt_add_c_test(test_rec_budget rec-core)
tmt_add_c_test(test_hub_catalog hub-core)
tmt_add_c_test(test_hub_defaults hub-core)
tmt_add_c_test(test_hub_ipc hub-core)
tmt_add_c_test(test_hub_migrate hub-core)
tmt_add_c_test(test_hub_wire hub-core)
tmt_add_c_test(test_circuit_geom hub-core)
tmt_add_c_test(test_term_lines term-core)
tmt_add_c_test(test_term_hex term-core)
tmt_add_c_test(test_term_config term-core)
tmt_add_c_test(test_term_history term-core)
tmt_add_c_test(test_term_plot term-core)
tmt_add_c_test(test_term_host term-core)
tmt_add_c_test(test_vt_utf8 term-core)
tmt_add_c_test(test_vt_parser term-core)
tmt_add_c_test(test_vt_screen term-core)
target_compile_definitions(test_vt_screen PRIVATE VT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/vt")
tmt_add_c_test(test_askpass_wire term-core)
tmt_add_c_test(test_ssh_prompt term-core)
tmt_add_c_test(test_ssh_secret term-core)
tmt_add_c_test(test_term_rxview term-core)
tmt_add_c_test(test_sftp_codec term-core)
tmt_add_c_test(test_sftp_path term-core)
tmt_add_c_test(test_sftp_xfer term-core)
tmt_add_c_test(test_break_format break-core)
tmt_add_c_test(test_break_timer break-core)
tmt_add_c_test(test_break_nudge break-core)
tmt_add_c_test(test_break_stats break-core)
tmt_add_c_test(test_break_content break-core)
tmt_add_c_test(test_break_fullscreen break-core)
tmt_add_c_test(test_cal_date cal-core)
tmt_add_c_test(test_cal_lunar cal-core)
tmt_add_c_test(test_cal_canchi cal-core)
tmt_add_c_test(test_cal_term cal-core)
tmt_add_c_test(test_cal_holiday cal-core)

# Portable Windows helpers: compiled on every OS so macOS CI covers them.
add_executable(test_calc_windows test_calc_windows.c
  ${PROJECT_SOURCE_DIR}/modules/pulse/platform/windows/calc_windows.c)
target_include_directories(test_calc_windows PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/pulse/platform
  ${PROJECT_SOURCE_DIR}/modules/pulse/platform/windows)
target_link_libraries(test_calc_windows PRIVATE pulse-core)
tmt_set_warnings(test_calc_windows)
add_test(NAME test_calc_windows COMMAND test_calc_windows)

add_executable(test_clip_hdrop_windows test_clip_hdrop_windows.c
  ${PROJECT_SOURCE_DIR}/modules/clip/platform/windows/clip_hdrop_windows.c)
target_include_directories(test_clip_hdrop_windows PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/clip/platform/windows)
tmt_set_warnings(test_clip_hdrop_windows)
add_test(NAME test_clip_hdrop_windows COMMAND test_clip_hdrop_windows)
if(WIN32)
  # Clip's image codec path goes through the system imaging component.
  tmt_add_c_test(test_clip_image_windows clip-platform)
  # Snap's PNG writer replaces the target file only once the new one is complete.
  tmt_add_c_test(test_snap_png_windows snap-platform)
endif()

add_executable(test_snap_dib_windows test_snap_dib_windows.c
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows/snap_dib_windows.c)
target_include_directories(test_snap_dib_windows PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/snap/platform
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows)
target_link_libraries(test_snap_dib_windows PRIVATE snap-core)
tmt_set_warnings(test_snap_dib_windows)
add_test(NAME test_snap_dib_windows COMMAND test_snap_dib_windows)

add_executable(test_snap_receipt_dib test_snap_receipt_dib.c
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows/snap_dib_windows.c
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows/snap_receipt_dib.c)
target_include_directories(test_snap_receipt_dib PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/snap/platform
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows)
target_link_libraries(test_snap_receipt_dib PRIVATE snap-core)
tmt_set_warnings(test_snap_receipt_dib)
add_test(NAME test_snap_receipt_dib COMMAND test_snap_receipt_dib)

add_executable(test_snap_overlay_logic test_snap_overlay_logic.c
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows/snap_overlay_logic.c)
target_include_directories(test_snap_overlay_logic PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/snap/platform/windows)
target_link_libraries(test_snap_overlay_logic PRIVATE snap-core)
tmt_set_warnings(test_snap_overlay_logic)
add_test(NAME test_snap_overlay_logic COMMAND test_snap_overlay_logic)

add_executable(test_term_win_util test_term_win_util.c
  ${PROJECT_SOURCE_DIR}/modules/term/platform/windows/term_win_util.c)
target_include_directories(test_term_win_util PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/term/platform/windows
  ${PROJECT_SOURCE_DIR}/modules/term/platform)
target_link_libraries(test_term_win_util PRIVATE term-core)
tmt_set_warnings(test_term_win_util)
add_test(NAME test_term_win_util COMMAND test_term_win_util)

add_executable(test_term_win_ssh test_term_win_ssh.c
  ${PROJECT_SOURCE_DIR}/modules/term/platform/windows/term_win_ssh.c
  ${PROJECT_SOURCE_DIR}/modules/term/platform/windows/term_win_util.c)
target_include_directories(test_term_win_ssh PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/modules/term/platform/windows
  ${PROJECT_SOURCE_DIR}/modules/term/platform)
target_link_libraries(test_term_win_ssh PRIVATE term-core)
tmt_set_warnings(test_term_win_ssh)
add_test(NAME test_term_win_ssh COMMAND test_term_win_ssh)

if(WIN32)
  # Term askpass named pipe, end to end: the test starts itself as the helper.
  enable_language(CXX)
  add_executable(test_term_askpass_windows test_term_askpass_windows.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/TermAskpass.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/TermSsh.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/Strings.cpp)
  target_include_directories(test_term_askpass_windows PRIVATE
    ${PROJECT_SOURCE_DIR}/app/windows ${PROJECT_SOURCE_DIR}/resources/windows)
  target_compile_definitions(test_term_askpass_windows PRIVATE
    UNICODE _UNICODE _WIN32_WINNT=0x0A00 NOMINMAX "TMT_APP_NAME_W=L\"TMT Term Test\"")
  set_target_properties(test_term_askpass_windows PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  target_link_libraries(test_term_askpass_windows PRIVATE term-platform bcrypt crypt32 ole32 shell32 user32 advapi32)
  if(MSVC)
    target_compile_options(test_term_askpass_windows PRIVATE /utf-8)
  endif()
  tmt_set_warnings(test_term_askpass_windows)
  add_test(NAME test_term_askpass_windows COMMAND test_term_askpass_windows)

  # Term SFTP connection and worker against an in-memory server (the test itself, no ssh).
  add_executable(test_term_sftp_windows test_term_sftp_windows.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/TermSftpWorker.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/TermSftpConn.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/TermAskpass.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/TermSsh.cpp
    ${PROJECT_SOURCE_DIR}/app/windows/Strings.cpp)
  target_include_directories(test_term_sftp_windows PRIVATE
    ${PROJECT_SOURCE_DIR}/app/windows ${PROJECT_SOURCE_DIR}/resources/windows)
  target_compile_definitions(test_term_sftp_windows PRIVATE
    UNICODE _UNICODE _WIN32_WINNT=0x0A00 NOMINMAX "TMT_APP_NAME_W=L\"TMT Term Test\"")
  set_target_properties(test_term_sftp_windows PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  target_link_libraries(test_term_sftp_windows PRIVATE term-platform bcrypt crypt32 ole32 shell32 user32 advapi32)
  if(MSVC)
    target_compile_options(test_term_sftp_windows PRIVATE /utf-8)
  endif()
  tmt_set_warnings(test_term_sftp_windows)
  add_test(NAME test_term_sftp_windows COMMAND test_term_sftp_windows)
endif()

add_executable(test_tray_text test_tray_text.c ${PROJECT_SOURCE_DIR}/app/windows/tray_text.c)
target_include_directories(test_tray_text PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/app/windows)
tmt_set_warnings(test_tray_text)
add_test(NAME test_tray_text COMMAND test_tray_text)

add_executable(test_break_hold_windows test_break_hold_windows.c
  ${PROJECT_SOURCE_DIR}/app/windows/break_hold.c)
target_include_directories(test_break_hold_windows PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/app/windows)
target_link_libraries(test_break_hold_windows PRIVATE break-core)
tmt_set_warnings(test_break_hold_windows)
add_test(NAME test_break_hold_windows COMMAND test_break_hold_windows)

add_executable(test_cal_text_windows test_cal_text_windows.c
  ${PROJECT_SOURCE_DIR}/app/windows/cal_text.c
  ${PROJECT_SOURCE_DIR}/app/windows/tray_text.c)
target_include_directories(test_cal_text_windows PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/app/windows)
target_link_libraries(test_cal_text_windows PRIVATE cal-core)
target_compile_definitions(test_cal_text_windows PRIVATE
  CAL_TEST_RC="${PROJECT_SOURCE_DIR}/resources/windows/app.rc")
tmt_set_warnings(test_cal_text_windows)
add_test(NAME test_cal_text_windows COMMAND test_cal_text_windows)

if(APPLE)
  tmt_add_c_test(test_network_filter_macos pulse-platform)
  target_include_directories(test_network_filter_macos PRIVATE
    ${PROJECT_SOURCE_DIR}/modules/pulse/platform/macos)
  tmt_add_c_test(test_procs_macos pulse-platform)
  tmt_add_c_test(test_netinfo_macos pulse-platform)
  tmt_add_c_test(test_netapps_macos pulse-platform)
  tmt_add_c_test(test_clip_files_macos clip-platform)
  tmt_add_c_test(test_snap_image_macos snap-platform)
  tmt_add_c_test(test_serial_macos term-platform)
  tmt_add_c_test(test_pty_macos term-platform)
  tmt_add_c_test(test_proc_macos term-platform)

  # Clip's multi-image pick for terminal apps, on a private named pasteboard — Objective-C.
  add_executable(test_clip_terminal_macos test_clip_terminal_macos.m)
  target_include_directories(test_clip_terminal_macos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(test_clip_terminal_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_clip_terminal_macos PRIVATE clip-platform "-framework AppKit")
  tmt_set_warnings(test_clip_terminal_macos)
  add_test(NAME test_clip_terminal_macos COMMAND test_clip_terminal_macos)

  # Term SSH app-layer logic (argv building, prompt matching) — Objective-C, no UI.
  add_executable(test_term_ssh_macos test_term_ssh_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSSHSession.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSSHAuth.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermAskpass.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermVault.m)
  target_include_directories(test_term_ssh_macos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_definitions(test_term_ssh_macos PRIVATE TERM_SSH_TESTING)
  target_compile_options(test_term_ssh_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_term_ssh_macos PRIVATE term-platform
    "-framework Foundation" "-framework Security" "-framework LocalAuthentication")
  tmt_set_warnings(test_term_ssh_macos)
  add_test(NAME test_term_ssh_macos COMMAND test_term_ssh_macos)

  # System Settings' Quit & Reopen detection (shared app layer) — Objective-C, no UI.
  add_executable(test_quit_reopen_macos test_quit_reopen_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/TMTPrivacy.m)
  target_include_directories(test_quit_reopen_macos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_options(test_quit_reopen_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_quit_reopen_macos PRIVATE "-framework AppKit" "-framework ApplicationServices")
  tmt_set_warnings(test_quit_reopen_macos)
  add_test(NAME test_quit_reopen_macos COMMAND test_quit_reopen_macos)

  # Sweep system rows (argv, launch plists, keychain attributes) — Objective-C, no UI,
  # scratch files and fake attributes only.
  add_executable(test_sweep_system_macos test_sweep_system_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/SweepScanner.m
    ${PROJECT_SOURCE_DIR}/app/macos/SweepSystem.m
    ${PROJECT_SOURCE_DIR}/app/macos/SweepFinder.m
    ${PROJECT_SOURCE_DIR}/app/macos/SweepEntitlements.m)
  target_include_directories(test_sweep_system_macos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_definitions(test_sweep_system_macos PRIVATE SWEEP_SYSTEM_TESTING)
  target_compile_options(test_sweep_system_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_sweep_system_macos PRIVATE sweep-core
    "-framework Foundation" "-framework AppKit" "-framework Security" "-framework CoreServices")
  tmt_set_warnings(test_sweep_system_macos)
  add_test(NAME test_sweep_system_macos COMMAND test_sweep_system_macos)

  # Bundled defaults file (AppDefaults.plist) and its loader — Foundation only, no UI.
  add_executable(test_hub_defaults_macos test_hub_defaults_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/HubDefaults.m)
  target_include_directories(test_hub_defaults_macos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_definitions(test_hub_defaults_macos PRIVATE
    TMT_DEFAULTS_PLIST="${PROJECT_SOURCE_DIR}/resources/macos/AppDefaults.plist")
  target_compile_options(test_hub_defaults_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_hub_defaults_macos PRIVATE hub-core "-framework Foundation")
  tmt_set_warnings(test_hub_defaults_macos)
  add_test(NAME test_hub_defaults_macos COMMAND test_hub_defaults_macos)

  # Term SFTP app-layer logic (model, client, transfers) against /usr/libexec/sftp-server — no UI.
  add_executable(test_term_sftp_macos test_term_sftp_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSFTPModel.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSFTPClient.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSFTPTransfers.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSSHAuth.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermSSHSession.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermAskpass.m
    ${PROJECT_SOURCE_DIR}/app/macos/TermVault.m)
  target_include_directories(test_term_sftp_macos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_definitions(test_term_sftp_macos PRIVATE TERM_SSH_TESTING)
  target_compile_options(test_term_sftp_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_term_sftp_macos PRIVATE term-platform
    "-framework Foundation" "-framework Security" "-framework LocalAuthentication")
  tmt_set_warnings(test_term_sftp_macos)
  add_test(NAME test_term_sftp_macos COMMAND test_term_sftp_macos)
  set_tests_properties(test_term_sftp_macos PROPERTIES TIMEOUT 180)

  # Break storage and music item (no UI) — Objective-C.
  add_executable(test_break_macos test_break_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/BreakStore.m
    ${PROJECT_SOURCE_DIR}/app/macos/BreakMusic.m)
  target_include_directories(test_break_macos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_options(test_break_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_break_macos PRIVATE break-core "-framework AppKit" "-framework UniformTypeIdentifiers")
  tmt_set_warnings(test_break_macos)
  add_test(NAME test_break_macos COMMAND test_break_macos)

  # Cal clock, text and month grid helpers (no UI) — Objective-C, strings read from the source tree.
  add_executable(test_cal_macos test_cal_macos.m
    ${PROJECT_SOURCE_DIR}/app/macos/CalClock.m
    ${PROJECT_SOURCE_DIR}/app/macos/CalGrid.m
    ${PROJECT_SOURCE_DIR}/app/macos/CalText.m)
  target_include_directories(test_cal_macos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app/macos)
  target_compile_definitions(test_cal_macos PRIVATE CAL_TEST_RES="${PROJECT_SOURCE_DIR}/resources/macos")
  target_compile_options(test_cal_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_cal_macos PRIVATE cal-core "-framework Foundation")
  tmt_set_warnings(test_cal_macos)
  add_test(NAME test_cal_macos COMMAND test_cal_macos)

  # Snap clipboard contents on a private named pasteboard — Objective-C.
  add_executable(test_snap_clipboard_macos test_snap_clipboard_macos.m)
  target_include_directories(test_snap_clipboard_macos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(test_snap_clipboard_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_snap_clipboard_macos PRIVATE snap-platform "-framework AppKit")
  tmt_set_warnings(test_snap_clipboard_macos)
  add_test(NAME test_snap_clipboard_macos COMMAND test_snap_clipboard_macos)

  # Snap's receipt frame on real pixels, reading files and a private named pasteboard.
  add_executable(test_snap_receipt_macos test_snap_receipt_macos.m)
  target_include_directories(test_snap_receipt_macos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(test_snap_receipt_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_snap_receipt_macos PRIVATE snap-platform "-framework AppKit")
  tmt_set_warnings(test_snap_receipt_macos)
  add_test(NAME test_snap_receipt_macos COMMAND test_snap_receipt_macos)

  # Clip adding image data to Universal Clipboard file-only items — Objective-C.
  add_executable(test_clip_remote_macos test_clip_remote_macos.m)
  target_include_directories(test_clip_remote_macos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(test_clip_remote_macos PRIVATE -fobjc-arc)
  target_link_libraries(test_clip_remote_macos PRIVATE clip-platform "-framework AppKit")
  tmt_set_warnings(test_clip_remote_macos)
  add_test(NAME test_clip_remote_macos COMMAND test_clip_remote_macos)
endif()
if(APPLE)
  add_test(NAME check_localizations
    COMMAND ${CMAKE_COMMAND} -DRES=${PROJECT_SOURCE_DIR}/resources/macos
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_localizations.cmake)
endif()

# The repository is public: no task ids, internal paths, personal data or keys.
add_test(NAME check_public_hygiene
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_public_hygiene.cmake)

add_test(NAME check_dmg_assets
  COMMAND ${CMAKE_COMMAND} -DDS_STORE=${PROJECT_SOURCE_DIR}/assets/dmg/DS_Store
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_dmg_assets.cmake)
# Every module app has its own DMG layout (tools/dmg/make-ds-store.sh <module>).
# Keep in sync with TMT_ALL_MODULES in cmake/products.cmake.
foreach(m pulse clip snap rec mic cam wave sweep term break cal)
  add_test(NAME check_dmg_assets_${m}
    COMMAND ${CMAKE_COMMAND} -DDS_STORE=${PROJECT_SOURCE_DIR}/assets/dmg/${m}/DS_Store
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_dmg_assets.cmake)
endforeach()
add_test(NAME check_products
  COMMAND ${CMAKE_COMMAND} -DSRC=${PROJECT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_products.cmake)
add_test(NAME check_products_unknown
  COMMAND ${CMAKE_COMMAND} -DSRC=${PROJECT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_products_unknown.cmake)
# Passes only on the resolver's own error, not on any failure (wrong SRC, syntax error).
set_tests_properties(check_products_unknown PROPERTIES
  PASS_REGULAR_EXPRESSION "TMT_PRODUCT must be hub or one of")
if(APPLE)
  # Fast guard per product: configure only (no build), then check which app sources it
  # compiles, its Info.plist identity and permission declarations, and its entitlements.
  # hub/pulse: no permissions; rec: microphone + audio-input; wave: system audio capture;
  # break: none (reads device state only).
  # cal: none.
  foreach(p hub pulse snap rec wave break cal)
    add_test(NAME check_product_${p}
      COMMAND ${CMAKE_COMMAND} -DSRC=${PROJECT_SOURCE_DIR} -DPRODUCT=${p}
              -DWORK=${CMAKE_CURRENT_BINARY_DIR}/product-${p}
              -P ${CMAKE_CURRENT_SOURCE_DIR}/check_product_profile.cmake)
  endforeach()
endif()
if(APPLE AND TARGET tmt-utilities AND TMT_PRODUCT STREQUAL "snap")
  # The Snap app's command line (`TMT Snap receipt …`) on the built bundle.
  add_test(NAME check_snap_cli
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:tmt-utilities>
            -DIN=${PROJECT_SOURCE_DIR}/assets/brand/images/snap/tmt-snap-logo.png
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/snap-cli
            -DTMT_CLI=${PROJECT_SOURCE_DIR}/tools/cli/tmt
            -DAPPS_DIR=$<TARGET_BUNDLE_DIR:tmt-utilities>/..
            -DCHANNEL=${TMT_CHANNEL}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_snap_cli.cmake)
endif()
if(APPLE AND TMT_HARDEN_ACTIVE AND TARGET tmt-utilities)
  # Helpers the product must bundle next to its main exe.
  set(_tmt_required_helpers "")
  if(TMT_PRODUCT STREQUAL "term")
    set(_tmt_required_helpers tmt-term-askpass)
  endif()
  add_test(NAME check_release_hardening
    COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_BUNDLE_DIR:tmt-utilities> -DEXE=${TMT_OUTPUT_NAME}
            "-DREQUIRE_HELPERS=${_tmt_required_helpers}"
            -DSRC=${PROJECT_SOURCE_DIR} -DDSYM_DIR=${CMAKE_BINARY_DIR}/symbols
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_release_hardening.cmake)
endif()

add_test(NAME check_localizations_windows
  COMMAND ${CMAKE_COMMAND} -DRC=${PROJECT_SOURCE_DIR}/resources/windows/app.rc
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_localizations_windows.cmake)
# The check itself must catch an ID in one language only, a missing range, an out-of-range ID.
add_test(NAME check_localizations_windows_negative
  COMMAND ${CMAKE_COMMAND} -DRC_DIR=${PROJECT_SOURCE_DIR}/resources/windows
          -DWORK=${CMAKE_CURRENT_BINARY_DIR}/windows-localizations
          -DCHECK=${CMAKE_CURRENT_SOURCE_DIR}/check_localizations_windows.cmake
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_localizations_windows_negative.cmake)

# Windows product selection (pure CMake, runs on every OS): every listed product resolves, an
# unknown one is refused with the list of supported products.
add_test(NAME check_windows_products
  COMMAND ${CMAKE_COMMAND} -DSRC=${PROJECT_SOURCE_DIR}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_windows_products.cmake)
