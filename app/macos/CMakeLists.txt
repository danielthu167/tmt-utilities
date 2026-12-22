# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Shared app shell. AppSettings.m also defines TMTAppDisplayName() and reads Pulse's
# settings helpers, so every product links pulse-core.
set(TMT_APP_SOURCES
  main.m
  AppDelegate.m
  AppSettings.m
  LaunchAtLogin.m
  MainWindowController.m
  HotKeyCenter.m
  AppStatusItem.m
  ModuleStatusItem.m
  HubLink.m
  TMTLanguage.m
  TMTAppPeers.m
  TMTTheme.m
  TMTPrivacy.m
  TMTPermissionGate.m
  TMTReset.m
  TMTCircuitBackgroundView.m)

# App-layer sources and libraries per module; only the product's modules are built
# (TMT_PRODUCT, cmake/products.cmake).
set(tmt_app_pulse_sources PulseStatusRenderer.m PulseChartView.m PulseProcessListView.m
    PulseUsageView.m PulseMetricPanel.m PulsePublicIP.m PulseStatusController.m)
set(tmt_app_pulse_libs pulse-platform)
set(tmt_app_clip_sources ClipPaster.m ClipAppColor.m ClipCardView.m ClipPickerPanel.m
    ClipSearchGlowView.m ClipSecretBox.m ClipController.m)
set(tmt_app_clip_libs clip-platform)
set(tmt_app_snap_sources SnapMouseTap.m SnapReceipt.m SnapController.m)
set(tmt_app_snap_libs)
# Snap's area/window picker: part of the Snap module, borrowed by Rec (TMT_PRODUCT_SHARED).
set(tmt_app_snap_overlay_sources SnapOverlayWindow.m SnapLoupeLayer.m)
set(tmt_app_snap_overlay_libs snap-platform)
set(tmt_app_sweep_sources SweepScanner.m SweepSystem.m SweepFinder.m SweepEntitlements.m SweepController.m)
set(tmt_app_sweep_libs sweep-core)
set(tmt_app_mic_sources MicController.m)
set(tmt_app_mic_libs mic-platform)
set(tmt_app_cam_sources CamController.m)
set(tmt_app_cam_libs cam-platform)
set(tmt_app_wave_sources WaveController.m WaveRecLink.m WaveOverlay.m WaveVisualizerWindow.m
    WaveVisualizerView.m WaveLevelMeterView.m)
set(tmt_app_wave_libs wave-platform)
set(tmt_app_rec_sources RecRecorder.m RecWaveLink.m RecPanel.m RecCountdownWindow.m RecAreaFrame.m RecController.m)
set(tmt_app_rec_libs rec-core)
set(tmt_app_term_sources TermSession.m TermSFTPModel.m TermSFTPClient.m TermSFTPTransfers.m TermSFTPPaneView.m TermSFTPTransferListView.m TermSFTPTabController.m TermConsoleView.m TermPlotView.m TermController.m TermAskpass.m TermVault.m TermSSHSession.m TermSSHAuth.m TermVTView.m TermSSHPrompts.m
    TermSidebar.m TermHostEditor.m TermTabStrip.m TermSSHTabController.m)
set(tmt_app_term_libs term-platform "-framework LocalAuthentication" "-framework CoreText")
set(tmt_app_break_sources BreakSignals.m BreakStore.m BreakMusic.m BreakBanner.m BreakWindowSupport.m BreakOverlay.m BreakScreenWindow.m BreakController.m)
set(tmt_app_break_libs break-core "-framework CoreAudio" "-framework CoreMediaIO")
set(tmt_app_cal_sources CalClock.m CalText.m CalGrid.m CalMonthView.m CalPopover.m CalController.m)
set(tmt_app_cal_libs cal-core)

