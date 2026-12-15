target_sources(omg_runtime PRIVATE game/runtime/walkable_view.cpp
  game/settlement/walkable_plan.cpp game/settlement/walkable_facade.cpp game/settlement/walkable_terrain.cpp
  game/settlement/walkable_walk.cpp game/settlement/walkable_props.cpp)
if(BUILD_TESTING)
  add_executable(omg_walkable_terrain_tests tests/walkable_terrain.cpp
    game/settlement/walkable_plan.cpp game/settlement/walkable_terrain.cpp)
  target_link_libraries(omg_walkable_terrain_tests PRIVATE omg_hillside_core glm::glm)
  add_test(NAME walkable.terrain COMMAND omg_walkable_terrain_tests)
  add_executable(omg_walkable_props_tests tests/walkable_props.cpp
    game/settlement/walkable_plan.cpp game/settlement/walkable_props.cpp)
  target_link_libraries(omg_walkable_props_tests PRIVATE omg_options)
  add_test(NAME walkable.street_geometry COMMAND omg_walkable_props_tests)
  add_executable(omg_walkable_plan_tests tests/walkable_plan.cpp game/settlement/walkable_plan.cpp)
  target_link_libraries(omg_walkable_plan_tests PRIVATE omg_options)
  add_test(NAME walkable.parcels COMMAND omg_walkable_plan_tests)
  add_executable(omg_walkable_stream_tests tests/walkable_stream.cpp)
  target_link_libraries(omg_walkable_stream_tests PRIVATE omg_options)
  add_test(NAME walkable.stream_lifecycle COMMAND omg_walkable_stream_tests)
endif()
if(BUILD_TESTING)
  add_executable(omg_walkable_payload_tests tests/walkable_payload.cpp
    game/settlement/walkable_plan.cpp game/settlement/walkable_walk.cpp game/settlement/walkable_props.cpp)
  target_link_libraries(omg_walkable_payload_tests PRIVATE omg_highrise_play)
  add_test(NAME walkable.payload COMMAND omg_walkable_payload_tests "${PROJECT_SOURCE_DIR}/assets")
  set_tests_properties(walkable.payload PROPERTIES TIMEOUT 1200)
  add_test(NAME xiangzhou.vehicle_stream COMMAND omg_walkable_payload_tests "${PROJECT_SOURCE_DIR}/assets" drive)
  set_tests_properties(xiangzhou.vehicle_stream PROPERTIES TIMEOUT 1200)
  if(OMG_SANITIZER STREQUAL "address")
    # The 20 full reloads exceeded 1200s on software-rendered CI under sanitizer load.
    set_tests_properties(walkable.payload PROPERTIES TIMEOUT 3600)
  endif()
endif()
if(BUILD_TESTING AND OMG_GRAPHICS_TESTS)
  add_test(NAME runtime.walkable COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tests/walkable_graphics.py" $<TARGET_FILE:omg_runtime>
    "${CMAKE_BINARY_DIR}/walkable-captures")
  set_tests_properties(runtime.walkable PROPERTIES TIMEOUT 600 LABELS gpu RUN_SERIAL ON
    ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
endif()

find_package(PNG 1.6 REQUIRED)
find_package(json-c CONFIG REQUIRED)
add_library(omg_gltf_character engine/resources/gltf_character.cpp)
target_link_libraries(omg_gltf_character PUBLIC omg_options glm::glm PRIVATE PNG::PNG json-c::json-c)
add_library(omg_character game/character/creator.cpp game/character/model.cpp)
target_compile_definitions(omg_character PRIVATE OMG_CHARACTER_DIR="${PROJECT_SOURCE_DIR}/assets/character")
target_link_libraries(omg_character PUBLIC omg_gltf_character)
target_link_libraries(omg_runtime PRIVATE omg_character)
target_sources(omg_runtime PRIVATE game/settlement/xiangzhou_site.cpp
  game/xiangzhou/profile.cpp game/xiangzhou/presentation.cpp)
if(BUILD_TESTING)
  add_executable(omg_xiangzhou_tests tests/xiangzhou_quests.cpp)
  target_link_libraries(omg_xiangzhou_tests PRIVATE omg_options)
  add_test(NAME xiangzhou.quests COMMAND omg_xiangzhou_tests)
  add_executable(omg_xiangzhou_character_tests tests/xiangzhou_character.cpp)
  add_executable(omg_gltf_character_tests tests/gltf_character.cpp)
  target_link_libraries(omg_gltf_character_tests PRIVATE omg_gltf_character)
  add_test(NAME gltf_character COMMAND omg_gltf_character_tests "${PROJECT_SOURCE_DIR}/assets/character/human.glb")
  target_link_libraries(omg_xiangzhou_character_tests PRIVATE omg_character)
  target_compile_definitions(omg_xiangzhou_character_tests PRIVATE OMG_TEST_CHARACTER_GLB="${PROJECT_SOURCE_DIR}/assets/character/human.glb")
  add_test(NAME xiangzhou.character COMMAND omg_xiangzhou_character_tests)
  add_executable(omg_xiangzhou_vehicles_tests tests/xiangzhou_vehicles.cpp)
  target_link_libraries(omg_xiangzhou_vehicles_tests PRIVATE omg_options)
  add_test(NAME xiangzhou.vehicles COMMAND omg_xiangzhou_vehicles_tests)
endif()
if(BUILD_TESTING)
  add_executable(omg_xiangzhou_site_tests tests/xiangzhou_site.cpp
    game/settlement/xiangzhou_site.cpp game/settlement/walkable_plan.cpp)
  target_link_libraries(omg_xiangzhou_site_tests PRIVATE omg_settlement)
  add_test(NAME xiangzhou.survey_anchor COMMAND omg_xiangzhou_site_tests)
endif()
if(BUILD_TESTING)
  add_executable(omg_xiangzhou_profile_tests tests/xiangzhou_profile.cpp
    game/xiangzhou/profile.cpp)
  target_link_libraries(omg_xiangzhou_profile_tests PRIVATE omg_character)
  add_test(NAME xiangzhou.profile COMMAND omg_xiangzhou_profile_tests)
endif()
if(BUILD_TESTING AND OMG_GRAPHICS_TESTS)
  add_test(NAME runtime.xiangzhou COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tests/xiangzhou_graphics.py" $<TARGET_FILE:omg_runtime>
    "${CMAKE_BINARY_DIR}/xiangzhou-captures")
  set_tests_properties(runtime.xiangzhou PROPERTIES TIMEOUT 900 LABELS gpu RUN_SERIAL ON
    ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
endif()
