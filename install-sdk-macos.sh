#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Uso: ./install-sdk-macos.sh [--debug | --release | --both] [--system-deps] [carpeta-base]

Compila el SDK de Lynx Recomposer Engine para macOS con una dylib universal
(arm64 y x86_64). Por defecto genera Debug y usa dist como carpeta base.
Cada configuración se instala en LynxSDK-macOS-debug o LynxSDK-macOS-release.
Requiere CMake 4.0 o superior, Xcode y su toolchain de Metal.
--system-deps usa Assimp y FFmpeg instalados en el Mac para las herramientas.

Opcional: LRE_SLANG_DIR puede apuntar a una distribución de Slang para
macOS que contenga bin/slangc y sus bibliotecas.
EOF
}

mode=
system_deps=OFF
bundled_deps=ON
while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)
            usage
            exit 0
            ;;
        --debug|--release|--both)
            if [[ -n "$mode" ]]; then
                usage >&2
                exit 2
            fi
            mode="$1"
            ;;
        --system-deps)
            system_deps=ON
            bundled_deps=OFF
            ;;
        *)
            break
            ;;
    esac
    shift
done

case "$mode" in
    --release) configurations=(Release) ;;
    --both) configurations=(Debug Release) ;;
    *) configurations=(Debug) ;;
esac

if [[ $# -gt 1 || ( $# -eq 1 && ( -z "${1:-}" || "$1" == -* ) ) ]]; then
    usage >&2
    exit 2
fi

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "Este script requiere macOS." >&2
    exit 1
fi

if ! command -v cmake >/dev/null; then
    echo "Instala CMake 4.0 o superior y añádelo al PATH." >&2
    exit 1
fi

if ! xcrun --sdk macosx -f metal >/dev/null; then
    echo "Xcode debe tener instalado el toolchain de Metal." >&2
    exit 1
fi

repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
install_root="${1:-$repo_dir/dist}"
if [[ "$install_root" != /* ]]; then
    install_root="$PWD/$install_root"
fi

slang_dir="${LRE_SLANG_DIR:-}"
if [[ -n "$slang_dir" ]] && ! "$slang_dir/bin/slangc" -version >/dev/null; then
    echo "LRE_SLANG_DIR debe contener un bin/slangc ejecutable en este Mac." >&2
    exit 1
fi

jobs="$(sysctl -n hw.ncpu)"
for configuration in "${configurations[@]}"; do
    case "$configuration" in
        Debug)  suffix=debug; optimized=OFF ;;
        Release) suffix=release; optimized=ON ;;
    esac
    build_dir="$repo_dir/build/sdk-$suffix"
    install_dir="$install_root/LynxSDK-macOS-$suffix"

    cmake -S "$repo_dir" -B "$build_dir" -G "Unix Makefiles" \
        -DCMAKE_BUILD_TYPE="$configuration" \
        -DLYNX_OPTIMIZED_BUILD_FLAGS="$optimized" \
        -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
        -DCMAKE_TOOLCHAIN_FILE="$repo_dir/toolchains/macos.toolchain.cmake" \
        -DCMAKE_INSTALL_PREFIX="$install_dir" \
        -DLRE_ENGINE_STATIC=OFF \
        -DLRE_BUILD_GAME_PROJECT=OFF \
        -DLRE_BUILD_ENGINE_ASSETS=ON \
        -DLRE_TOOLS_USE_BUNDLED_ASSIMP="$bundled_deps" \
        -DLRE_TOOLS_USE_BUNDLED_FFMPEG="$bundled_deps" \
        -DLRE_TOOLS_REQUIRE_SYSTEM_DEPS="$system_deps"

    cmake --build "$build_dir" --target lre_workspace --parallel "$jobs"
    architectures="$(xcrun lipo -archs "$build_dir/engine/libLynxRecomposer.dylib")"
    if [[ "$architectures" != "arm64 x86_64" && "$architectures" != "x86_64 arm64" ]]; then
        printf 'La biblioteca %s debe contener arm64 y x86_64. Arquitecturas: %s\n' \
            "$configuration" "$architectures" >&2
        exit 1
    fi
    cmake --install "$build_dir"

    printf '\nSDK %s instalado en %s\n' "$configuration" "$install_dir"
done
