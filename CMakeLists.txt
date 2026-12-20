cmake_minimum_required(VERSION 3.25)
project(OhMyGame VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
option(OMG_GRAPHICS_TESTS "Run headless GPU and virtual SDL integration tests" OFF)
set(OMG_SANITIZER "" CACHE STRING "address or thread")
add_library(omg_options INTERFACE)
target_include_directories(omg_options INTERFACE "${PROJECT_SOURCE_DIR}")
set(OMG_RHI "Vulkan" CACHE STRING "Graphics backend (Vulkan or DX12)")
set_property(CACHE OMG_RHI PROPERTY STRINGS Vulkan DX12)
if(OMG_RHI STREQUAL "DX12")
  if(NOT WIN32)
    message(FATAL_ERROR "DX12 requires a Windows target")
  endif()
  target_compile_definitions(omg_options INTERFACE OMG_DX12)
elseif(NOT OMG_RHI STREQUAL "Vulkan")
  message(FATAL_ERROR "Unknown OMG_RHI: ${OMG_RHI}")
endif()
if(WIN32)
  target_compile_definitions(omg_options INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
if(MSVC)
  target_compile_options(omg_options INTERFACE /utf-8 /bigobj /Zc:__cplusplus /fp:precise)
else()
  target_compile_options(omg_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wformat=2)
  set(omg_no_contract -ffp-contract=off)
  set(omg_precise ${omg_no_contract} -fno-fast-math)
  set(omg_optimize -O3)
  set(omg_debug_opt $<$<CONFIG:Debug>:-O2>)
endif()
if(OMG_SANITIZER STREQUAL "address")
  set(sanitizer_flags -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
elseif(OMG_SANITIZER STREQUAL "thread")
  set(sanitizer_flags -fsanitize=thread -fno-omit-frame-pointer)
elseif(OMG_SANITIZER)
  message(FATAL_ERROR "Unknown OMG_SANITIZER: ${OMG_SANITIZER}")
endif()
target_compile_options(omg_options INTERFACE ${sanitizer_flags})
target_link_options(omg_options INTERFACE ${sanitizer_flags})
find_package(SDL3 3.2 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
if(OMG_RHI STREQUAL "Vulkan")
  find_package(Vulkan 1.3 REQUIRED COMPONENTS glslc)
  set(omg_glslc "$<TARGET_FILE:Vulkan::glslc>")
else()
  find_program(omg_glslc glslc REQUIRED)
  find_program(SPIRV_CROSS spirv-cross REQUIRED)
  find_program(DXC dxc REQUIRED)
endif()
find_program(SPIRV_VAL spirv-val REQUIRED)
if(BUILD_TESTING)
  find_package(GTest CONFIG REQUIRED)
  include(GoogleTest)
endif()
include(engine/foundation.cmake)
add_library(omg_physics engine/physics/sphere_island.cpp engine/physics/dynamic_tree.cpp
    engine/physics/vehicle_occupant.cpp engine/physics/vehicle_cabin.cpp engine/physics/vehicle_righting.cpp
    engine/physics/vehicle_medium.cpp engine/physics/vehicle_spec.cpp engine/physics/vehicle_tire.cpp engine/physics/vehicle_controller.cpp
    engine/physics/character_controller.cpp engine/physics/character_snapshot.cpp
    engine/physics/character_locomotion.cpp engine/physics/character_climb.cpp
    engine/physics/character_coupling.cpp engine/physics/character_door.cpp engine/physics/character_obstacles.cpp
    engine/physics/rigid_geometry.cpp engine/physics/rigid_collision.cpp
    engine/physics/snapshot_exchange.cpp engine/physics/rigid_islands.cpp engine/physics/physics_space.cpp
    engine/physics/rigid_world.cpp engine/physics/rigid_solver.cpp
    engine/physics/static_chunk.cpp engine/physics/static_stream.cpp engine/physics/terrain_cook.cpp
    engine/physics/continuous.cpp engine/physics/stream_contacts.cpp engine/physics/world_toi.cpp)
target_link_libraries(omg_physics PUBLIC omg_options glm::glm PRIVATE omg_planet)
target_compile_options(omg_physics PRIVATE ${omg_precise})
if(MSVC)
  target_compile_options(omg_physics PRIVATE $<$<CONFIG:Release>:/Ob3>)
endif()
add_executable(omg_vehicle_bench tools/vehicle_bench.cpp)
target_link_libraries(omg_vehicle_bench PRIVATE omg_physics)
add_executable(omg_character_bench tools/character_bench.cpp)
target_link_libraries(omg_character_bench PRIVATE omg_physics)
add_executable(omg_physics_bench tools/physics_bench.cpp)
target_link_libraries(omg_physics_bench PRIVATE omg_physics)
add_executable(omg_island_bench tools/island_bench.cpp)
target_link_libraries(omg_island_bench PRIVATE omg_physics)
add_executable(omg_rigid_bench tools/rigid_bench.cpp)
target_link_libraries(omg_rigid_bench PRIVATE omg_physics)
add_executable(omg_streaming_bench tools/streaming_bench.cpp)
target_link_libraries(omg_streaming_bench PRIVATE omg_physics)
if(BUILD_TESTING)
  add_executable(omg_island_tests tests/physics_islands.cpp tests/physics_snapshot.cpp
      tests/physics_space.cpp tests/physics_wide.cpp)
  target_link_libraries(omg_island_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_island_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_vehicle_allocation_tests tests/vehicle_allocations.cpp)
  target_link_libraries(omg_vehicle_allocation_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_allocation_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_vehicle_coupling_tests tests/vehicle_coupling.cpp tests/vehicle_cabin.cpp tests/vehicle_righting.cpp)
  target_link_libraries(omg_vehicle_coupling_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_coupling_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_vehicle_medium_tests tests/vehicle_medium.cpp tests/vehicle_heavy.cpp)
  target_link_libraries(omg_vehicle_medium_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_medium_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_vehicle_tests tests/vehicle_kernel.cpp)
  target_link_libraries(omg_vehicle_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_character_tests tests/character_kernel.cpp)
  target_link_libraries(omg_character_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_character_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_locomotion_tests tests/character_locomotion.cpp tests/character_climb.cpp tests/character_water.cpp)
  target_link_libraries(omg_locomotion_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_locomotion_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_streaming_tests tests/physics_streaming.cpp tests/physics_chunk.cpp
      tests/physics_pages.cpp tests/physics_continuous.cpp)
  target_link_libraries(omg_streaming_tests PRIVATE omg_physics omg_planet GTest::gtest_main)
  gtest_discover_tests(omg_streaming_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_rigid_tests tests/physics_rigid.cpp tests/physics_bvh.cpp tests/physics_geometry.cpp)
  target_link_libraries(omg_rigid_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_rigid_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_physics_tests tests/physics.cpp)
  target_link_libraries(omg_physics_tests PRIVATE omg_physics GTest::gtest_main)
  gtest_discover_tests(omg_physics_tests DISCOVERY_MODE PRE_TEST)
endif()
set(OMG_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
find_program(SPIRV_DIS spirv-dis REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(OMG_PCF_RADIUS 1 CACHE STRING "Shadow sampling radius (0 or 1)")
if(NOT OMG_PCF_RADIUS MATCHES "^[01]$")
  message(FATAL_ERROR "OMG_PCF_RADIUS must be 0 or 1")
endif()
set(shader_sources debug/triangle.vert debug/triangle.frag material/mesh.vert
    material/mesh.frag material/home.frag postprocess/overlay.vert postprocess/overlay.frag
    shadow/shadow.vert shadow/coverage.frag shadow/shadow_cutout.frag postprocess/tone.vert postprocess/tone.frag
    postprocess/walk_tone.frag)
set(shader_dependencies ${shader_sources} material/planet_ground.glsl material/city.glsl material/interior.glsl material/facade.glsl material/weather_surface.glsl
    common/skinning.glsl material/wind.glsl postprocess/puddle.glsl postprocess/windshield.glsl common/scene.glsl common/draw.glsl common/coverage.glsl
    common/cutout.glsl common/film.glsl common/walk_coverage.glsl lighting/brdf.glsl lighting/atmosphere.glsl
    lighting/clouds.glsl lighting/celestial.glsl shadow/filter.glsl)
list(TRANSFORM shader_dependencies PREPEND "shaders/")
set(shader_outputs "${OMG_SHADER_DIR}/manifest.json" "${OMG_SHADER_DIR}/transition.frag.spv"
    "${OMG_SHADER_DIR}/home_transition.frag.spv" "${OMG_SHADER_DIR}/mesh_cutout.frag.spv"
    "${OMG_SHADER_DIR}/shadow_cutout.vert.spv" "${OMG_SHADER_DIR}/mesh_skin.vert.spv"
    "${OMG_SHADER_DIR}/shadow_skin.vert.spv" "${OMG_SHADER_DIR}/shadow_cutout_skin.vert.spv")
foreach(shader IN LISTS shader_sources)
  get_filename_component(name "${shader}" NAME)
  list(APPEND shader_outputs "${OMG_SHADER_DIR}/${name}.spv")
endforeach()
add_custom_command(OUTPUT ${shader_outputs}
  COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/shader_build.py"
          "${OMG_SHADER_DIR}" "${omg_glslc}" "${SPIRV_VAL}" "${SPIRV_DIS}"
          "${OMG_PCF_RADIUS}" ${shader_sources}
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/shaders"
  DEPENDS ${shader_dependencies} tools/shader_build.py "${omg_glslc}" "${SPIRV_VAL}" "${SPIRV_DIS}"
  VERBATIM)
if(OMG_RHI STREQUAL "DX12")
  set(dxil_outputs ${shader_outputs})
  list(FILTER dxil_outputs INCLUDE REGEX "[.]spv$")
  list(TRANSFORM dxil_outputs REPLACE "[.]spv$" ".dxil")
  list(APPEND dxil_outputs "${OMG_SHADER_DIR}/strand.frag.dxil")
  add_custom_command(OUTPUT ${dxil_outputs}
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/dx12_shaders.py"
            "${OMG_SHADER_DIR}" "${SPIRV_CROSS}" "${DXC}"
    DEPENDS ${shader_outputs} tools/dx12_shaders.py "${SPIRV_CROSS}" "${DXC}"
    VERBATIM)
  list(APPEND shader_outputs ${dxil_outputs})
endif()
add_custom_target(omg_shaders DEPENDS ${shader_outputs})
set(OMG_SHADOW_SIZE 1024 CACHE STRING "Directional D32 map dimension")
if(NOT OMG_SHADOW_SIZE MATCHES "^(512|1024|2048|4096)$")
  message(FATAL_ERROR "Expected a shadow dimension of 512, 1024, 2048 or 4096")
endif()
add_subdirectory(engine/rhi)
target_compile_definitions(omg_rhi PRIVATE OMG_SHADOW_SIZE=${OMG_SHADOW_SIZE}
    $<$<CONFIG:Debug,RelWithDebInfo>:OMG_SHADER_RELOAD>)
add_dependencies(omg_rhi omg_shaders)
add_library(omg_platform engine/platform/window.cpp)
target_link_libraries(omg_platform PUBLIC omg_options SDL3::SDL3 omg_foundation)
add_library(omg_diffusion engine/diffusion/dit.cpp)
target_link_libraries(omg_diffusion PUBLIC omg_options)
target_compile_options(omg_diffusion PRIVATE ${omg_optimize} ${omg_precise})
set(OMG_DIFFUSION_ASSETS "${PROJECT_SOURCE_DIR}/assets")
add_library(omg_flow_train STATIC EXCLUDE_FROM_ALL tools/flow_train.cpp)
target_link_libraries(omg_flow_train PUBLIC omg_diffusion glm::glm)
target_compile_definitions(omg_flow_train PRIVATE OMG_DIFFUSION_ASSETS="${OMG_DIFFUSION_ASSETS}")
target_compile_options(omg_flow_train PUBLIC ${omg_optimize} ${omg_precise})
foreach(domain IN ITEMS terrain nature)
  add_executable(omg_${domain}_train EXCLUDE_FROM_ALL tools/${domain}_train.cpp)
  target_link_libraries(omg_${domain}_train PRIVATE omg_flow_train)
endforeach()
set_source_files_properties(engine/terrain/diffusion_terrain.cpp engine/environment/diffusion_nature.cpp
    PROPERTIES COMPILE_DEFINITIONS "OMG_DIFFUSION_ASSETS=\"${OMG_DIFFUSION_ASSETS}\"")
add_library(omg_planet engine/terrain/diffusion_terrain.cpp engine/planet/topology.cpp engine/planet/lod.cpp
    engine/planet/macro_field.cpp engine/planet/macro_model.cpp engine/terrain/surface.cpp
    engine/terrain/collision.cpp engine/streaming/tiles.cpp engine/persistence/planet_state.cpp)
target_link_libraries(omg_planet PUBLIC omg_foundation omg_diffusion)
target_compile_options(omg_planet PRIVATE ${omg_precise})
add_library(omg_environment_core engine/environment/diffusion_nature.cpp engine/environment/world.cpp engine/environment/weather.cpp
    engine/environment/weather_state.cpp engine/environment/weather_evolution.cpp
    engine/environment/hydrology.cpp engine/environment/indoor.cpp engine/environment/ecology.cpp
    engine/environment/journal.cpp engine/environment/report.cpp)
target_link_libraries(omg_environment_core PUBLIC omg_planet)
target_compile_options(omg_environment_core PRIVATE ${omg_no_contract})
add_executable(omg_environment tools/environment_run.cpp)
target_link_libraries(omg_environment PRIVATE omg_environment_core)
add_executable(omg_environment_bench tools/environment_bench.cpp)
target_link_libraries(omg_environment_bench PRIVATE omg_environment_core)
add_library(omg_settlement engine/settlement/site.cpp engine/settlement/roads.cpp
    engine/settlement/pavement.cpp engine/settlement/neighborhoods.cpp engine/settlement/lots.cpp engine/settlement/buildings.cpp engine/settlement/frontage.cpp
    engine/settlement/utilities.cpp engine/settlement/edits.cpp engine/settlement/stream.cpp
    engine/settlement/contact.cpp engine/settlement/interior.cpp engine/settlement/home_state.cpp engine/settlement/region.cpp engine/settlement/corridors.cpp
    engine/settlement/fields.cpp engine/settlement/global.cpp engine/settlement/generation_queue.cpp engine/settlement/survey.cpp engine/settlement/policy.cpp engine/settlement/land.cpp engine/settlement/zoning.cpp engine/settlement/population.cpp
    engine/settlement/access.cpp engine/settlement/highway.cpp engine/settlement/traversal.cpp engine/settlement/scenarios.cpp
    engine/settlement/continental_highway.cpp engine/settlement/continental_routes.cpp
    engine/settlement/continental_profile.cpp
    engine/settlement/agronomy.cpp engine/settlement/irrigation.cpp engine/settlement/industry.cpp
    engine/settlement/regional_stream.cpp engine/settlement/replay.cpp
    engine/settlement/metro/plan.cpp engine/settlement/metro/survey.cpp
    engine/settlement/metro/growth.cpp engine/settlement/metro/districts.cpp
    engine/settlement/metro/network.cpp engine/settlement/metro/land_use.cpp
    engine/settlement/metro/detail.cpp engine/settlement/metro/analysis.cpp
    engine/settlement/metro/stream.cpp engine/settlement/metro/transition.cpp
    engine/settlement/metro/courtyard.cpp engine/settlement/metro/farming.cpp
    engine/settlement/metro/woodland.cpp)
target_link_libraries(omg_settlement PUBLIC omg_environment_core)
target_compile_options(omg_settlement PRIVATE ${omg_no_contract})
if(BUILD_TESTING)
  add_executable(omg_continental_tests tests/continental_highways.cpp)
  target_link_libraries(omg_continental_tests PRIVATE omg_settlement GTest::gtest_main)
  gtest_discover_tests(omg_continental_tests DISCOVERY_MODE PRE_TEST)
endif()
add_library(omg_home engine/settlement/furnishing.cpp engine/persistence/home_save.cpp
    engine/physics/interior_motion.cpp game/gameplay/neighborhood.cpp
    game/gameplay/home_tour.cpp game/gameplay/door_controls.cpp
    game/gameplay/ground_map.cpp game/runtime/home_mesh.cpp game/runtime/home_street.cpp
    game/runtime/home_door.cpp game/runtime/home_door_frame.cpp game/runtime/home_plank.cpp
    game/runtime/home_door_glazing.cpp game/runtime/home_details.cpp game/runtime/home_fixtures.cpp
    game/runtime/home_scene.cpp game/runtime/home_hud.cpp game/runtime/home_garden.cpp game/runtime/home_view.cpp
    game/runtime/weather_audio.cpp game/runtime/door_audio.cpp game/runtime/door_recording.cpp)
find_package(ZLIB REQUIRED)
find_package(json-c CONFIG REQUIRED)
target_link_libraries(omg_home PUBLIC omg_settlement PRIVATE omg_platform json-c::json-c ZLIB::ZLIB)
set_property(SOURCE game/runtime/home_view.cpp APPEND PROPERTY
    COMPILE_DEFINITIONS OMG_SHADOW_SIZE=${OMG_SHADOW_SIZE})
find_package(Freetype QUIET)
find_package(Fontconfig QUIET)
if(Freetype_FOUND AND Fontconfig_FOUND)
  target_link_libraries(omg_home PUBLIC Freetype::Freetype Fontconfig::Fontconfig)
  target_compile_definitions(omg_home PUBLIC OMG_HUD_FONTS)
endif()
target_compile_options(omg_home PRIVATE ${omg_no_contract})
add_executable(omg_civilization tools/civilization.cpp tools/world_atlas.cpp tools/civilization_map.cpp tools/civilization_audit.cpp tools/inspector.cpp tools/study.cpp tools/study_maps.cpp)
target_link_libraries(omg_civilization PRIVATE omg_settlement)
add_executable(omg_metropolitan tools/metropolitan.cpp tools/metropolitan_export.cpp tools/metropolitan_route.cpp)
target_link_libraries(omg_metropolitan PRIVATE omg_settlement)
add_executable(omg_planet_macro_bench tools/planet_macro_bench.cpp)
target_link_libraries(omg_planet_macro_bench PRIVATE omg_settlement)
target_compile_options(omg_planet_macro_bench PRIVATE ${omg_precise})
add_executable(omg_settlement_bench tools/settlement_bench.cpp)
target_link_libraries(omg_settlement_bench PRIVATE omg_settlement)
add_executable(omg_settlement_audit tools/settlement_audit.cpp)
target_link_libraries(omg_settlement_audit PRIVATE omg_settlement)
add_library(omg_nature game/runtime/foliage.cpp game/runtime/ground_cover.cpp game/runtime/nature_meshes.cpp game/runtime/nature_textures.cpp game/runtime/surface_maps.cpp)
target_link_libraries(omg_nature PUBLIC omg_environment_core glm::glm PRIVATE PNG::PNG)
target_compile_definitions(omg_nature PRIVATE OMG_POLYHAVEN_DIR="${PROJECT_SOURCE_DIR}/assets/textures/polyhaven")
target_compile_options(omg_nature PRIVATE ${omg_precise})
set_source_files_properties(game/runtime/nature_textures.cpp game/runtime/surface_maps.cpp game/runtime/verge.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:${omg_optimize}>")
add_library(omg_survey_render STATIC game/runtime/metro_geometry.cpp game/runtime/metro_surface.cpp game/runtime/metro_camera.cpp game/runtime/metro_view.cpp
    game/runtime/metro_display.cpp game/runtime/metro_streetscape.cpp game/runtime/metro_yards.cpp game/runtime/metro_world.cpp
    game/runtime/metro_groves.cpp
    game/runtime/crossing.cpp game/runtime/cultivation.cpp game/runtime/settlement_landscape.cpp
    game/runtime/settlement_pages.cpp game/runtime/settlement_view.cpp)
target_link_libraries(omg_survey_render PUBLIC omg_home omg_nature omg_platform)
add_executable(omg_runtime game/runtime/civilization_overlay.cpp game/runtime/civilization_session.cpp game/runtime/environment_view.cpp game/runtime/planet_session.cpp game/runtime/main.cpp game/runtime/runtime.cpp game/runtime/window_check.cpp)
target_link_libraries(omg_runtime PRIVATE omg_survey_render omg_rhi glm::glm)
set_property(SOURCE game/runtime/runtime.cpp APPEND PROPERTY COMPILE_DEFINITIONS OMG_RHI_NAME="${OMG_RHI}")
include(game/hillside/targets.cmake)
include(game/highrise/targets.cmake)
include(game/shop/targets.cmake)
target_link_libraries(omg_highrise_core PUBLIC omg_shop_core)
include(game/settlement/walkable_targets.cmake)
add_library(omg_planet_physics game/runtime/planet_physics.cpp game/runtime/planet_collision.cpp
    game/runtime/planet_water.cpp)
target_link_libraries(omg_planet_physics PUBLIC omg_physics omg_planet)
if(BUILD_TESTING)
  add_executable(omg_planet_character_tests tests/planet_character.cpp tests/planet_cover.cpp tests/planet_climb.cpp
      tests/planet_water.cpp game/runtime/planet_surface.cpp game/runtime/planet_cargo.cpp
      game/xiangzhou/presentation.cpp game/settlement/xiangzhou_site.cpp game/settlement/walkable_plan.cpp)
  target_compile_definitions(omg_planet_character_tests PRIVATE OMG_TEST_CHARACTER_GLB="${PROJECT_SOURCE_DIR}/assets/character/human.glb")
  target_link_libraries(omg_planet_character_tests PRIVATE omg_planet_physics omg_character_presentation
      omg_home omg_world_save GTest::gtest_main)
  gtest_discover_tests(omg_planet_character_tests DISCOVERY_MODE PRE_TEST)
endif()
add_library(omg_vehicle_presentation game/vehicles/vehicle_camera.cpp game/vehicles/vehicle_materials.cpp
    game/vehicles/vehicle_asset.cpp game/vehicles/vehicle_presentation.cpp game/vehicles/seated_driver.cpp)
target_link_libraries(omg_vehicle_presentation PUBLIC omg_physics omg_character PRIVATE omg_nature json-c::json-c)
target_compile_definitions(omg_vehicle_presentation PRIVATE OMG_VEHICLE_DIR="${PROJECT_SOURCE_DIR}/assets/vehicles")
target_compile_options(omg_vehicle_presentation PRIVATE ${omg_precise})
target_link_libraries(omg_vehicle_bench PRIVATE omg_vehicle_presentation)
if(BUILD_TESTING)
  add_executable(omg_vehicle_presentation_tests tests/vehicle_camera.cpp tests/vehicle_presentation.cpp)
  target_link_libraries(omg_vehicle_presentation_tests PRIVATE omg_vehicle_presentation GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_presentation_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_vehicle_render_allocations tests/vehicle_render_allocations.cpp)
  target_link_libraries(omg_vehicle_render_allocations PRIVATE omg_vehicle_presentation GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_render_allocations DISCOVERY_MODE PRE_TEST)
  add_test(NAME VehiclePresentation.ReproducibleGlbAndChecksums
           COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tools/bake_vehicle_assets.py" --verify)
endif()
add_library(omg_character_presentation game/character/camera.cpp game/character/animation.cpp)
target_link_libraries(omg_character_presentation PUBLIC omg_character omg_physics)
target_link_libraries(omg_character_bench PRIVATE omg_character_presentation)
target_sources(omg_runtime PRIVATE game/runtime/planet_surface.cpp game/runtime/planet_cargo.cpp)
add_library(omg_highway_pages game/runtime/highway_stream.cpp game/runtime/highway_grading.cpp
  game/runtime/highway_geometry.cpp game/runtime/highway_sites.cpp)
target_link_libraries(omg_highway_pages PUBLIC omg_planet_physics omg_settlement omg_nature)
target_compile_options(omg_highway_pages PRIVATE ${omg_precise})
target_link_libraries(omg_runtime PRIVATE omg_planet_physics omg_character_presentation omg_highway_pages)
if(BUILD_TESTING)
  add_executable(omg_vehicle_highway_tests tests/vehicle_highway.cpp)
  target_link_libraries(omg_vehicle_highway_tests PRIVATE omg_highway_pages GTest::gtest_main)
  gtest_discover_tests(omg_vehicle_highway_tests DISCOVERY_MODE PRE_TEST)
  target_link_libraries(omg_planet_city_tests PRIVATE omg_highway_pages)
  target_sources(omg_planet_city_tests PRIVATE tests/planet_highway_cover.cpp
      tests/planet_highway_geometry.cpp tests/planet_highway_grading.cpp tests/planet_highway_runtime.cpp)
endif()
if(BUILD_TESTING)
  add_executable(omg_presentation_tests tests/character_clip.cpp tests/character_graph.cpp tests/character_skinning.cpp tests/character_camera.cpp tests/character_sweep.cpp
      tests/character_animation.cpp tests/character_presentation.cpp game/xiangzhou/presentation.cpp
      game/settlement/xiangzhou_site.cpp game/settlement/walkable_plan.cpp)
  target_compile_definitions(omg_presentation_tests PRIVATE OMG_TEST_CHARACTER_GLB="${PROJECT_SOURCE_DIR}/assets/character/human.glb")
  target_link_libraries(omg_presentation_tests PRIVATE omg_character_presentation omg_home GTest::gtest_main)
  gtest_discover_tests(omg_presentation_tests DISCOVERY_MODE PRE_TEST)
endif()
option(OMG_TRACY "Enable CPU frame tracing with a system Tracy client" OFF)
if(OMG_TRACY)
  find_package(Tracy CONFIG REQUIRED)
  target_link_libraries(omg_runtime PRIVATE Tracy::TracyClient)
  target_compile_definitions(omg_runtime PRIVATE OMG_TRACY TRACY_ENABLE)
endif()
if(BUILD_TESTING)
  add_test(NAME metropolitan.export COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/metropolitan.py" $<TARGET_FILE:omg_metropolitan>)
  add_test(NAME metropolitan.catalog COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tests/metro_catalog.py" $<TARGET_FILE:omg_metropolitan>)
  add_test(NAME civilization.macro_recipe COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tests/planet_recipe_cli.py" $<TARGET_FILE:omg_civilization>)
  add_test(NAME civilization.atlas COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/world_atlas.py" $<TARGET_FILE:omg_civilization>)
  add_test(NAME civilization.export COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/civilization.py" $<TARGET_FILE:omg_civilization>)
  add_test(NAME civilization.inspect COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/inspector.py" $<TARGET_FILE:omg_civilization>)
  add_test(NAME civilization.study COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/study_maps.py" $<TARGET_FILE:omg_civilization>)
  add_executable(omg_settlement_tests tests/settlement.cpp tests/city_roads.cpp tests/city_utilities.cpp tests/city_lots.cpp tests/city_morphology.cpp
      tests/metro_network.cpp tests/metro_planning.cpp tests/metro_stream.cpp tests/metro_access.cpp
      tests/metro_camera.cpp game/runtime/metro_camera.cpp tests/planet_flight.cpp
      tests/metro_surface.cpp game/runtime/metro_surface.cpp
      tests/metro_yards.cpp game/runtime/metro_yards.cpp game/runtime/metro_groves.cpp
      tests/metro_edits.cpp game/runtime/metro_geometry.cpp game/runtime/metro_streetscape.cpp
      tests/region.cpp tests/multi_region.cpp tests/survey.cpp tests/fields.cpp tests/corridors.cpp tests/global.cpp tests/studies.cpp tests/policy.cpp tests/land.cpp tests/zoning.cpp tests/population.cpp tests/access.cpp tests/highway.cpp tests/irrigation.cpp tests/agronomy.cpp tests/industry.cpp tests/envelope.cpp tests/replay.cpp tests/regional_stream.cpp tools/inspector.cpp)
  target_link_libraries(omg_settlement_tests PRIVATE omg_settlement GTest::gtest_main)
  gtest_discover_tests(omg_settlement_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_home_tests tests/interior.cpp tests/interior_motion.cpp
      tests/home_state.cpp tests/home_hud.cpp tests/furnishing.cpp tests/home_garden.cpp tests/home_details.cpp tests/home_street.cpp
      tests/door_audio.cpp tests/home_doors.cpp tests/home_glazing.cpp tests/home_controls.cpp)
  target_link_libraries(omg_home_tests PRIVATE omg_home GTest::gtest_main omg_platform)
  add_executable(omg_coupling_tests tests/character_coupling.cpp tests/character_platform.cpp)
  target_link_libraries(omg_coupling_tests PRIVATE omg_physics omg_home GTest::gtest_main omg_platform)
  gtest_discover_tests(omg_coupling_tests DISCOVERY_MODE PRE_TEST)
  if(EXISTS "${PROJECT_SOURCE_DIR}/assets/audio/weather/manifest.json")
    target_compile_definitions(omg_home_tests PRIVATE OMG_TEST_WEATHER_DIR="${PROJECT_SOURCE_DIR}/assets/audio/weather")
  endif()
  gtest_discover_tests(omg_home_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_weather_dynamics_tests tests/weather_dynamics.cpp)
  target_link_libraries(omg_weather_dynamics_tests PRIVATE omg_environment_core GTest::gtest_main)
  add_test(NAME env.weather_dynamics COMMAND omg_weather_dynamics_tests)
  add_executable(omg_weather_fx_tests tests/weather_fx.cpp game/runtime/weather_fx.cpp)
  target_link_libraries(omg_weather_fx_tests PRIVATE omg_environment_core omg_settlement GTest::gtest_main)
  add_test(NAME env.weather_fx COMMAND omg_weather_fx_tests)
  add_executable(omg_atmosphere_tests tests/atmosphere.cpp)
  target_link_libraries(omg_atmosphere_tests PRIVATE omg_environment_core GTest::gtest_main)
  add_test(NAME env.atmosphere COMMAND omg_atmosphere_tests)
  add_executable(omg_environment_tests tests/weather.cpp tests/hydrology.cpp tests/indoor.cpp tests/environment.cpp)
  target_link_libraries(omg_environment_tests PRIVATE omg_environment_core GTest::gtest_main)
  gtest_discover_tests(omg_environment_tests DISCOVERY_MODE PRE_TEST)
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_test(NAME environment.year COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/environment_year.py" $<TARGET_FILE:omg_environment>)
  endif()
  foreach(domain IN ITEMS terrain nature)
    set(test_target omg_diffusion_${domain}_tests)
    add_executable(${test_target} tests/diffusion_${domain}.cpp tests/diffusion_model.cpp)
    target_link_libraries(${test_target} PRIVATE omg_environment_core GTest::gtest_main)
    target_compile_definitions(${test_target} PRIVATE OMG_DOMAIN="${domain}"
        OMG_DIFFUSION_ASSETS="${OMG_DIFFUSION_ASSETS}")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT OMG_SANITIZER)
      target_link_options(${test_target} PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc)
      target_compile_definitions(${test_target} PRIVATE OMG_WRAP_MALLOC)
    endif()
    add_test(NAME diffusion.${domain} COMMAND ${test_target})
  endforeach()
  target_link_libraries(omg_diffusion_nature_tests PRIVATE omg_nature)
  add_executable(omg_planet_nature_tests tests/planet_nature.cpp)
  target_link_libraries(omg_planet_nature_tests PRIVATE omg_nature GTest::gtest_main)
  target_compile_definitions(omg_planet_nature_tests PRIVATE OMG_POLYHAVEN_DIR="${PROJECT_SOURCE_DIR}/assets/textures/polyhaven")
  gtest_discover_tests(omg_planet_nature_tests DISCOVERY_MODE PRE_TEST)
  add_test(NAME PlanetNature.RockScan COMMAND "${Python3_EXECUTABLE}"
           "${PROJECT_SOURCE_DIR}/tools/bake_rock.py" --verify)
  add_test(NAME PlanetNature.OfflineHashes COMMAND "${Python3_EXECUTABLE}"
           "${PROJECT_SOURCE_DIR}/tools/fetch_polyhaven_assets.py" --verify)
  add_executable(omg_planet_macro_model_tests tests/planet_macro_model.cpp)
  target_link_libraries(omg_planet_macro_model_tests PRIVATE omg_planet)
  add_executable(omg_planet_macro_field_tests tests/planet_macro_field.cpp)
  target_link_libraries(omg_planet_macro_field_tests PRIVATE omg_planet)
  target_compile_options(omg_planet_macro_field_tests PRIVATE ${omg_precise})
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT OMG_SANITIZER)
    target_link_options(omg_planet_macro_field_tests PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc)
    target_compile_definitions(omg_planet_macro_field_tests PRIVATE OMG_WRAP_MALLOC)
  endif()
  add_test(NAME planet.macro_field COMMAND omg_planet_macro_field_tests)
  add_test(NAME planet.macro_golden COMMAND omg_planet_macro_model_tests "${PROJECT_SOURCE_DIR}/assets/planet")
  add_executable(omg_planet_tests tests/planet_lod.cpp tests/planet_stream.cpp tests/planet_terrain.cpp tests/planet_state.cpp)
  target_link_libraries(omg_planet_tests PRIVATE omg_planet GTest::gtest_main)
  gtest_discover_tests(omg_planet_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_graph_tests tests/test_render_graph.cpp tests/visibility.cpp tests/mesh_ranges.cpp)
  target_link_libraries(omg_graph_tests PRIVATE omg_options glm::glm GTest::gtest_main)
  gtest_discover_tests(omg_graph_tests DISCOVERY_MODE PRE_TEST)
  add_executable(omg_texture_tests tests/texture_pbr_pipeline.cpp)
  target_link_libraries(omg_texture_tests PRIVATE omg_options glm::glm GTest::gtest_main)
  add_test(NAME texture.contract COMMAND omg_texture_tests --gtest_filter=TextureContract.*)
  if(OMG_GRAPHICS_TESTS)
    target_compile_definitions(omg_texture_tests PRIVATE OMG_GRAPHICS_TESTS)
    target_link_libraries(omg_texture_tests PRIVATE omg_platform omg_rhi)
    add_test(NAME runtime.texture_pbr COMMAND omg_texture_tests --gtest_filter=TexturePipeline.*)
    set_tests_properties(runtime.texture_pbr PROPERTIES TIMEOUT 120 LABELS gpu RUN_SERIAL ON)
    add_test(NAME runtime.interiors COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/home_graphics.py"
        $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/interior-captures")
    set_tests_properties(runtime.interiors PROPERTIES TIMEOUT 420 LABELS gpu RUN_SERIAL ON)
    add_test(NAME runtime.metropolitan COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/metro_graphics.py"
        $<TARGET_FILE:omg_runtime> $<TARGET_FILE:omg_metropolitan> "${CMAKE_BINARY_DIR}/metropolitan-captures")
    set_tests_properties(runtime.metropolitan PROPERTIES TIMEOUT 900 LABELS gpu RUN_SERIAL ON)
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
      # Unoptimized, low-priority surveys can take two minutes per camera.
      # Preserve the per-process watchdog in metro_graphics.py.
      set_tests_properties(runtime.metropolitan PROPERTIES TIMEOUT 2100)
    endif()
    add_test(NAME runtime.civilization COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/planet_civilization.py" $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/civilization-captures")
    set_tests_properties(runtime.civilization PROPERTIES TIMEOUT 360 LABELS gpu RUN_SERIAL ON)
    add_test(NAME runtime.settlement COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/settlement_graphics.py" $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/settlement-captures")
    set_tests_properties(runtime.settlement PROPERTIES TIMEOUT 310 LABELS gpu RUN_SERIAL ON)
    add_executable(omg_mesh_tests tests/mesh_residency.cpp)
    target_link_libraries(omg_mesh_tests PRIVATE omg_platform omg_rhi glm::glm GTest::gtest_main)
    add_test(NAME runtime.mesh_residency COMMAND omg_mesh_tests)
    set_tests_properties(runtime.mesh_residency PROPERTIES TIMEOUT 60 LABELS gpu RUN_SERIAL ON)
    add_executable(omg_platform_tests tests/platform.cpp)
    target_link_libraries(omg_platform_tests PRIVATE omg_platform GTest::gtest_main)
    add_test(NAME runtime.input COMMAND omg_platform_tests)
    set_tests_properties(runtime.input PROPERTIES TIMEOUT 15 LABELS gpu RUN_SERIAL ON)
    add_test(NAME runtime.graphics COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/graphics.py" $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/captures" "${OMG_RHI}")
    set_tests_properties(runtime.graphics PROPERTIES TIMEOUT 100 LABELS gpu RUN_SERIAL ON)
    add_test(NAME runtime.environment COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/environment_graphics.py" $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/environment-captures")
    set_tests_properties(runtime.environment PROPERTIES TIMEOUT 240 LABELS gpu RUN_SERIAL ON)
    add_test(NAME runtime.planet COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/planet_graphics.py" $<TARGET_FILE:omg_runtime> "${CMAKE_BINARY_DIR}/planet-captures")
    set_tests_properties(runtime.planet PROPERTIES TIMEOUT 240 LABELS gpu RUN_SERIAL ON)
    # Keep the suite isolated even if a new CLI case forgets --headless.
    set_tests_properties(runtime.interiors runtime.metropolitan runtime.civilization runtime.settlement runtime.mesh_residency runtime.texture_pbr runtime.input
        runtime.graphics runtime.environment runtime.planet PROPERTIES ENVIRONMENT_MODIFICATION
        "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
  endif()
endif()

add_library(omg_industry
    engine/energy/generation.cpp engine/energy/grid.cpp engine/energy/distribution.cpp
    engine/economy/contracts.cpp engine/economy/market.cpp engine/economy/trade.cpp
    engine/industry/supply_chain.cpp engine/employment/maintenance.cpp
    engine/geology/geology.cpp engine/geology/strata.cpp engine/geology/deposits.cpp engine/geology/groundwater.cpp
    engine/underground/occupancy.cpp engine/underground/volume.cpp engine/underground/cave.cpp engine/underground/mine.cpp
    engine/underground/laboratory.cpp engine/architecture/research.cpp
    engine/economy/piecework.cpp engine/employment/tasks.cpp
    engine/architecture/campus.cpp engine/industry/equipment.cpp
    engine/industry/robot.cpp engine/industry/line.cpp
    engine/architecture/archetypes.cpp engine/industry/civilization.cpp engine/employment/waterfront.cpp engine/world/fidelity.cpp
    engine/transport/aviation.cpp engine/transport/maritime.cpp
    engine/transport/intercity.cpp engine/world/rail_stream.cpp engine/world/harbor.cpp
    engine/transport/network.cpp engine/transport/timetable.cpp engine/transport/passenger.cpp engine/transport/metro.cpp engine/transport/railway.cpp
    engine/transport/bus.cpp engine/architecture/workshop.cpp)
target_link_libraries(omg_industry PUBLIC omg_settlement omg_hillside_core)
target_compile_options(omg_industry PRIVATE ${omg_no_contract})
target_link_libraries(omg_world_save PUBLIC omg_industry)
add_library(omg_commute game/industrial/civic.cpp game/industrial/civic_replay.cpp game/industrial/voyage.cpp game/industrial/voyage_replay.cpp
    game/industrial/intercity.cpp game/industrial/rail_replay.cpp game/industrial/transit.cpp game/industrial/transit_replay.cpp
    game/industrial/energy.cpp game/industrial/field.cpp game/industrial/commute.cpp game/industrial/replay.cpp)
target_link_libraries(omg_commute PUBLIC omg_world_save)
target_sources(omg_runtime PRIVATE
    game/industrial/quayside.cpp game/industrial/institutions.cpp game/industrial/streetscape.cpp
    game/industrial/civic_view.cpp game/industrial/civic_models.cpp game/industrial/foundry.cpp game/industrial/civic_atlas.cpp
    game/industrial/airport.cpp game/industrial/airliner.cpp game/industrial/seaport.cpp game/industrial/global_view.cpp
    game/industrial/bullet.cpp game/industrial/corridor.cpp game/industrial/harbor.cpp
    game/industrial/transit_map.cpp game/industrial/district.cpp game/industrial/metro.cpp game/industrial/railway.cpp
    game/industrial/power_station.cpp game/industrial/stockyard.cpp game/industrial/fabrication.cpp game/industrial/underground.cpp game/industrial/research.cpp
    game/industrial/equipment.cpp game/industrial/campus.cpp
    game/industrial/surfaces.cpp game/industrial/coach.cpp game/industrial/hall.cpp
    game/industrial/view.cpp game/industrial/rooms.cpp
    game/industrial/machines.cpp game/industrial/hud.cpp)
target_link_libraries(omg_runtime PRIVATE omg_commute)
if(BUILD_TESTING)
  add_executable(omg_industrial_tests tests/industrial.cpp)
  target_link_libraries(omg_industrial_tests PRIVATE omg_commute)
  foreach(case IN ITEMS industrial.site transport.bus_roundtrip industry.robot_cycle
      economy.piecework employment.rework industrial.outages industrial.resume)
    add_test(NAME ${case} COMMAND omg_industrial_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.industrial_commute COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/industrial_commute.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/industrial-captures")
    set_tests_properties(runtime.industrial_commute PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_campus_tests tests/campus.cpp)
  target_link_libraries(omg_campus_tests PRIVATE omg_commute)
  foreach(case IN ITEMS architecture.campus_generation architecture.invariants_128seeds
      architecture.weathering_styles industry.equipment_library employment.multi_occupation)
    add_test(NAME ${case} COMMAND omg_campus_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m2_campus_walk COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/campus_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/campus-captures")
    set_tests_properties(runtime.m2_campus_walk PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_underground_tests tests/underground.cpp)
  target_link_libraries(omg_underground_tests PRIVATE omg_commute)
  foreach(case IN ITEMS geology.deposits_128seeds underground.occupancy_conflicts
      underground.caves_and_dc_seams underground.mine_and_lab_careers)
    add_test(NAME ${case} COMMAND omg_underground_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m3_underground_walk COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/underground_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/underground-captures")
    set_tests_properties(runtime.m3_underground_walk PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_energy_tests tests/energy.cpp)
  target_link_libraries(omg_energy_tests PRIVATE omg_commute)
  foreach(case IN ITEMS energy.grid_and_plants industry.supply_chain_conservation employment.multi_career_m4)
    add_test(NAME ${case} COMMAND omg_energy_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m4_energy_supply_loop COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/energy_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/energy-captures")
    set_tests_properties(runtime.m4_energy_supply_loop PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_transit_tests tests/transit.cpp)
  target_link_libraries(omg_transit_tests PRIVATE omg_commute)
  foreach(case IN ITEMS transport.city_network_m5 transport.metro_and_transfers transport.freight_rail_and_drivers)
    add_test(NAME ${case} COMMAND omg_transit_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m5_multimodal_transit COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/transit_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/transit-captures")
    set_tests_properties(runtime.m5_multimodal_transit PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(omg_hsr_tests tests/hsr.cpp)
  target_link_libraries(omg_hsr_tests PRIVATE omg_commute)
  foreach(case IN ITEMS transport.intercity_hsr_corridor transport.hsr_riding_prefetch_save employment.hsr_driver_piecework)
    add_test(NAME ${case} COMMAND omg_hsr_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m6_intercity_hsr COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/hsr_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/hsr-captures")
    set_tests_properties(runtime.m6_intercity_hsr PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()
if(BUILD_TESTING)
  add_executable(omg_aviation_tests tests/aviation.cpp)
  target_link_libraries(omg_aviation_tests PRIVATE omg_commute)
  foreach(case IN ITEMS transport.aviation_and_flight transport.maritime_port_ferry employment.pilot_piecework)
    add_test(NAME ${case} COMMAND omg_aviation_tests ${case})
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m7_aviation_maritime COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/aviation_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/aviation-captures")
    set_tests_properties(runtime.m7_aviation_maritime PROPERTIES TIMEOUT 480 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING)
  foreach(domain IN ITEMS archetypes civilization careers)
    add_executable(omg_${domain}_tests tests/${domain}.cpp)
    target_link_libraries(omg_${domain}_tests PRIVATE omg_commute)
  endforeach()
  add_test(NAME architecture.archetypes_100_12cats COMMAND omg_archetypes_tests)
  add_test(NAME civilization.sectors_16_multicity_trade COMMAND omg_civilization_tests)
  add_test(NAME employment.all_15_piecework_matrix COMMAND omg_careers_tests)
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.m8_full_civilization COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/civilization_walk.py" $<TARGET_FILE:omg_runtime>
        "${CMAKE_BINARY_DIR}/m8-captures")
    set_tests_properties(runtime.m8_full_civilization PROPERTIES TIMEOUT 720 LABELS gpu RUN_SERIAL ON
        ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy;SDL_AUDIO_DRIVER=set:dummy")
  endif()
endif()

if(BUILD_TESTING AND OMG_GRAPHICS_TESTS)
  add_test(NAME runtime.planet_macro COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tests/planet_macro_graphics.py" $<TARGET_FILE:omg_runtime>
    "${CMAKE_BINARY_DIR}/planet-macro-captures")
  set_tests_properties(runtime.planet_macro PROPERTIES TIMEOUT 900 LABELS gpu RUN_SERIAL ON
    ENVIRONMENT_MODIFICATION "OMG_REQUIRE_COASTAL_ENTER=set:1;DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
endif()
