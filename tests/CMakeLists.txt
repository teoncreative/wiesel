cmake_minimum_required(VERSION 3.20)

# Physics regression tests. Headless by construction: they drive PhysicsWorld
# directly, so nothing here needs a window, a renderer or a scripting runtime.
file(GLOB_RECURSE TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc")

add_executable(wiesel-tests ${TEST_SOURCES})

# Engine headers arrive transitively; wiesel exports them PUBLIC.
target_include_directories(wiesel-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# These parts of the editor are plain logic with no ImGui in them, so they are
# compiled in directly rather than linked against the editor executable.
target_sources(wiesel-tests PRIVATE
        ${CMAKE_SOURCE_DIR}/editor/src/w_anim_controller_edit.cc
        ${CMAKE_SOURCE_DIR}/editor/src/w_snapshot_history.cc
        ${CMAKE_SOURCE_DIR}/editor/src/w_undo.cc
        ${CMAKE_SOURCE_DIR}/editor/src/w_matchmaking_export.cc)
target_include_directories(wiesel-tests PRIVATE ${CMAKE_SOURCE_DIR}/editor/include)

target_link_libraries(wiesel-tests PRIVATE wiesel)

# test_shaders.cc compiles the engine shaders straight from the source tree.
target_compile_definitions(wiesel-tests PRIVATE
        WIESEL_SHADER_DIR="${CMAKE_SOURCE_DIR}/wiesel/assets/shaders"
        WIESEL_ZMUSTR_DIR="${CMAKE_SOURCE_DIR}/vendor/zmustr")

set_target_properties(wiesel-tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")

add_test(NAME physics COMMAND wiesel-tests)
