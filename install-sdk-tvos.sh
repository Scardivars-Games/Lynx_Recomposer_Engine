#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'HELP'
Uso: ./install-sdk-tvos.sh [--system-deps] [carpeta-de-instalación]

Instala el SDK Release optimizado para Apple TV y simulador.
Por defecto lo instala en dist/LynxSDK-tvos-release.
Requiere CMake 4.0 o superior y Xcode.
--system-deps usa Assimp y FFmpeg instalados en el Mac.

Opcional: LRE_SLANG_DIR puede apuntar a una distribución de Slang para macOS.
HELP
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
    usage
    exit 0
fi

bundled_deps=ON
system_deps=OFF
if [[ "${1:-}" == "--system-deps" ]]; then
    bundled_deps=OFF
    system_deps=ON
    shift
fi

if [[ $# -gt 1 || ( $# -eq 1 && ( -z "$1" || "$1" == -* ) ) ]]; then
    usage >&2
    exit 2
fi

if [[ "$(uname -s)" != "Darwin" ]] || ! command -v cmake >/dev/null; then
    echo "Este script requiere macOS y CMake 4.0 o superior." >&2
    exit 1
fi

if [[ -n "${LRE_SLANG_DIR:-}" ]] && ! "$LRE_SLANG_DIR/bin/slangc" -version >/dev/null; then
    echo "LRE_SLANG_DIR debe contener un bin/slangc ejecutable en este Mac." >&2
    exit 1
fi

repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
install_dir="${1:-$repo_dir/dist/LynxSDK-tvos-release}"
install_dir="${install_dir%/}"
if [[ "$install_dir" != /* ]]; then
    install_dir="$PWD/$install_dir"
fi

if [[ -e "$install_dir" || -L "$install_dir" ]]; then
    printf 'El destino ya existe: %s\n' "$install_dir" >&2
    exit 1
fi

for sdk_name in appletvos appletvsimulator; do
    if ! xcrun --sdk "$sdk_name" --show-sdk-path >/dev/null; then
        printf 'Xcode no encuentra el SDK %s. Instala el soporte de tvOS.\n' "$sdk_name" >&2
        exit 1
    fi
done

build_root="$repo_dir/build/sdk-tvos-release"
jobs="$(sysctl -n hw.ncpu)"
mkdir -p "$(dirname -- "$install_dir")"
stage="$(mktemp -d "$(dirname -- "$install_dir")/.lynxsdk-tvos.XXXXXX")"
trap 'rm -rf -- "$stage"' EXIT

for platform in TV64 SIMULATOR; do
    build_dir="$build_root/$platform"

    cmake -S "$repo_dir" -B "$build_dir" -G "Unix Makefiles" \
        -DCMAKE_TOOLCHAIN_FILE="$repo_dir/toolchains/tvos.toolchain.cmake" \
        -DPLATFORM="$platform" \
        -DCMAKE_BUILD_TYPE=Release \
        -DLRE_ENGINE_STATIC=ON \
        -DLYNX_OPTIMIZED_BUILD_FLAGS=ON \
        -DLRE_BUILD_GAME_PROJECT=OFF \
        -DLRE_BUILD_ENGINE_ASSETS=ON \
        -DLRE_TOOLS_USE_BUNDLED_ASSIMP="$bundled_deps" \
        -DLRE_TOOLS_USE_BUNDLED_FFMPEG="$bundled_deps" \
        -DLRE_TOOLS_REQUIRE_SYSTEM_DEPS="$system_deps"

    cmake --build "$build_dir" --target lre_workspace --parallel "$jobs"
    cmake --install "$build_dir" --prefix "$stage/$platform"
done

device="$stage/TV64"
simulator="$stage/SIMULATOR"
sdk="$stage/sdk"
package_dir="lib/cmake/LynxRecomposerEngine"
build_config="LynxRecomposerEngineBuildConfigTargets"
mkdir -p "$sdk/$package_dir"

xcodebuild -create-xcframework \
    -library "$device/lib/libLynxRecomposer.a" -headers "$device/include" \
    -library "$simulator/lib/libLynxRecomposer.a" -headers "$simulator/include" \
    -output "$sdk/lib/LynxRecomposer.xcframework"

cp -R "$device/bin" "$device/share" "$device/toolchains" "$sdk/"
cp -R "$simulator/share/lynx/engine_assets/tvOS-simulator" "$sdk/share/lynx/engine_assets/"
cp "$device/$package_dir/LynxRecomposerEngineConfig.cmake" "$sdk/$package_dir/"
cp "$device/$package_dir/$build_config.cmake" "$sdk/$package_dir/TV64-$build_config.cmake"
cp "$simulator/$package_dir/$build_config.cmake" "$sdk/$package_dir/SIMULATOR-$build_config.cmake"

mv "$sdk" "$install_dir"
printf '\nSDK instalado en %s\n' "$install_dir"
