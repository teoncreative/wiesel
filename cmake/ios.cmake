# Toolchain for iPhones and iPads, on a Mac with Xcode:
#   cmake -S . -B build/ios -G Ninja --toolchain cmake/ios.cmake
#         -DWIESEL_IOS_DEPS=DIR -DWIESEL_GAME=EXPORTED_GAME
# DIR comes from tools/ios/build_deps.sh.
set(CMAKE_SYSTEM_NAME iOS)
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "")
# std::format needs 16.3, and 17 runs on every iPhone since 2018
set(CMAKE_OSX_DEPLOYMENT_TARGET 17.0 CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "")
endif()
set(CMAKE_MACOSX_BUNDLE OFF)

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES WIESEL_IOS_DEPS)
set(WIESEL_IOS_DEPS "" CACHE PATH "MoltenVK, OpenSSL and Mono for iOS")
set(Vulkan_INCLUDE_DIR ${WIESEL_IOS_DEPS}/MoltenVK/include CACHE PATH "")
set(Vulkan_LIBRARY ${WIESEL_IOS_DEPS}/MoltenVK/lib/libMoltenVK.a
        CACHE FILEPATH "")
set(OPENSSL_INCLUDE_DIR ${WIESEL_IOS_DEPS}/openssl/include CACHE PATH "")
set(OPENSSL_CRYPTO_LIBRARY ${WIESEL_IOS_DEPS}/openssl/lib/libcrypto.a
        CACHE FILEPATH "")
set(OPENSSL_SSL_LIBRARY ${WIESEL_IOS_DEPS}/openssl/lib/libssl.a
        CACHE FILEPATH "")

# Nothing that is installed for the Mac itself
set(CMAKE_FIND_ROOT_PATH ${WIESEL_IOS_DEPS})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(ENV{PKG_CONFIG_LIBDIR} "")
