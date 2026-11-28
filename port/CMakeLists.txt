# bourne - ReXGlue Recompiled Project (The Bourne Conspiracy, title 565507D4)
#
# PC:      cmake --preset win-amd64-release -DCMAKE_PREFIX_PATH=<installed sa2-nx SDK>
# Switch:  cmake -S . -B out/nx -G Ninja -DCMAKE_BUILD_TYPE=Release
#            -DCMAKE_TOOLCHAIN_FILE=<sa2-nx>/tools/switch/cmake/switch-devkitA64.cmake
#            -DREXSDK_DIR=<sa2-nx>/sdk -DREXGLUE_SWITCH_NVK_SDK=<nvk-sdk> -DDEVKITPRO=C:/devkitPro
#          (tools/build_switch.ps1 does it)

cmake_minimum_required(VERSION 3.25)
project(bourne LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(REXGLUE_PLATFORM_SWITCH)
    add_compile_options(-mearly-ra=none)
    add_link_options(-mearly-ra=none)
endif()

# No build machine paths in the binaries (__FILE__ in the SDK's log macros, debug info): the folder that holds the
# project and its SDK is cut from every source path.
get_filename_component(_bourne_src_root "${CMAKE_SOURCE_DIR}/../.." ABSOLUTE)
add_compile_options("-ffile-prefix-map=${_bourne_src_root}/=")

include(generated/rexglue.cmake)

# The function table (one function of about 80,000 registrar calls, run once at start): devkitA64 GCC at -O2 was still
# on it after 48 minutes (2026-11-03). Unoptimised it builds in seconds and costs nothing at run time.
if(REXGLUE_PLATFORM_SWITCH)
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/generated/default/bourne_register.cpp"
        PROPERTIES COMPILE_OPTIONS "-O0;-g0")
endif()

# The SDK sources the Renut engine includes from (src/core headers); the PC build links the installed SDK package.
set(BOURNE_SDK_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../tools/sa2-nx/sdk" CACHE PATH "sa2-nx SDK source tree (headers)")

set(BOURNE_SOURCES src/main.cpp src/bourne_compat.cpp src/bourne_crash.cpp src/bourne_graphics.cpp
    src/bourne_switch.cpp src/bourne_timing.cpp src/bourne_culling.cpp src/bourne_codegen_checks.cpp src/bourne_xgraphics.cpp src/bourne_native_d3d.cpp src/bourne_nsp.cpp)

if(WIN32)
    add_executable(bourne WIN32 ${BOURNE_SOURCES})
else()
    add_executable(bourne ${BOURNE_SOURCES})
endif()
target_include_directories(bourne PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${BOURNE_SDK_SRC}/src/core")

rexglue_setup_target(bourne GPU_PLUGINS xenos)
# The generated code reads and writes guest memory as u8/u16/u32/u64 through casts of one byte arena: the same bytes
# with different types. With the optimised codegen's non-volatile loads (porting-kit/tools/codegen-post) GCC's
# type-based alias rule then reordered a 32-bit load above an overlapping 64-bit store (sub_827C6B08, the game's
# quicksort: a stale pointer, a crash 2 ms after boot on the Switch). The SDK builds its own code with this flag.
target_compile_options(bourne_recomp PRIVATE -fno-strict-aliasing)
if(REXGLUE_PLATFORM_SWITCH)
    # The NRO's place on the SD card (its folder holds bourne.toml, the log and the game files: game_root).
    target_compile_definitions(rexcore PRIVATE REX_SWITCH_FALLBACK_EXE="/switch/bourne-nx/bourne.nro")
    # The homebrew menu icon: a 256x256 baseline JPEG (assets/icon.jpg, made from the user's icon.jpg).
    rexglue_switch_add_nro(bourne NAME "The Bourne Conspiracy" AUTHOR "github.com/zhtipu" VERSION "0.1.0"
        ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
endif()

# Renut's Direct3D-level renderer (sa2-nx's copy of reNut, mapped for XDK 2.0.6534: out/d3d_map). Chosen at boot with
# sa2_renderer = "renut"; without that key the generic Xenos GPU emulation runs.
option(BOURNE_RENUT_RENDERER "Link Renut's Direct3D-level renderer (sa2_renderer = renut)" ON)
if(BOURNE_RENUT_RENDERER)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/bourne_renut_gpu.cmake")
endif()

# Play-testing: a PDB, so the crash reporter (src/bourne_crash.cpp) names the generated function (sub_82XXXXXX).
# The generated code is already built with -gline-tables-only by the SDK.
if(WIN32)
    target_compile_options(bourne PRIVATE -gline-tables-only)
    target_link_options(bourne PRIVATE -g -Wl,/DEBUG)
endif()
