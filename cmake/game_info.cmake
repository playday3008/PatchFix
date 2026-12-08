# Usage: cmake -DGAME_DIR=games/<series>/<game> -P cmake/game_info.cmake
# Evaluates the game's CMakeLists.txt with project() and patchfix_add_game()
# stubbed out and prints "version=X.Y.Z" and "arch=x64|x86" on stderr.
cmake_minimum_required(VERSION 3.25)

if(NOT GAME_DIR)
    message(FATAL_ERROR "GAME_DIR is not set")
endif()
cmake_path(ABSOLUTE_PATH GAME_DIR BASE_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.." NORMALIZE)
set(_game_file "${GAME_DIR}/CMakeLists.txt")
if(NOT EXISTS "${_game_file}")
    message(FATAL_ERROR "${_game_file} does not exist")
endif()

macro(project name)
    cmake_parse_arguments(_p "" "VERSION" "LANGUAGES" ${ARGN})
    set(_game_version "${_p_VERSION}")
endmacro()

function(patchfix_add_game)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "ARCH" "LIBRARIES")
    set(_game_arch "${ARG_ARCH}" PARENT_SCOPE)
endfunction()

include("${_game_file}")

if(NOT _game_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "${_game_file}: project() VERSION must be X.Y.Z, got '${_game_version}'")
endif()
if(NOT _game_arch MATCHES "^(x64|x86)$")
    message(FATAL_ERROR "${_game_file}: patchfix_add_game(ARCH) must be x64 or x86, got '${_game_arch}'")
endif()

message("version=${_game_version}")
message("arch=${_game_arch}")
