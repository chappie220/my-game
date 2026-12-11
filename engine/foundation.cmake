find_package(Threads REQUIRED)
find_package(glm CONFIG REQUIRED)
add_library(omg_foundation
    engine/logging/log.cpp
    engine/threading/task_system.cpp
    engine/scene/scene.cpp
)
target_link_libraries(omg_foundation PUBLIC omg_options glm::glm Threads::Threads)
target_include_directories(omg_foundation PUBLIC "${PROJECT_SOURCE_DIR}")

add_executable(omg_core_bench tools/core_bench.cpp)
target_link_libraries(omg_core_bench PRIVATE omg_foundation)

add_executable(omg_memory_bench tools/memory_bench.cpp)
target_link_libraries(omg_memory_bench PRIVATE omg_foundation)

if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    add_executable(omg_foundation_tests tests/foundation_tests.cpp tests/tests_runtime.cpp tests/tests_input.cpp tests/tests_scene.cpp tests/tests_systems.cpp)
    target_link_libraries(omg_foundation_tests PRIVATE omg_foundation GTest::gtest_main)
    add_test(NAME foundation COMMAND omg_foundation_tests)
    set_tests_properties(foundation PROPERTIES TIMEOUT 30)
endif()
