# The app for iPhones and iPads: wiesel-player with the game in WIESEL_GAME, a
# folder made by wiesel-runtime --export. Mono compiles nothing on a phone, so
# the scripts and the class library are turned into machine code here and
# become part of the program.
set(WIESEL_GAME "" CACHE PATH "The exported game to make an app of")
set(WIESEL_APP_NAME "Game" CACHE STRING "Name under the icon")
set(WIESEL_APP_ID "com.example.game" CACHE STRING "Bundle identifier")
set(WIESEL_APP_VERSION "1.0" CACHE STRING "Version players see")
set(WIESEL_APP_BUILD "1" CACHE STRING "Has to rise with every upload")
option(WIESEL_APP_TEST
        "For testers: its files show up in the Files app, with the log" OFF)
set(WIESEL_APP_ICON "" CACHE FILEPATH
        "PNG of 1024x1024, without transparency or round corners")
if(NOT WIESEL_GAME)
    message(STATUS "No WIESEL_GAME, only the engine is built")
    return()
endif()

set(MONO_COMPILER
        ${WIESEL_IOS_DEPS}/mono/compiler/bin/aarch64-apple-darwin-mono-sgen)
set(CLASS_LIBRARY ${WIESEL_IOS_DEPS}/mono/class)
set(CODE_DIR ${CMAKE_CURRENT_BINARY_DIR}/code)

# What scripts reach of the class library. An assembly that is missing here
# ends the game when a script needs it.
set(ASSEMBLIES mscorlib System System.Core System.Xml System.Numerics
        Mono.Security netstandard)
list(TRANSFORM ASSEMBLIES APPEND .dll)
list(TRANSFORM ASSEMBLIES PREPEND ${CLASS_LIBRARY}/ OUTPUT_VARIABLE CLASS_FILES)
set(SCRIPT_FILES ${WIESEL_GAME}/Core.dll ${WIESEL_GAME}/App.dll)

# All in one folder, where the compiler looks for what an assembly refers to
foreach(file ${CLASS_FILES} ${SCRIPT_FILES})
    cmake_path(GET file FILENAME name)
    set(copy ${CODE_DIR}/${name})
    add_custom_command(OUTPUT ${copy}
            COMMAND ${CMAKE_COMMAND} -E copy ${file} ${copy}
            DEPENDS ${file} VERBATIM)
    list(APPEND COPIES ${copy})
endforeach()

set(registered "")
foreach(copy ${COPIES})
    cmake_path(GET copy FILENAME name)
    cmake_path(GET copy STEM LAST_ONLY stem)
    string(MAKE_C_IDENTIFIER "${stem}" symbol)
    add_custom_command(OUTPUT ${copy}.s
            COMMAND ${CMAKE_COMMAND} -E env MONO_PATH=${CODE_DIR}
            ${MONO_COMPILER}
            --aot=full,static,asmonly,nodebug,outfile=${copy}.s ${copy}
            DEPENDS ${COPIES} ${MONO_COMPILER}
            COMMENT "Compiling ${name} ahead"
            VERBATIM)
    list(APPEND CODE ${copy}.s)
    string(APPEND registered "extern void* mono_aot_module_${symbol}_info;\n")
    string(APPEND calls "  mono_aot_register_module(mono_aot_module_${symbol}_info);\n")
endforeach()
set_source_files_properties(${CODE} PROPERTIES LANGUAGE ASM)
file(CONFIGURE OUTPUT ${CODE_DIR}/machine_code.c CONTENT
        "// Written by runtime/ios.cmake\n#include <mono/jit/jit.h>\n${registered}\nvoid WieselRegisterMachineCode(void) {\n${calls}}\n"
        @ONLY)

