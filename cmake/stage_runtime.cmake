# Puts everything a program with the engine needs from this computer into OUT,
# so that the folder runs on another one: Mono with its class library and the
# shared libraries that do not come with the system.
#
#   cmake -DEXECUTABLE=FILE -DOUT=DIR -DMONO_LIB=DIR -DMONO_ETC=DIR
#         -DMONO_BIN=DIR -DEXPORT_TOOL=ScriptProtector.cs
#         [-DLIBRARY_DIR=DIR] [-DDUMPBIN=FILE] [-DLINK=ON]
#         -P stage_runtime.cmake
#
# LINK makes symbolic links instead of copies, for a build that stays here.
cmake_minimum_required(VERSION 3.24)

function(stage source destination)
    if (NOT EXISTS ${source})
        return()
    endif ()
    cmake_path(GET destination PARENT_PATH folder)
    file(MAKE_DIRECTORY ${folder})
    if (LINK)
        file(CREATE_LINK ${source} ${destination} SYMBOLIC)
    else ()
        file(REAL_PATH ${source} source)
        file(COPY_FILE ${source} ${destination} ONLY_IF_DIFFERENT)
    endif ()
endfunction()

if (NOT EXISTS ${MONO_LIB}/mono/4.5/mscorlib.dll)
    message(FATAL_ERROR "There is no Mono class library in ${MONO_LIB}")
endif ()
file(GLOB assemblies RELATIVE ${MONO_LIB}
        ${MONO_LIB}/mono/4.5/*.dll
        ${MONO_LIB}/mono/4.5/Facades/*.dll)
# The compiler, which only the .NET SDK runs
list(FILTER assemblies EXCLUDE REGEX "/Microsoft\\.(CodeAnalysis|Build)")
foreach (file IN LISTS assemblies)
    stage(${MONO_LIB}/${file} ${OUT}/mono/lib/${file})
endforeach ()
foreach (file mono/config mono/4.5/machine.config mono/4.5/settings.map)
    stage(${MONO_ETC}/${file} ${OUT}/mono/etc/${file})
endforeach ()
# What parts of the class library call, here for Linux and macOS and below for
# Windows
foreach (name libmono-native libMonoPosixHelper libmono-btls-shared)
    foreach (file ${name}.so ${name}.dylib)
        stage(${MONO_LIB}/${file} ${OUT}/mono/lib/${file})
    endforeach ()
endforeach ()
foreach (file MonoPosixHelper.dll libmono-btls-shared.dll)
    stage(${MONO_BIN}/${file} ${OUT}/${file})
endforeach ()

# To protect the scripts of exported games. No game gets these.
stage(${EXPORT_TOOL} ${OUT}/export/ScriptProtector.cs)
file(GLOB cecil ${MONO_LIB}/mono/gac/Mono.Cecil/0.11.*/Mono.Cecil.dll)
if (cecil)
    list(GET cecil 0 cecil)
    stage(${cecil} ${OUT}/export/Mono.Cecil.dll)
endif ()
stage(${MONO_BIN}/mono-sgen ${OUT}/export/mono)
foreach (file mono.exe mono-2.0-sgen.dll)
    stage(${MONO_BIN}/${file} ${OUT}/export/${file})
endforeach ()

# On macOS a program names its libraries by where they were on this computer.
if (APPLE)
    return()
endif ()
if (DUMPBIN)
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND ${DUMPBIN})
endif ()
file(GET_RUNTIME_DEPENDENCIES
        RESOLVED_DEPENDENCIES_VAR libraries
        EXECUTABLES ${EXECUTABLE}
        DIRECTORIES ${LIBRARY_DIR}
        PRE_INCLUDE_REGEXES "^lib(ssl|crypto|mono)" "^(msvcp|vcruntime|concrt)"
        PRE_EXCLUDE_REGEXES ".*")
foreach (library IN LISTS libraries)
    cmake_path(GET library FILENAME name)
    # Already there when the program found it next to itself
    if (NOT library STREQUAL "${OUT}/${name}")
        stage(${library} ${OUT}/${name})
    endif ()
endforeach ()