set(TMT_APP_MODULE_LIBS)
foreach(m IN LISTS TMT_ALL_MODULES)
  string(TOUPPER ${m} M)
  if(m IN_LIST TMT_PRODUCT_MODULES)
    set(TMT_WITH_${M} 1)
    list(APPEND TMT_APP_SOURCES ${tmt_app_${m}_sources})
    list(APPEND TMT_APP_MODULE_LIBS ${tmt_app_${m}_libs})
  else()
    set(TMT_WITH_${M} 0)
  endif()
endforeach()
set(_tmt_shared ${TMT_PRODUCT_SHARED})
if(TMT_WITH_SNAP)
  list(APPEND _tmt_shared snap_overlay)
endif()
if(_tmt_shared)
  list(REMOVE_DUPLICATES _tmt_shared)
endif()
foreach(s IN LISTS _tmt_shared)
  list(APPEND TMT_APP_SOURCES ${tmt_app_${s}_sources})
  list(APPEND TMT_APP_MODULE_LIBS ${tmt_app_${s}_libs})
endforeach()
# Shared AppSettings.m needs pulse-core; pulse-platform already brings it.
if(NOT TMT_WITH_PULSE)
  list(APPEND TMT_APP_MODULE_LIBS pulse-core)
endif()
# Every product talks to the Hub channel (hub_ipc) — module apps through HubLink.m.
list(APPEND TMT_APP_MODULE_LIBS hub-core)
# Every product reads the bundled defaults file (resources/macos/AppDefaults.plist).
list(APPEND TMT_APP_SOURCES HubDefaults.m)
# The hub product has no modules: it lists the installed module apps instead.
if(TMT_PRODUCT_MODULES STREQUAL "")
  set(TMT_IS_HUB 1)
  list(APPEND TMT_APP_SOURCES HubAppsSection.m HubRemote.m HubReset.m)
else()
  set(TMT_IS_HUB 0)
  # Module apps take over their data from the old all-in-one (hub_migrate.h).
  list(APPEND TMT_APP_SOURCES LegacyMigration.m)
endif()
# Snap opens tmt-snap://receipt (a web page hands it an image to frame); beta gets its own
# scheme so a development build never takes the installed app's links.
set(TMT_URL_SCHEME "")
set(TMT_URL_TYPES "")
if(TMT_WITH_SNAP)
  set(TMT_URL_SCHEME "tmt-snap")
  if(TMT_CHANNEL STREQUAL "beta")
    set(TMT_URL_SCHEME "tmt-snap-beta")
  endif()
  string(APPEND TMT_URL_TYPES
    "    <key>CFBundleURLTypes</key>\n"
    "    <array>\n"
    "        <dict>\n"
    "            <key>CFBundleURLName</key>\n"
    "            <string>${TMT_BUNDLE_ID}</string>\n"
    "            <key>CFBundleURLSchemes</key>\n"
    "            <array>\n"
    "                <string>${TMT_URL_SCHEME}</string>\n"
    "            </array>\n"
    "        </dict>\n"
    "    </array>\n")
endif()
configure_file(tmt_product.h.in ${CMAKE_BINARY_DIR}/generated/tmt_product.h @ONLY)

set(TMT_APP_RESOURCES)
foreach(lang en vi)
  foreach(name Localizable InfoPlist)
    set(strings_file ${PROJECT_SOURCE_DIR}/resources/macos/${lang}.lproj/${name}.strings)
    set_source_files_properties(${strings_file} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/${lang}.lproj)
    list(APPEND TMT_APP_RESOURCES ${strings_file})
  endforeach()
endforeach()

