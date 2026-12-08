cmake_minimum_required(VERSION 3.29)

# CMP0203 (CMake 4.2+) would define _WINDLL for the game DLLs but not for the
# static core, breaking their reuse of core's precompiled header.
if(POLICY CMP0203)
    cmake_policy(SET CMP0203 OLD)
endif()

# mINI (3.5) and Zydis/Zycore through safetyhook (3.9) declare a minimum below
# 3.10, which CMake 4 deprecates; 3.10 covers both.
set(CMAKE_POLICY_VERSION_MINIMUM 3.10)

project(PatchFix LANGUAGES CXX RC)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Preset builds live in build/<arch>. Point build/compile_commands.json at the
# most recently configured or built one so clangd follows whichever arch is in
# use, see cmake/compile-db-link.cmake. CMake has no variable for it, but only
# Ninja and Makefile generators write a compile database.
cmake_path(GET CMAKE_BINARY_DIR PARENT_PATH PATCHFIX_BUILD_ROOT)
if(CMAKE_GENERATOR MATCHES "Ninja|Makefiles" AND PATCHFIX_BUILD_ROOT STREQUAL "${CMAKE_SOURCE_DIR}/build")
    cmake_path(GET CMAKE_BINARY_DIR FILENAME PATCHFIX_BUILD_ARCH_DIR)
    set(COMPILE_DB_TARGET "${PATCHFIX_BUILD_ARCH_DIR}/compile_commands.json")
    set(COMPILE_DB_LINK "${PATCHFIX_BUILD_ROOT}/compile_commands.json")
    include(cmake/compile-db-link.cmake)
    add_custom_target(PatchFix.CompileDbLink ALL
        COMMAND "${CMAKE_COMMAND}"
            "-DCOMPILE_DB_TARGET=${COMPILE_DB_TARGET}" "-DCOMPILE_DB_LINK=${COMPILE_DB_LINK}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/compile-db-link.cmake"
        VERBATIM
    )
endif()

set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(cmake/deps/safetyhook.cmake)
include(cmake/deps/Hooking.Patterns.cmake)
include(cmake/deps/mINI.cmake)
include(cmake/deps/spdlog.cmake)

set(PATCHFIX_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/core")
set(PATCHFIX_GAMES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/games")
include(cmake/PatchFix.cmake)

option(PATCHFIX_WERROR "Treat warnings as errors" OFF)

set(SHARED_COMPILE_OPTIONS
    # Enable all warnings, extra warnings, and pedantic warnings.
    # Error on warnings if PATCHFIX_WERROR is ON.
    -Wall -Wextra -Wpedantic
    $<$<BOOL:${PATCHFIX_WERROR}>:-Werror>

    # Enable warnings for documentation comments, which are used in the codebase.
    -Wdocumentation

    # We use __try/__except (SEH), which is Microsoft-specific language extension.
    -Wno-language-extension-token
)

set(SHARED_COMPILE_DEFINITIONS
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

add_subdirectory(core)

option(PATCHFIX_BUILD_TESTS "Build unit tests" OFF)
if(PATCHFIX_BUILD_TESTS)
    enable_testing()
    include(cmake/deps/catch2.cmake)
    add_subdirectory(tests)
endif()

# After tests/, so games can add their own test sources to PatchFix.Tests.
add_subdirectory(games)

include(cmake/docs.cmake)
include(cmake/tidy.cmake)
