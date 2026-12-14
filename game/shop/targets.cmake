add_library(omg_shop_core STATIC
  game/shop/scene.cpp game/shop/validation.cpp game/shop/cafe.cpp game/shop/store.cpp)
target_link_libraries(omg_shop_core PUBLIC omg_hillside_core)
target_compile_options(omg_shop_core PRIVATE -ffp-contract=off -fno-fast-math $<$<CONFIG:Debug>:-O2>)
target_link_libraries(omg_runtime PRIVATE omg_shop_core)
target_sources(omg_runtime PRIVATE game/runtime/shop_cafe_models.cpp game/runtime/shop_store_models.cpp)
if(BUILD_TESTING)
  add_executable(omg_shop_tests tests/shop_scene.cpp)
  target_link_libraries(omg_shop_tests PRIVATE omg_shop_core omg_highrise_play)
  foreach(first IN ITEMS 0 16 32 48)
    add_test(NAME shop.scene_${first}
      COMMAND omg_shop_tests "${PROJECT_SOURCE_DIR}/assets" ${first} 16)
    set_tests_properties(shop.scene_${first} PROPERTIES TIMEOUT 600)
  endforeach()
  if(OMG_GRAPHICS_TESTS)
    add_test(NAME runtime.shop COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/tests/shop_graphics.py" $<TARGET_FILE:omg_runtime>
      "${CMAKE_BINARY_DIR}/shop-captures")
    set_tests_properties(runtime.shop PROPERTIES TIMEOUT 240 LABELS gpu RUN_SERIAL ON
      ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:;WAYLAND_SOCKET=unset:;XAUTHORITY=unset:;SDL_VIDEO_DRIVER=set:dummy")
  endif()
endif()
