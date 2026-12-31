cmake_minimum_required(VERSION 3.26)
project(monolib)

#set(COMPILE_DLL_RUNTIME ON)
message("CMAKE_BUILD_TYPE: ${CMAKE_BUILD_TYPE}")

if(WIN32)
    # Use the MONO_ROOT environment variable to locate Mono
    if(DEFINED ENV{MONO_ROOT})
        file(TO_CMAKE_PATH "$ENV{MONO_ROOT}" MONO_ROOT)
    else()
        message(FATAL_ERROR "Environment variable MONO_ROOT is not set. Please set it to the path of your Mono installation.")
    endif()

    message("Mono Root: ${MONO_ROOT}")
    set(MONO_INCLUDE_DIRS ${MONO_ROOT}/include/mono-2.0)
    set(MONO_LIBRARY_DIRS ${MONO_ROOT}/lib)
    set(MONO_LIBRARIES ${MONO_ROOT}/lib/libmono-static-sgen.lib)
    set(MONO_LIB_DIR ${MONO_ROOT}/lib)
    set(MONO_ETC_DIR ${MONO_ROOT}/etc)
    set(MONO_BIN_DIR ${MONO_ROOT}/bin)
elseif(IOS)
    # Without a JIT: all scripts and the class library are compiled ahead and
    # linked into the program, see runtime/ios.cmake.
    set(MONO_ROOT ${WIESEL_IOS_DEPS}/mono/runtime)
    set(MONO_INCLUDE_DIRS ${MONO_ROOT}/include/mono-2.0)
    set(MONO_LIBRARIES
            ${MONO_ROOT}/lib/libmonosgen-2.0.a
            ${MONO_ROOT}/lib/libmono-icall-table.a
            # The class library looks these functions up by name
            -Wl,-force_load,${MONO_ROOT}/lib/libmono-native.a
            "-framework Foundation" "-framework Security" "-framework GSS"
            z iconv objc)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(MONO REQUIRED mono-2)
    pkg_get_variable(MONO_LIB_DIR mono-2 libdir)
    pkg_get_variable(MONO_ETC_DIR mono-2 sysconfdir)
    pkg_get_variable(MONO_BIN_DIR mono-2 prefix)
    string(APPEND MONO_BIN_DIR /bin)
endif()
# For wiesel_stage_runtime
set(WIESEL_MONO_LIB_DIR ${MONO_LIB_DIR} CACHE INTERNAL "")
set(WIESEL_MONO_ETC_DIR ${MONO_ETC_DIR} CACHE INTERNAL "")
set(WIESEL_MONO_BIN_DIR ${MONO_BIN_DIR} CACHE INTERNAL "")

message("Include dirs: ${MONO_INCLUDE_DIRS}")
message("Lib dirs: ${MONO_LIBRARY_DIRS}")
message("Libs: ${MONO_LIBRARIES}")

# Standalone C# compiler helper (no Mono runtime dependency)
add_library(mono-compiler STATIC src/mono_compiler.cc)
target_include_directories(mono-compiler PUBLIC include)
target_compile_features(mono-compiler PUBLIC cxx_std_17)

add_library(monolib STATIC src/mono_wrappers.cc)
target_link_libraries(monolib PUBLIC mono-compiler)

message("MONO_LDFLAGS: ${MONO_LDFLAGS}")
message("MONO_INCLUDE_DIRS: ${MONO_INCLUDE_DIRS}")

target_include_directories(monolib PUBLIC ${MONO_INCLUDE_DIRS} include)
target_link_directories(monolib PUBLIC ${MONO_LIBRARY_DIRS})
target_link_libraries(monolib PUBLIC ${MONO_LIBRARIES} ${MONO_LDFLAGS})

if(WIN32)
    target_link_libraries(monolib PUBLIC winmm Ws2_32 Version bcrypt)
endif()
