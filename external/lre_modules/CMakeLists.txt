cmake_minimum_required(VERSION 4.0)

project(LynxRecomposerTools VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build dependencies statically" FORCE)

set(LRE_ENGINE_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../engine/include")

if(NOT LRE_ENGINE_INCLUDE_DIR)
    message(FATAL_ERROR "LRE_ENGINE_INCLUDE_DIR must point to the public engine headers")
endif()

#headers compartidos
add_library(lre_tools_common INTERFACE)

target_include_directories(lre_tools_common INTERFACE "${LRE_ENGINE_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include")

#Herramientas
add_executable(LYNX_RE_METAL_COMPILER modules/lynx_re_metal_compiler.cpp)
add_executable(LYNX_RE_TEMPORAL_SCENE_EDITOR modules/lynx_re_temporal_scene_editor.cpp)
add_executable(LYNX_RE_SLANG_COMPILER modules/lynx_re_slang_converter.cpp)
add_executable(LYNX_RE_FILE_BINARIZER modules/lynx_re_file_binarization.cpp modules/common/logs.cpp)
add_executable(LYNX_RE_SCENE_BINARIZER modules/lynx_re_scene_binarizer.cpp modules/common/logs.cpp)
add_executable(LYNX_RE_COMPONENTS_REFLECTION_TOOL modules/lynx_re_components_reflection_tools.cpp modules/common/logs.cpp)

set(LRE_TOOL_TARGET
    LYNX_RE_METAL_COMPILER
    LYNX_RE_TEMPORAL_SCENE_EDITOR
    LYNX_RE_SLANG_COMPILER
    LYNX_RE_FILE_BINARIZER
    LYNX_RE_SCENE_BINARIZER
    LYNX_RE_COMPONENTS_REFLECTION_TOOL
)

foreach(LRE_TOOL IN LISTS LRE_TOOL_TARGET)
    target_link_libraries(${LRE_TOOL} PRIVATE lre_tools_common)
    set_target_properties(${LRE_TOOL} PROPERTIES
        INTERPROCEDURAL_OPTIMIZATION OFF
        INTERPROCEDURAL_OPTIMIZATION_DEBUG OFF
        INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF
        INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO OFF
        INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL OFF
    )
    if(MSVC)
        target_compile_options(${LRE_TOOL} PRIVATE /Od /fp:strict /GL- /UNDEBUG)
    else()
        target_compile_options(${LRE_TOOL} PRIVATE
            -O0 -fno-fast-math -ffp-contract=off -fno-lto -UNDEBUG
        )
        target_link_options(${LRE_TOOL} PRIVATE -fno-lto)
    endif()
endforeach()

#Assimp
option(LRE_TOOLS_REQUIRE_SYSTEM_DEPS "Require system Assimp and FFmpeg for native tools" OFF)
find_package(assimp QUIET)
if(assimp_FOUND)
    set(LRE_ASSIMP_TARGET assimp::assimp)
elseif(LRE_TOOLS_REQUIRE_SYSTEM_DEPS)
    message(FATAL_ERROR "No se encontró Assimp del sistema. Comprueba la instalación o CMAKE_PREFIX_PATH.")
else()
    set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)

    set(ASSIMP_BUILD_OBJ_IMPORTER ON CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_FBX_IMPORTER OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_GLTF_IMPORTER OFF CACHE BOOL "" FORCE)

    if(NOT APPLE)
        set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
    endif()

    set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "Treat Assimp warnings as errors" FORCE)
    add_subdirectory(external/assimp)
    set(LRE_ASSIMP_TARGET assimp)
endif()

option(LRE_TOOLS_USE_BUNDLED_FFMPEG "Build FFmpeg from the pinned submodule" OFF)
if(NOT LRE_TOOLS_USE_BUNDLED_FFMPEG)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(LRE_FFMPEG QUIET IMPORTED_TARGET libavformat libavcodec libswresample libavutil)
    endif()
endif()

if(TARGET PkgConfig::LRE_FFMPEG AND NOT LRE_TOOLS_USE_BUNDLED_FFMPEG)
    target_link_libraries(LYNX_RE_FILE_BINARIZER PRIVATE PkgConfig::LRE_FFMPEG)
elseif(LRE_TOOLS_REQUIRE_SYSTEM_DEPS)
    message(FATAL_ERROR "No se encontraron las bibliotecas FFmpeg del sistema. Comprueba pkg-config y PKG_CONFIG_PATH.")
