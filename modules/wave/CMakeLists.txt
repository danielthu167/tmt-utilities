# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
add_library(wave-core STATIC
  core/wave_bins.c
  core/wave_meter.c
  core/wave_fft.c
  core/wave_color_effects.c
  core/wave_beat.c
  core/wave_level.c
  core/wave_particles.c
  core/wave_scene.c
  core/wave_hud.c
  core/wave_watchdog.c
  core/wave_pcm.c)
target_include_directories(wave-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
tmt_set_warnings(wave-core)
# Core stays C99 (portable to MSVC); platform/app layers may use C11.
set_target_properties(wave-core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)

# Lock-free SPSC ring between the audio thread and the UI. C11 for <stdatomic.h>;
# still OS-neutral so the Windows capture can reuse it.
add_library(wave-ring STATIC
  ring/wave_ring.c)
target_include_directories(wave-ring PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ring)
target_link_libraries(wave-ring PUBLIC wave-core)
tmt_set_warnings(wave-ring)
set_target_properties(wave-ring PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(MSVC)
  # MSVC 17.8+ ships <stdatomic.h> behind this switch; keeps the WIN32 build (and test_wave_ring) working.
  target_compile_options(wave-ring PUBLIC $<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()

# Second SPSC ring: raw mono samples for the FFT visualizer, alongside wave-ring's
# per-hop bins. Same C11/no-allocation contract, so Windows can reuse it too.
add_library(wave-sample-ring STATIC
  ring/wave_sample_ring.c)
target_include_directories(wave-sample-ring PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ring)
tmt_set_warnings(wave-sample-ring)
set_target_properties(wave-sample-ring PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(MSVC)
  target_compile_options(wave-sample-ring PUBLIC $<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()

# System audio capture: macOS process tap and Windows WASAPI loopback.
if(APPLE)
  add_library(wave-platform STATIC
    platform/macos/wave_capture_macos.m)
  target_compile_options(wave-platform PRIVATE -fobjc-arc)
  target_link_libraries(wave-platform PUBLIC wave-ring wave-sample-ring
    "-framework CoreAudio" "-framework Foundation")
elseif(WIN32)
  add_library(wave-platform STATIC
    platform/windows/wave_capture_windows.c)
  target_link_libraries(wave-platform PUBLIC wave-ring wave-sample-ring ole32 uuid avrt ksuser)
endif()
if(TARGET wave-platform)
  target_include_directories(wave-platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform)
  tmt_set_warnings(wave-platform)
endif()
