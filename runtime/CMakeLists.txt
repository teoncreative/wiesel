cmake_minimum_required(VERSION 3.25)
project(runtime)

if (IOS)
    include(ios.cmake)
    return()
endif ()

# The same program twice, see main.cc: games are shipped with wiesel-player,
# wiesel-runtime tests and exports them.
add_executable(wiesel-player src/main.cc)
add_executable(wiesel-runtime src/main.cc)
target_compile_definitions(wiesel-runtime PRIVATE WIESEL_DEV_TOOLS)
# It exports the other one, which has to fit the scripts of the engine.
add_dependencies(wiesel-runtime wiesel-player)

foreach (program wiesel-player wiesel-runtime)
    target_link_libraries(${program} PRIVATE wiesel)
    # No console window on Windows
    set_target_properties(${program} PROPERTIES WIN32_EXECUTABLE ON)
endforeach ()

wiesel_stage_runtime(wiesel-runtime wiesel-runtime
        $<TARGET_FILE_DIR:wiesel-runtime> LINK)