# What Xcode writes into the Info.plist. Without it an archive counts as one
# for the Mac.
function(ask result)
    execute_process(COMMAND ${ARGN} OUTPUT_VARIABLE output
            OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    set(${result} "${output}" PARENT_SCOPE)
endfunction()
ask(SDK_VERSION xcrun --sdk iphoneos --show-sdk-version)
ask(SDK_BUILD xcrun --sdk iphoneos --show-sdk-build-version)
ask(MAC_BUILD sw_vers -buildVersion)
ask(xcode xcodebuild -version)
string(REGEX MATCH "Xcode ([0-9]+)\\.([0-9]+)(\\.([0-9]+))?" match "${xcode}")
# 27.1 is written 2710
set(XCODE_VERSION "${CMAKE_MATCH_1}${CMAKE_MATCH_2}0")
if (CMAKE_MATCH_4)
    set(XCODE_VERSION "${CMAKE_MATCH_1}${CMAKE_MATCH_2}${CMAKE_MATCH_4}")
endif ()
string(REGEX MATCH "Build version ([^\n]+)" match "${xcode}")
set(XCODE_BUILD ${CMAKE_MATCH_1})

file(GLOB GAME_FILES ${WIESEL_GAME}/*.wpak ${WIESEL_GAME}/gameinfo.wgame)
# The export before may have had more archives
file(GLOB old_archives ${CMAKE_CURRENT_BINARY_DIR}/${WIESEL_APP_NAME}.app/*.wpak)
foreach(file ${old_archives})
    cmake_path(GET file FILENAME name)
    if(NOT EXISTS ${WIESEL_GAME}/${name})
        file(REMOVE ${file})
    endif()
endforeach()
add_executable(wiesel-app src/main.cc ${CODE} ${CODE_DIR}/machine_code.c
        PrivacyInfo.xcprivacy ${GAME_FILES} ${COPIES})
target_link_libraries(wiesel-app PRIVATE wiesel)
target_link_options(wiesel-app PRIVATE -Wl,-dead_strip)
set(TEST_KEYS "")
if(WIESEL_APP_TEST)
    target_compile_definitions(wiesel-app PRIVATE WIESEL_TEST_APP)
    string(CONCAT TEST_KEYS "<key>UIFileSharingEnabled</key><true/>"
            "<key>LSSupportsOpeningDocumentsInPlace</key><true/>")
endif()
set_source_files_properties(PrivacyInfo.xcprivacy ${GAME_FILES}
        ${CODE_DIR}/Core.dll ${CODE_DIR}/App.dll
        PROPERTIES MACOSX_PACKAGE_LOCATION .)
foreach(name ${ASSEMBLIES})
    set_source_files_properties(${CODE_DIR}/${name} PROPERTIES
            MACOSX_PACKAGE_LOCATION mono/lib/mono/4.5)
endforeach()
set_target_properties(wiesel-app PROPERTIES
        OUTPUT_NAME ${WIESEL_APP_NAME}
        MACOSX_BUNDLE ON
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in)

if(WIESEL_APP_ICON)
    set(catalog ${CMAKE_CURRENT_BINARY_DIR}/Assets.xcassets)
    set(icon ${catalog}/AppIcon.appiconset)
    file(WRITE ${icon}/Contents.json [[{
  "images": [{"filename": "icon.png", "idiom": "universal",
              "platform": "ios", "size": "1024x1024"}],
  "info": {"author": "xcode", "version": 1}
}]])
    add_custom_command(OUTPUT ${icon}/icon.png
            COMMAND ${CMAKE_COMMAND} -E copy ${WIESEL_APP_ICON} ${icon}/icon.png
            DEPENDS ${WIESEL_APP_ICON} VERBATIM)
    target_sources(wiesel-app PRIVATE ${icon}/icon.png)
    add_custom_command(TARGET wiesel-app POST_BUILD
            COMMAND xcrun actool --compile $<TARGET_BUNDLE_DIR:wiesel-app>
            --platform iphoneos --target-device iphone --target-device ipad
            --minimum-deployment-target ${CMAKE_OSX_DEPLOYMENT_TARGET}
            --app-icon AppIcon --output-format human-readable-text
            --output-partial-info-plist ${CMAKE_CURRENT_BINARY_DIR}/icon.plist
            ${catalog}
            VERBATIM)
endif()

# What Xcode calls an archive, unsigned. Its symbols make crash reports
# readable.
set(ARCHIVE ${CMAKE_BINARY_DIR}/App.xcarchive)
string(TIMESTAMP WIESEL_APP_DATE "%Y-%m-%dT%H:%M:%SZ" UTC)
configure_file(Archive.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Archive.plist @ONLY)
add_custom_target(wiesel-archive
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${ARCHIVE}
        COMMAND ${CMAKE_COMMAND} -E make_directory
        ${ARCHIVE}/Products/Applications ${ARCHIVE}/dSYMs
        COMMAND ${CMAKE_COMMAND} -E copy
        ${CMAKE_CURRENT_BINARY_DIR}/Archive.plist ${ARCHIVE}/Info.plist
        COMMAND cp -R $<TARGET_BUNDLE_DIR:wiesel-app>
        ${ARCHIVE}/Products/Applications/
        COMMAND xcrun dsymutil $<TARGET_FILE:wiesel-app>
        -o ${ARCHIVE}/dSYMs/${WIESEL_APP_NAME}.app.dSYM
        COMMAND xcrun strip -S -x
        ${ARCHIVE}/Products/Applications/${WIESEL_APP_NAME}.app/${WIESEL_APP_NAME}
        DEPENDS wiesel-app
        COMMENT "Archiving ${WIESEL_APP_NAME}"
        VERBATIM)
