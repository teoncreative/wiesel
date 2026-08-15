cmake_minimum_required(VERSION 3.20)

# Physics regression tests. Headless by construction: they drive PhysicsWorld
# directly, so nothing here needs a window, a renderer or a scripting runtime.
file(GLOB_RECURSE TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc")

add_executable(wiesel-tests ${TEST_SOURCES})

# Engine headers arrive transitively; wiesel exports them PUBLIC.
target_include_directories(wiesel-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(wiesel-tests PRIVATE wiesel)

set_target_properties(wiesel-tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")

add_test(NAME physics COMMAND wiesel-tests)
