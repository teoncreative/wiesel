cmake_minimum_required(VERSION 3.24)
project(wiesel-codegen)

set(CODEGEN_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/src/parser.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/src/generator.cc
)
if (IOS)
    # Runs while building, so it is a program for the Mac
    set(CODEGEN ${CMAKE_CURRENT_BINARY_DIR}/wiesel-codegen)
    add_custom_command(
            OUTPUT ${CODEGEN}
            COMMAND xcrun -sdk macosx clang++ -std=c++23 -O1 -Isrc
            ${CODEGEN_SOURCES} -o ${CODEGEN}
            DEPENDS ${CODEGEN_SOURCES}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Building wiesel-codegen for this computer"
            VERBATIM)
else ()
    set(CODEGEN wiesel-codegen)
    add_executable(wiesel-codegen ${CODEGEN_SOURCES})
    target_include_directories(wiesel-codegen PRIVATE src)
endif ()

# --- Code generation custom command ---
# Headers to reflect (add more as needed)
set(WIESEL_REFLECT_HEADERS
        ${PARENT_DIR}/wiesel/include/scene/w_components.h
        ${PARENT_DIR}/wiesel/include/rendering/w_sprite.h
        ${PARENT_DIR}/wiesel/include/rendering/w_camera.h
        ${PARENT_DIR}/wiesel/include/scene/w_lights.h
        ${PARENT_DIR}/wiesel/include/scene/w_fog.h
        ${PARENT_DIR}/wiesel/include/particles/w_particle_component.h
        ${PARENT_DIR}/wiesel/include/particles/w_line_renderer.h
)

set(WIESEL_GENERATED_DIR ${PARENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${WIESEL_GENERATED_DIR})

add_custom_command(
        OUTPUT ${WIESEL_GENERATED_DIR}/w_reflect_all.generated.h
        COMMAND ${CODEGEN}
        -o ${WIESEL_GENERATED_DIR}
        -r ${PARENT_DIR}/wiesel/include
        ${WIESEL_REFLECT_HEADERS}
        DEPENDS ${CODEGEN} ${WIESEL_REFLECT_HEADERS}
        COMMENT "Running wiesel-codegen on reflected headers"
        VERBATIM
)

add_custom_target(wiesel-reflect
        DEPENDS ${WIESEL_GENERATED_DIR}/w_reflect_all.generated.h
)

# Export the generated dir so the engine can use it
set(WIESEL_GENERATED_DIR ${WIESEL_GENERATED_DIR} PARENT_SCOPE)