set(defaults_file ${PROJECT_SOURCE_DIR}/resources/macos/AppDefaults.plist)
set_source_files_properties(${defaults_file} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
list(APPEND TMT_APP_RESOURCES ${defaults_file})

set(app_icon ${TMT_PRODUCT_ICON})
set_source_files_properties(${app_icon} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
list(APPEND TMT_APP_RESOURCES ${app_icon})

# Each app declares only the permissions its own modules use (InfoPlist.strings localizes them;
# unused keys there are ignored).
set(TMT_USAGE_DESCRIPTIONS "")
if(TMT_WITH_WAVE)
  string(APPEND TMT_USAGE_DESCRIPTIONS
    "    <key>NSAudioCaptureUsageDescription</key>\n"
    "    <string>Wave shows a live waveform of the sound your Mac is playing. Audio never leaves your Mac and is not saved.</string>\n")
endif()
if(TMT_WITH_REC)
  string(APPEND TMT_USAGE_DESCRIPTIONS
    "    <key>NSMicrophoneUsageDescription</key>\n"
    "    <string>Rec records your voice into screen recordings when you turn the microphone on. Audio stays on your Mac.</string>\n")
endif()
if(TMT_WITH_SWEEP)
  string(APPEND TMT_USAGE_DESCRIPTIONS
    "    <key>NSAppleEventsUsageDescription</key>\n"
    "    <string>Sweep asks Finder to move apps you could not remove yourself (such as App Store apps) to the Trash. Finder asks for your password.</string>\n")
endif()
if(TMT_WITH_TERM)
  string(APPEND TMT_USAGE_DESCRIPTIONS
    "    <key>NSLocalNetworkUsageDescription</key>\n"
    "    <string>Term connects over SSH and SFTP to hosts on your local network that you choose.</string>\n")
endif()
configure_file(Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)

# Hardened-runtime exceptions, one file per product: Rec needs audio input (its microphone
# track), Sweep sends Apple Events to Finder (removing apps the user cannot rename).
set(TMT_ENTITLEMENTS "")
if(TMT_WITH_REC)
  set(TMT_ENTITLEMENTS ${CMAKE_CURRENT_BINARY_DIR}/TMTUtilities.entitlements)
  configure_file(TMTUtilities.entitlements ${TMT_ENTITLEMENTS} COPYONLY)
elseif(TMT_WITH_SWEEP)
  set(TMT_ENTITLEMENTS ${CMAKE_CURRENT_BINARY_DIR}/SweepUtilities.entitlements)
  configure_file(SweepUtilities.entitlements ${TMT_ENTITLEMENTS} COPYONLY)
endif()

# Non-fatal early warning: channel resolved to "prod" at configure time but
# the tree is now dirty and the channel was never explicitly forced. Runs on
# every build so it stays useful even when nobody re-runs cmake by hand.
if(TMT_RELEASE_CHANNEL STREQUAL "")
  set(_tmt_channel_forced FALSE)
else()
  set(_tmt_channel_forced TRUE)
endif()
add_custom_target(tmt-channel-check ALL
  COMMAND ${CMAKE_COMMAND}
          -DTMT_SOURCE_DIR=${PROJECT_SOURCE_DIR}
          -DTMT_CHANNEL=${TMT_CHANNEL}
          -DTMT_CHANNEL_FORCED=${_tmt_channel_forced}
          -P ${PROJECT_SOURCE_DIR}/cmake/check_channel.cmake
  VERBATIM)

add_executable(tmt-utilities MACOSX_BUNDLE ${TMT_APP_SOURCES} ${TMT_APP_RESOURCES})
add_dependencies(tmt-utilities tmt-channel-check)
set_target_properties(tmt-utilities PROPERTIES
  OUTPUT_NAME ${TMT_OUTPUT_NAME}
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist)
target_compile_options(tmt-utilities PRIVATE -fobjc-arc)
target_include_directories(tmt-utilities PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(tmt-utilities PRIVATE
  ${TMT_APP_MODULE_LIBS}
  "-framework AppKit"
  "-framework ServiceManagement"
  "-framework Carbon"
  "-framework ApplicationServices"
  "-framework ImageIO"
  "-framework QuartzCore"
  "-framework Metal"
  "-framework MetalKit"
  "-framework Network"
  "-framework CoreWLAN"
  "-framework SystemConfiguration"
  "-framework UniformTypeIdentifiers"
  "-framework UserNotifications"
  "-framework ScreenCaptureKit"
  "-framework AVFoundation"
  "-framework CoreMedia"
  "-framework CoreServices"
  "-framework Security")
tmt_set_warnings(tmt-utilities)

# Hardening: drop dead code, keep debug info only in a private dSYM (build/symbols/, never
# in the bundle or DMG), then strip local symbols. POST_BUILD runs only when the exe
# relinks, so the dSYM always comes from the unstripped binary; the ALL sign target below
# re-runs on every build/install/release and must never touch it.
if(TMT_HARDEN_ACTIVE)
  target_link_options(tmt-utilities PRIVATE -Wl,-dead_strip)
  add_custom_command(TARGET tmt-utilities POST_BUILD
    COMMAND dsymutil $<TARGET_FILE:tmt-utilities> -o ${CMAKE_BINARY_DIR}/symbols/${TMT_OUTPUT_NAME}.dSYM
    COMMAND strip -x $<TARGET_FILE:tmt-utilities>
    VERBATIM)
endif()

# Signing identity. A fixed identity (tools/signing/setup-local-identity.sh, once per
# Mac) keeps Screen Recording / Accessibility grants across rebuilds and updates: TCC
# then matches bundle id + certificate. Ad-hoc ("-") changes the code hash every build,
# so macOS silently drops the grant (the toggle still shows on). Ad-hoc stays the
# fallback so a fresh machine still builds.
set(TMT_CODESIGN_IDENTITY "TMT Utilities Local Signing" CACHE STRING
    "codesign identity for the macOS app; '-' forces ad-hoc")
set(TMT_CODESIGN_SIGN_AS "-")
if(NOT TMT_CODESIGN_IDENTITY STREQUAL "-")
  execute_process(COMMAND security find-identity -v -p codesigning
                  OUTPUT_VARIABLE _tmt_identities ERROR_QUIET)
  string(FIND "${_tmt_identities}" "\"${TMT_CODESIGN_IDENTITY}\"" _tmt_identity_at)
  if(_tmt_identity_at GREATER -1)
    set(TMT_CODESIGN_SIGN_AS "${TMT_CODESIGN_IDENTITY}")
  else()
    message(WARNING "Code signing identity \"${TMT_CODESIGN_IDENTITY}\" not found: signing ad-hoc, "
                    "so macOS permissions reset on every update. Run tools/signing/setup-local-identity.sh "
                    "once, then re-run cmake.")
  endif()
endif()
message(STATUS "macOS code signing: ${TMT_CODESIGN_SIGN_AS}")
# The root `release` target signs the DMG with the same identity.
set(TMT_CODESIGN_SIGN_AS "${TMT_CODESIGN_SIGN_AS}" PARENT_SCOPE)

# Required for SMAppService (Launch at Login) on local builds.
# Separate target so it runs after CMake has copied the .lproj resources into
# the bundle (a POST_BUILD step runs before that and breaks the seal).
# With TMT_HARDEN the signature carries the hardened runtime. For a public release set
# TMT_CODESIGN_IDENTITY to "Developer ID Application: <name> (<team>)": the same path then
# adds a secure timestamp, and cmake/release.cmake signs + notarizes the DMG.
add_custom_target(tmt-utilities-sign ALL
  COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_BUNDLE_DIR:tmt-utilities>
          -DIDENTITY=${TMT_CODESIGN_SIGN_AS} -DHARDEN=${TMT_HARDEN_ACTIVE}
          -DENTITLEMENTS=${TMT_ENTITLEMENTS} -DEXE=${TMT_OUTPUT_NAME}
          -P ${PROJECT_SOURCE_DIR}/cmake/sign_macos.cmake
  VERBATIM)
add_dependencies(tmt-utilities-sign tmt-utilities)

# Term: the SSH_ASKPASS helper ssh runs, bundled next to the main exe (Contents/MacOS) and
# signed by sign_macos.cmake before the bundle. Copied by a stamped custom command, not a
# POST_BUILD on the main exe (that runs only when the exe relinks).
if(TMT_WITH_TERM)
  add_executable(tmt-term-askpass askpass/tmt_term_askpass.c)
  tmt_set_warnings(tmt-term-askpass)
  set_target_properties(tmt-term-askpass PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/helpers)
  target_link_libraries(tmt-term-askpass PRIVATE term-core)
  set(_tmt_askpass_bundled "$<TARGET_BUNDLE_CONTENT_DIR:tmt-utilities>/MacOS/tmt-term-askpass")
  set(_tmt_askpass_stamp "${CMAKE_CURRENT_BINARY_DIR}/helpers/.askpass-copied")
  set(_tmt_askpass_strip)
  if(TMT_HARDEN_ACTIVE)
    target_link_options(tmt-term-askpass PRIVATE -Wl,-dead_strip)
    set(_tmt_askpass_strip COMMAND strip -x "${_tmt_askpass_bundled}")
  endif()
  add_custom_command(OUTPUT "${_tmt_askpass_stamp}"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:tmt-term-askpass>" "${_tmt_askpass_bundled}"
    ${_tmt_askpass_strip}
    COMMAND ${CMAKE_COMMAND} -E touch "${_tmt_askpass_stamp}"
    DEPENDS tmt-term-askpass tmt-utilities
    VERBATIM)
  add_custom_target(tmt-term-askpass-copy DEPENDS "${_tmt_askpass_stamp}")
  if(TARGET tmt-utilities-sign)
    add_dependencies(tmt-utilities-sign tmt-term-askpass-copy)
  endif()
endif()

# `cmake --install build` copies the bundle to /Applications (Spotlight,
# Launchpad and Launch at Login then use the installed copy) and re-signs it,
# since install rewrites files inside the bundle.
set(TMT_INSTALL_DIR "/Applications" CACHE PATH "Where cmake --install puts the app bundle")

# Guard against installing a stale "prod" build: cmake/version.cmake resolves
# the channel once, at configure time. If the tree was clean then but has
# uncommitted changes now (and nobody forced the channel with
# -DTMT_RELEASE_CHANNEL=prod), `cmake --install` would otherwise copy beta (work-in-progress) code
# into /Applications wearing the prod bundle id, sharing settings/history/
# permissions with the real installed app. This must run before the bundle is
# copied, so it is a separate install(CODE ...) placed before install(TARGETS
# ...) below (install() code runs in declaration order).
if(TMT_CHANNEL STREQUAL "prod" AND TMT_RELEASE_CHANNEL STREQUAL "")
  install(CODE "
    find_program(_tmt_install_git git)
    if(_tmt_install_git)
      execute_process(
        COMMAND \"\${_tmt_install_git}\" status --porcelain --untracked-files=normal
        WORKING_DIRECTORY \"${PROJECT_SOURCE_DIR}\"
        OUTPUT_VARIABLE _tmt_install_dirty
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
      if(NOT _tmt_install_dirty STREQUAL \"\")
        message(FATAL_ERROR \"Refusing to install prod from a tree with uncommitted changes; re-run cmake to get a beta build, or pass -DTMT_RELEASE_CHANNEL=prod explicitly.\")
      endif()
    endif()
  ")
endif()

install(TARGETS tmt-utilities BUNDLE DESTINATION "${TMT_INSTALL_DIR}")
install(CODE "
  set(app \"\$ENV{DESTDIR}${TMT_INSTALL_DIR}/${TMT_OUTPUT_NAME}.app\")
  execute_process(COMMAND \"${CMAKE_COMMAND}\" \"-DAPP=\${app}\" \"-DIDENTITY=${TMT_CODESIGN_SIGN_AS}\"
                          -DHARDEN=${TMT_HARDEN_ACTIVE}
                          \"-DENTITLEMENTS=${TMT_ENTITLEMENTS}\" \"-DEXE=${TMT_OUTPUT_NAME}\" -P \"${PROJECT_SOURCE_DIR}/cmake/sign_macos.cmake\"
                  RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR \"codesign failed for \${app}\")
  endif()
  message(STATUS \"Installed and signed \${app}\")
")
