# Lynx Recomposer Engine

Lynx Recomposer Engine (LRE) is a C++23 game engine developed by Owen Daniel Fernández Chacón and published under the name Scardivar's Games. This repository contains the engine, its asset processing tools, and **Lynx Test Project**, the sample game included in the workspace.

The engine uses an entity-component system (ECS) for transforms, cameras, rendering, gameplay scripts, and 2D physics. Game code uses the `lynx_public` headers to work with entities, scenes, input, rendering, and physics.

## Requirements

- Git and CMake 4.0 or later.
- For macOS, iOS, and tvOS, select Xcode as the active developer directory and install the target SDKs and Metal toolchain. Run `xcrun --sdk macosx -f metal` to check that Xcode can locate the shader compiler.
- Fetch the tool dependencies from the repository root with `git submodule update --init --recursive`. These include Assimp, ASTC Encoder, and BC7. CMake uses a system installation of Assimp when available. Set `LRE_TOOLS_USE_BUNDLED_ASSIMP=ON` to build the bundled version.

## Build and run on macOS

Run these commands from the repository root.

```sh
git submodule update --init --recursive
cmake -S . -B build/macos-debug -G "Unix Makefiles" \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/macos.toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build/macos-debug --target lre_workspace --parallel
open "build/macos-debug/project/Lynx Test Project.app"
```

The `lre_workspace` target builds the engine library, the game, and their assets. To build and debug in Xcode, run `./compile-macOS.sh` and open `build-macOS/LynxRecomposerEngineDevelopmentWorkspace.xcodeproj`. Select the `lre_game_project` scheme and choose the run configuration in Xcode. Set `LYNX_OPTIMIZED_BUILD_FLAGS=ON` to enable the engine's additional optimization flags for Release builds.

## Platforms

| Target | Build status |
| --- | --- |
| macOS | Uses Metal and packages the game as `Lynx Test Project.app`. |
| iOS | Uses Metal. Run `./compile-ios.sh` to generate an Xcode project for a device or simulator. |
| tvOS | Uses Metal. Run `./compile-tvOS.sh` to generate an Xcode project for Apple TV or a simulator. |
| Linux | Includes a Vulkan renderer and XCB platform code. Configuration requires Vulkan, pkg-config, and the `xcb`, `xcb-ewmh`, and `xcb-icccm` modules. `compile-linux.sh` configures x86_64 and arm64 targets. The workspace asset pipeline still configures its host tools with the macOS toolchain. |
| Windows | CMake includes a toolchain and platform settings. The engine's source selection still lacks a Windows platform implementation. |

The iOS and tvOS scripts create or reuse a static engine XCFramework at `dist/ios/<configuration>/LynxRecomposer.xcframework` or `dist/tvOS/<configuration>/LynxRecomposer.xcframework`. Each XCFramework includes an arm64 device slice and an arm64/x86_64 simulator slice. Open the generated project at the path printed by the script. In Xcode, select the `lre_game_project` scheme, the intended destination, and the same build configuration you chose in the script. Configure signing to run on a physical device.

## Repository layout

| Path | Contents |
| --- | --- |
| [`engine/`](engine/) | Engine library, internal headers in `include/lynx/`, and the game-facing API in `include/lynx_public/`. |
| [`engine/src/`](engine/src/) | Shared implementation in `Common/`, OS integration in `Platform/`, and graphics backends in `Renderer/`. |
| [`engine/project_data/`](engine/project_data/) | Built-in engine assets and their manifest. |
| [`project/`](project/) | Source, configuration, and assets for Lynx Test Project. Entry points are under `platform/desktop/`, `platform/iOS/`, and `platform/tvOS/`. |
| [`external/lre_modules/`](external/lre_modules/) | Tools for component reflection, asset and scene conversion, shader compilation, and scene editing. |
| [`toolchains/`](toolchains/) | CMake toolchain files for each target. |
| [`roadmap/`](roadmap/) | Development plans and outstanding tasks. |

## Game configuration and asset pipeline

The project configuration defines the app metadata, initial scene ID, window settings, and graphics, physics, and ECS settings. CMake uses those values to generate `game/runtime_options.h`. Game code lives in `project/src/` and `project/include/`. Editable scenes use the `.meta_lynxscene` extension. [Project configuration](project/project.lynxproject) · [Scene files](project/project_data/scenes/)

