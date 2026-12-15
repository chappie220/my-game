add_library(omg_highrise_core STATIC
  game/highrise/scene.cpp game/highrise/apartment.cpp game/highrise/clusters.cpp
  game/highrise/mixed_ground.cpp game/highrise/mixed_upper.cpp)
target_link_libraries(omg_highrise_core PUBLIC omg_hillside_core)
target_compile_options(omg_highrise_core PRIVATE -ffp-contract=off -fno-fast-math $<$<CONFIG:Debug>:-O2>)

add_library(omg_highrise_play STATIC game/highrise/motion.cpp game/highrise/motion_route.cpp)
target_link_libraries(omg_highrise_play PUBLIC omg_highrise_core omg_hillside_play)
target_compile_options(omg_highrise_play PRIVATE -ffp-contract=off)
target_link_libraries(omg_runtime PRIVATE omg_highrise_play)
target_sources(omg_runtime PRIVATE game/runtime/highrise_view.cpp game/runtime/highrise_models.cpp)

set(OMG_ASSETS "${PROJECT_SOURCE_DIR}/assets")
set(OMG_COMMERCIAL "${OMG_ASSETS}/highrise/commercial")
configure_file("${OMG_COMMERCIAL}/commercial.bin"
  "${CMAKE_CURRENT_BINARY_DIR}/assets/highrise/commercial/commercial.bin" COPYONLY)
if(BUILD_TESTING)
  add_test(NAME highrise.golden_commercial COMMAND omg_hillside_dit_tests
    "${OMG_COMMERCIAL}/commercial.bin" "${OMG_COMMERCIAL}/golden_fp32.bin"
    "${OMG_COMMERCIAL}/commercial_fp16.bin" "${OMG_COMMERCIAL}/golden_fp16.bin")
  add_executable(omg_commercial_tests tests/highrise_commercial.cpp)
  target_link_libraries(omg_commercial_tests PRIVATE omg_hillside_core)
  target_compile_options(omg_commercial_tests PRIVATE -ffp-contract=off -fno-fast-math $<$<CONFIG:Debug>:-O2>)
  add_test(NAME highrise.commercial_semantics COMMAND omg_commercial_tests "${OMG_COMMERCIAL}/commercial.bin")
  foreach(test IN ITEMS scene motion)
    add_executable(omg_highrise_${test}_tests "tests/highrise_${test}.cpp")
    target_link_libraries(omg_highrise_${test}_tests PRIVATE omg_highrise_play)
    # Inline altitude calculations must round exactly as in omg_highrise_core.
    target_compile_options(omg_highrise_${test}_tests PRIVATE -ffp-contract=off)
    if(test STREQUAL "motion")
      add_test(NAME highrise.motion COMMAND omg_highrise_motion_tests "${OMG_ASSETS}" 1 4 both 5)
    else()
      add_test(NAME highrise.scene COMMAND omg_highrise_scene_tests "${OMG_ASSETS}")
    endif()
    set_tests_properties(highrise.${test} PROPERTIES TIMEOUT 240)
  endforeach()
  # Shard the 64 seeds so CTest can exercise them in parallel in both modes.
  set(curtain_timeout 600)
  if(OMG_SANITIZER)
    # Instrumented apartment inference repeats the full neural program per
    # unit; retain all seeds without racing the plain Release watchdog.
    set(curtain_timeout 1800)
  endif()
  foreach(first IN ITEMS 0 8 16 24 32 40 48 56)
    add_test(NAME highrise.curtain_seed_${first}
      COMMAND omg_highrise_scene_tests "${OMG_ASSETS}" 8 ${first})
    set_tests_properties(highrise.curtain_seed_${first} PROPERTIES TIMEOUT ${curtain_timeout})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.highrise COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/tests/highrise_graphics.py" $<TARGET_FILE:omg_runtime>
      "${CMAKE_BINARY_DIR}/highrise-captures")
    set_tests_properties(runtime.highrise PROPERTIES TIMEOUT 300 LABELS gpu RUN_SERIAL ON
      ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_mixed_motion_tests tests/mixed_motion.cpp)
  target_link_libraries(omg_mixed_motion_tests PRIVATE omg_highrise_play)
  target_compile_options(omg_mixed_motion_tests PRIVATE -ffp-contract=off)
  # The 64-building scenario sweep is a Release acceptance job; the
  # instrumented preset covers the identical geometry and full replay
  # for 4 canaries without duplicating the very long highrise stress sweep.
  if(OMG_SANITIZER)
    add_test(NAME mixed.scene_instrumented COMMAND omg_mixed_motion_tests "${OMG_ASSETS}" 4 4 5)
    set_tests_properties(mixed.scene_instrumented PROPERTIES TIMEOUT 1200)
  elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    foreach(first IN ITEMS 0 8 16 24 32 40 48 56)
      add_test(NAME mixed.scene_${first} COMMAND omg_mixed_motion_tests "${OMG_ASSETS}" 8 ${first} 5)
      set_tests_properties(mixed.scene_${first} PROPERTIES TIMEOUT 900)
    endforeach()
  else()
    add_test(NAME mixed.scene_smoke COMMAND omg_mixed_motion_tests "${OMG_ASSETS}" 1 4 5)
    set_tests_properties(mixed.scene_smoke PROPERTIES TIMEOUT 240)
  endif()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.mixed COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/tests/mixed_graphics.py" $<TARGET_FILE:omg_runtime>
      "${CMAKE_BINARY_DIR}/mixed-captures")
    set_tests_properties(runtime.mixed PROPERTIES TIMEOUT 240 LABELS gpu RUN_SERIAL ON
      ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
  endif()
endif()
