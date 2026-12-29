cmake_minimum_required(VERSION 3.25)
project(editor)

set(SOURCES_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(INCLUDE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include)

file(GLOB_RECURSE SOURCES "${SOURCES_DIRECTORY}/*.cc")
file(GLOB_RECURSE HEADERS "${INCLUDE_DIRECTORY}/*.h")

# Standalone editor executable
set(TEXTEDIT_DIR ${VENDOR_DIR}/ImGuiColorTextEdit)
set(IMNODES_DIR ${VENDOR_DIR}/imnodes)
if (WIN32)
    set(EDITOR_RC ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc)
endif ()
add_executable(wiesel-editor ${SOURCES} ${HEADERS}
        ${TEXTEDIT_DIR}/TextEditor.cpp
        ${IMNODES_DIR}/imnodes.cpp
        ${EDITOR_RC})

# The matchmaking server the editor exports. A bundle carries its own copy.
target_compile_definitions(wiesel-editor PRIVATE
        WIESEL_ZMUSTR_DIR="${CMAKE_SOURCE_DIR}/vendor/zmustr")
target_include_directories(wiesel-editor PRIVATE ${INCLUDE_DIRECTORY} ${TEXTEDIT_DIR} ${IMNODES_DIR})
target_link_libraries(wiesel-editor PRIVATE wiesel)
wiesel_stage_runtime(wiesel-editor wiesel-editor
        $<TARGET_FILE_DIR:wiesel-editor> LINK)
if (MSVC)
    target_compile_options(wiesel-editor PRIVATE /bigobj)
endif ()