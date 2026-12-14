# The R2 mesher, 12-step DiT forward kernel and house projection use only C++23.
add_library(omg_hillside_core STATIC
    engine/hillside/r2/sdf_dc.cpp engine/hillside/model/dit.cpp
    engine/hillside/housing_plan.cpp engine/hillside/building.cpp
    engine/hillside/furnish/layout.cpp game/hillside/generate.cpp)
target_link_libraries(omg_hillside_core PUBLIC omg_options)
target_compile_options(omg_hillside_core PRIVATE -ffp-contract=off -fno-fast-math $<$<CONFIG:Debug>:-O2>)

add_library(omg_hillside_play STATIC
    game/hillside/motion.cpp game/hillside/motion_route.cpp
    game/hillside/style.cpp game/hillside/style_facade.cpp game/hillside/style_props.cpp)
target_link_libraries(omg_hillside_play PUBLIC omg_hillside_core omg_home glm::glm)
target_compile_options(omg_hillside_play PRIVATE -ffp-contract=off)
target_link_libraries(omg_runtime PRIVATE omg_hillside_play)
target_sources(omg_runtime PRIVATE game/runtime/hillside_view.cpp)

set(OMG_HOUSE_MODELS "${PROJECT_SOURCE_DIR}/assets/hillside")
foreach(stage IN ITEMS a b)
  configure_file("${OMG_HOUSE_MODELS}/${stage}/dit_fp32.bin"
                 "${CMAKE_CURRENT_BINARY_DIR}/assets/hillside/${stage}/dit_fp32.bin" COPYONLY)
endforeach()

if(BUILD_TESTING)
  add_executable(omg_hillside_core_tests tests/hillside_core.cpp)
  target_link_libraries(omg_hillside_core_tests PRIVATE omg_hillside_core)
  add_test(NAME hillside.core COMMAND omg_hillside_core_tests "${OMG_HOUSE_MODELS}")
  add_executable(omg_hillside_dit_tests tests/hillside_core_dit.cpp)
  target_link_libraries(omg_hillside_dit_tests PRIVATE omg_hillside_core)
  target_compile_options(omg_hillside_dit_tests PRIVATE -ffp-contract=off -fno-fast-math)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT OMG_SANITIZER)
    target_link_options(omg_hillside_dit_tests PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc)
    target_compile_definitions(omg_hillside_dit_tests PRIVATE OMG_WRAP_MALLOC)
  endif()
  foreach(stage IN ITEMS a b)
    add_test(NAME hillside.golden_${stage} COMMAND omg_hillside_dit_tests
      "${OMG_HOUSE_MODELS}/${stage}/dit_fp32.bin" "${OMG_HOUSE_MODELS}/${stage}/golden_fp32.bin"
      "${OMG_HOUSE_MODELS}/${stage}/dit_fp16.bin" "${OMG_HOUSE_MODELS}/${stage}/golden_fp16.bin")
  endforeach()
  add_test(NAME hillside.golden_ground COMMAND omg_hillside_dit_tests
    "${OMG_HOUSE_MODELS}/a/dit_fp32.bin" "${OMG_HOUSE_MODELS}/a/lower_fp32.bin"
    "${OMG_HOUSE_MODELS}/a/dit_fp16.bin" "${OMG_HOUSE_MODELS}/a/lower_fp16.bin")
  foreach(track IN ITEMS motion style)
      add_executable(omg_hillside_${track}_tests "tests/hillside_${track}.cpp")
      target_link_libraries(omg_hillside_${track}_tests PRIVATE omg_hillside_play)
      add_test(NAME hillside.${track} COMMAND omg_hillside_${track}_tests "${OMG_HOUSE_MODELS}")
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.hillside COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/hillside_graphics.py"
        $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/hillside-captures")
    set_tests_properties(runtime.hillside PROPERTIES TIMEOUT 240 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_walkable_resident_models_tests tests/walkable_resident_models.cpp)
  target_link_libraries(omg_walkable_resident_models_tests PRIVATE omg_hillside_core)
  add_test(NAME settlement.walkable_resident_models COMMAND omg_walkable_resident_models_tests
    "${PROJECT_SOURCE_DIR}/assets")
endif()
