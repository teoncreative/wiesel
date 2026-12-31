#!/bin/bash
# build_deps.sh DIR: builds what the engine needs on iOS into DIR, which is
# WIESEL_IOS_DEPS for cmake/ios.cmake. Runs on a Mac with Xcode and, from
# Homebrew, cmake, autoconf, automake, libtool, pkgconf and mono.
set -euo pipefail

MOLTENVK=v1.4.2
OPENSSL=openssl-4.1.1
# 6.12.0.206, what Linux and Windows run as well
MONO=0cbf0e290c31adb476f9de0fa44b1d8829affa40
MONO_SCRIPTS=3504af335ee10792cfaaa86f8483dd7127da405b
IOS=17.0
JOBS=${JOBS:-6}

here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1/src"
out=$(cd "$1" && pwd)
cd "$out/src"

if [[ ! -d $out/MoltenVK ]]; then
  curl -fsSL "https://github.com/KhronosGroup/MoltenVK/releases/download/$MOLTENVK/MoltenVK-ios.tar" | tar -x
  mkdir -p moltenvk/lib
  cp -r MoltenVK/MoltenVK/include moltenvk/
  cp MoltenVK/MoltenVK/static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a moltenvk/lib/
  mv moltenvk "$out/MoltenVK"
fi

if [[ ! -d $out/openssl ]]; then
  [[ -d openssl ]] || git clone -q --depth 1 --branch $OPENSSL https://github.com/openssl/openssl.git
  mkdir -p openssl-build
  (cd openssl-build
    ../openssl/Configure ios64-xcrun no-shared no-tests no-apps no-docs no-dso \
      no-module no-async --prefix="$out/openssl" --libdir=lib -miphoneos-version-min=$IOS
    make -j "$JOBS"
    make install_dev)
fi

if [[ ! -d $out/mono/class ]]; then
  if [[ ! -d godot-mono-builds ]]; then
    git clone -q https://github.com/godotengine/godot-mono-builds.git
    git -C godot-mono-builds checkout -q $MONO_SCRIPTS
    git -C godot-mono-builds apply "$here/godot-mono-builds.patch"
  fi
  if [[ ! -d mono ]]; then
    git clone -q --filter=blob:none --no-checkout https://github.com/mono/mono.git
    git -C mono checkout -q $MONO
    git -C mono submodule -q update --init --recursive --filter=blob:none
    python3 godot-mono-builds/patch_mono.py --mono-sources "$PWD/mono"
    git -C mono apply "$here/mono.patch"
  fi
  tools=$(xcode-select -p)/Toolchains/XcodeDefault.xctoolchain
  common=(--mono-sources "$PWD/mono" --configure-dir "$PWD/mono-build"
    --install-dir "$PWD/mono-install" -j "$JOBS")
  runtime=("${common[@]}" --ios-toolchain "$tools" --osx-toolchain "$tools"
    --ios-version-min $IOS)
  for target in arm64 cross-arm64; do
    python3 godot-mono-builds/ios.py configure --target=$target "${runtime[@]}"
    python3 godot-mono-builds/ios.py make --target=$target "${runtime[@]}"
  done
  # Errors of new versions of clang that the sources are too old for
  export CFLAGS="-O2 -Wno-error=implicit-function-declaration \
-Wno-error=incompatible-function-pointer-types -Wno-error=int-conversion \
-Wno-error=implicit-int"
  python3 godot-mono-builds/bcl.py make --product=ios "${common[@]}"
  mkdir -p "$out/mono/class"
  cp -R mono-install/ios-arm64-release "$out/mono/runtime"
  cp -R mono-install/ios-cross-arm64-release "$out/mono/compiler"
  cp mono-install/ios-bcl/monotouch/{,Facades/}*.dll "$out/mono/class/"
fi
echo "Ready: $out"