else()
    include(ExternalProject)
    find_program(LRE_FFMPEG_MAKE NAMES gmake make REQUIRED)

    set(ffmpeg_src "${CMAKE_CURRENT_SOURCE_DIR}/external/ffmpeg")
    set(ffmpeg_prefix "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-native/install")

    if(NOT EXISTS "${ffmpeg_src}/configure")
        message(FATAL_ERROR "Falta FFmpeg. Ejecuta git submodule update --init --recursive")
    endif()

    set(ffmpeg_host_flags)
    if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
        list(APPEND ffmpeg_host_flags "--extra-cflags=-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}" "--extra-ldflags=-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    endif()

    if(APPLE AND CMAKE_OSX_SYSROOT)
        list(APPEND ffmpeg_host_flags
            "--sysroot=${CMAKE_OSX_SYSROOT}"
            "--host-cflags=-isysroot ${CMAKE_OSX_SYSROOT}"
            "--host-ldflags=-isysroot ${CMAKE_OSX_SYSROOT}"
        )
    endif()

    set(ffmpeg_archives)
    foreach(component IN ITEMS avformat avcodec swresample avutil)
        list(APPEND ffmpeg_archives "${ffmpeg_prefix}/lib/lib${component}.a")        
    endforeach()

    ExternalProject_Add(lre_ffmpeg_native 
        SOURCE_DIR "${ffmpeg_src}"
        BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-native/build"
        CONFIGURE_COMMAND
            <SOURCE_DIR>/configure
            "--prefix=${ffmpeg_prefix}"
            "--libdir=${ffmpeg_prefix}/lib"
            "--cc=${CMAKE_C_COMPILER}"
            ${ffmpeg_host_flags}
            --disable-autodetect --disable-programs --disable-doc
            --disable-network --disable-shared --enable-static
            --disable-everything --disable-avdevice --disable-avfilter
            --disable-swscale --enable-protocol=file --enable-demuxer=mp3,wav,aiff,flac
            "--enable-decoder=mp3,flac,pcm_*" --enable-parser=mpegaudio,flac
        BUILD_COMMAND "${LRE_FFMPEG_MAKE}"
        BUILD_JOB_SERVER_AWARE TRUE
        INSTALL_COMMAND "${LRE_FFMPEG_MAKE}" install
        INSTALL_JOB_SERVER_AWARE TRUE
        INSTALL_BYPRODUCTS ${ffmpeg_archives}
    )

    add_dependencies(LYNX_RE_FILE_BINARIZER lre_ffmpeg_native)
    target_include_directories(LYNX_RE_FILE_BINARIZER PRIVATE "${ffmpeg_prefix}/include")
    target_link_libraries(LYNX_RE_FILE_BINARIZER PRIVATE ${ffmpeg_archives})
endif()
    

target_link_libraries(LYNX_RE_FILE_BINARIZER PRIVATE ${LRE_ASSIMP_TARGET})

#ASTC Encoder

set(ASTCENC_CLI OFF CACHE BOOL "" FORCE)
set(ASTCENC_SHAREDLIB OFF CACHE BOOL "" FORCE)
set(ASTCENC_UNIVERSAL_BUILD OFF CACHE BOOL "" FORCE)

add_subdirectory(external/astc-encoder)
target_link_libraries(LYNX_RE_FILE_BINARIZER PRIVATE astcenc-native-static)
target_include_directories(LYNX_RE_FILE_BINARIZER PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/external/astc-encoder/Source")

#BC7 enconder
file(GLOB LRE_BC7_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/external/bc7enc/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/external/bc7enc/*.c")
list(FILTER LRE_BC7_SOURCES EXCLUDE REGEX "(main\\.cpp|tool\\.cpp|test\\.cpp)$")
add_library(lre_bc7_encoder STATIC ${LRE_BC7_SOURCES})

target_include_directories(lre_bc7_encoder PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/external/bc7enc")
target_link_libraries(LYNX_RE_FILE_BINARIZER PRIVATE lre_bc7_encoder)

#SLANG
target_compile_definitions(LYNX_RE_SLANG_COMPILER PRIVATE MODULE_SOURCE_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
add_custom_command(TARGET LYNX_RE_SLANG_COMPILER POST_BUILD
    COMMAND 
        "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/external/slang"
        "$<TARGET_FILE_DIR:LYNX_RE_SLANG_COMPILER>/slang"
    VERBATIM
)

#Instalación opcional de las tools

install(TARGETS ${LRE_TOOL_TARGET} RUNTIME DESTINATION bin COMPONENT LynxSDKTools)
