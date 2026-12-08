# Release builds pass PATCHFIX_VERSION_SUFFIX: "-rcN" for a release candidate,
# empty for a final release. Any other build is marked as a dev build of the
# commit it was configured at.
if(DEFINED PATCHFIX_VERSION_SUFFIX)
    set(PATCHFIX_RESOLVED_VERSION_SUFFIX "${PATCHFIX_VERSION_SUFFIX}")
else()
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE patchfix_commit
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
    endif()
    # ponytail: the hash is read at configure time, so it goes stale when you
    # commit without reconfiguring. Move it into a build-time step if that bites.
    if(patchfix_commit)
        set(PATCHFIX_RESOLVED_VERSION_SUFFIX "-dev+${patchfix_commit}")
    else()
        set(PATCHFIX_RESOLVED_VERSION_SUFFIX "-dev")
    endif()
endif()
# This build's architecture as `ARCH` spells it: x64, x86 or arm64. Pointer size alone
# cannot tell x64 from ARM64 or ARM64EC.
string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" PATCHFIX_ARCH)

# A release suffix applies to one configure, not to later ones in the same build directory.
unset(PATCHFIX_VERSION_SUFFIX CACHE)

# patchfix_add_game(ARCH <x64|x86> [LIBRARIES <target>...])
#
# Call from games/<series>/<game>/CMakeLists.txt after that directory's own
# project(<Series>.<Game> VERSION X.Y.Z). The target is named <series>-<game>
# and builds <Series>.<Game>.PatchFix.asi from src/, with include/ private to it.
# LIBRARIES are linked privately, to the game and to its tests.
# tests/*.cpp, if present, are added to PatchFix.Tests.
function(patchfix_add_game)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "ARCH" "LIBRARIES")
    if(NOT ARG_ARCH MATCHES "^(x64|x86)$")
        message(FATAL_ERROR "patchfix_add_game: ARCH must be x64 or x86, got '${ARG_ARCH}'")
    endif()
    if(NOT PROJECT_VERSION)
        message(FATAL_ERROR "patchfix_add_game: ${CMAKE_CURRENT_SOURCE_DIR} needs project(... VERSION X.Y.Z)")
    endif()

    file(RELATIVE_PATH game_path "${PATCHFIX_GAMES_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    string(REPLACE "/" "-" target "${game_path}")

    if(NOT PATCHFIX_ARCH STREQUAL ARG_ARCH)
        message(STATUS "Skipping ${target}: ${ARG_ARCH} plugin, this build is ${PATCHFIX_ARCH}")
        return()
    endif()

    # The plugin reads its name and version back from this resource at runtime.
    set(PATCHFIX_OUTPUT_NAME "${PROJECT_NAME}.PatchFix")
    set(PATCHFIX_VERSION "${PROJECT_VERSION}${PATCHFIX_RESOLVED_VERSION_SUFFIX}")
    string(REPLACE "." " " PATCHFIX_DESCRIPTION "${PROJECT_NAME} PatchFix")
    if(PATCHFIX_RESOLVED_VERSION_SUFFIX)
        set(PATCHFIX_FILE_FLAGS "VS_FF_PRERELEASE")
    else()
        set(PATCHFIX_FILE_FLAGS "0")
    endif()
    set(version_rc "${CMAKE_CURRENT_BINARY_DIR}/generated/version.rc")
    configure_file("${PATCHFIX_CORE_DIR}/version.rc.in" "${version_rc}" @ONLY)

    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
    add_library(${target} SHARED ${sources} "${version_rc}")
    target_link_libraries(${target} PRIVATE PatchFix.Core ${ARG_LIBRARIES})
    target_precompile_headers(${target} REUSE_FROM PatchFix.Core)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME "${PATCHFIX_OUTPUT_NAME}"
        # Unused, and a per-target define would block reusing core's precompiled header.
        DEFINE_SYMBOL ""
        CXX_STANDARD 23
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        SUFFIX ".asi"
        PREFIX ""
    )

    file(GLOB test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    if(TARGET PatchFix.Tests AND test_sources)
        target_sources(PatchFix.Tests PRIVATE ${test_sources})
        target_include_directories(PatchFix.Tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
        target_link_libraries(PatchFix.Tests PRIVATE ${ARG_LIBRARIES})
    endif()
endfunction()