1. `lre_tools` builds the host tools through CMake's `ExternalProject` and places the executables in `<build>/lre_tools/bin/`.
2. `lre_engine_assets` generates the engine component schema and processes the built-in assets into `<build>/lre_generated/engine_assets/<target>/`. On Apple platforms, `LYNX_RE_METAL_COMPILER` compiles shaders for the target SDK.
3. `lre_game_reflection` uses the engine schema and game source to generate the project schema and `generated_serializers.inl`.
4. `lre_game_assets` combines engine and game assets. `LYNX_RE_FILE_BINARIZER` and `LYNX_RE_SCENE_BINARIZER` generate runtime data in `<build>/project/compiled_assets/<target>/`. On Apple platforms, `lre_game_project` packages that data in the app bundle.

## macOS SDK

```sh
./install-sdk-macos.sh            # Debug (default)
./install-sdk-macos.sh --release  # Release
./install-sdk-macos.sh --both     # Debug and Release
./install-sdk-macos.sh --system-deps  # Debug with system Assimp and FFmpeg
```

The script builds a universal macOS engine library for arm64 and x86_64. It installs each configuration in its own directory, `dist/LynxSDK-macOS-debug/` or `dist/LynxSDK-macOS-release/`. Pass a base directory to override `dist`, for example `./install-sdk-macos.sh --both ~/SDKs`. The SDK includes the engine library, headers, host tools, component schema, asset manifest, and precompiled assets.

For a local SDK build, use `--system-deps` with Assimp, FFmpeg and pkg-config installed on the build Mac. The host tools then depend on those installations. By default the SDK builds Assimp and FFmpeg from the bundled sources.

To use the SDK from another CMake project, add its installation directory to `CMAKE_PREFIX_PATH`, call `find_package(LynxRecomposerEngine CONFIG REQUIRED)`, and link against `Lynx::Engine`. To include Slang in the SDK, set `LRE_SLANG_DIR` to a macOS Slang distribution containing `bin/slangc` and its libraries.

## tvOS SDK

`./install-sdk-tvos.sh` builds an optimized Release XCFramework for Apple TV and the tvOS Simulator. The default destination is `dist/LynxSDK-tvos-release/`. Use `--system-deps` for a local build with system Assimp and FFmpeg.

In the consuming project, point `CMAKE_TOOLCHAIN_FILE` to the installed `toolchains/tvos.toolchain.cmake` and set `LynxRecomposerEngine_DIR` to the SDK's `lib/cmake/LynxRecomposerEngine` directory. Select `PLATFORM=TV64` for Apple TV or `PLATFORM=SIMULATOR` for the simulator.

## Tests and benchmark

The engine has standalone checks for concurrency, scene loading, and 2D collision detection. CMake exposes a target for the 2D physics broad-phase benchmark. [Test sources](engine/tests/)

```sh
cmake -S . -B build/physics-benchmark \
  -DCMAKE_BUILD_TYPE=Release \
  -DLRE_BUILD_GAME_PROJECT=OFF \
  -DLRE_BUILD_ENGINE_ASSETS=OFF \
  -DLRE_BUILD_PHYSICS_BENCHMARKS=ON
cmake --build build/physics-benchmark --target lre_physics_broadphase_benchmark
./build/physics-benchmark/engine/lre_physics_broadphase_benchmark
```

## Troubleshooting

- If CMake reports `Invalid workflow step "sdk-macos-build"`, use the direct commands above. The Release SDK workflow references build and install presets under different names from those declared in `CMakePresets.json`.
- If `lre_tools_build` fails, check that the submodules are initialized and inspect the configure and build logs in `<build>/lre_tools_build-prefix/src/lre_tools_build-stamp/`.
- If shaders fail to compile for iOS or tvOS, confirm that Xcode has the selected target SDK and that `xcrun` can locate the Metal toolchain.

## License and upstream development

Owen Daniel Fernández Chacón adopted the MIT License for Lynx Recomposer Engine on **November 22, 2026**. The license covers all original engine code, assets, and documentation created before, on, or after that date. It also covers the original code and assets in **Lynx Test Project**, which is distributed with the engine. Third-party code and assets retain their respective licenses. [MIT License](LICENSE)

The original built-in assets in [`engine/project_data/assets/`](engine/project_data/assets/), including the predefined models, materials, shaders, and textures, are distributed under the [MIT License](LICENSE).

You may use, modify, and distribute the MIT-licensed material, including commercially. Keep the copyright and permission notices with any copies or substantial portions you distribute.

Development and merges in the official repository are limited to the maintainer and anyone he authorizes. Anyone may fork the MIT-licensed engine and develop their fork independently under the terms of the license.
