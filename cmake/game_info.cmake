# Usage: cmake -DGAME_DIR=games/<series>/<game> -P cmake/game_info.cmake
# Evaluates the game's CMakeLists.txt with project() and patchfix_add_game()
# stubbed out and prints "name=", "target=", "version=X.Y.Z" and "arch=" on stderr.
cmake_minimum_required(VERSION 3.25)

if(NOT GAME_DIR)
    message(FATAL_ERROR "GAME_DIR is not set")
endif()
cmake_path(ABSOLUTE_PATH GAME_DIR BASE_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.." NORMALIZE)
set(_game_file "${GAME_DIR}/CMakeLists.txt")
if(NOT EXISTS "${_game_file}")
    message(FATAL_ERROR "${_game_file} does not exist")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/game_args.cmake")

macro(project name)
    cmake_parse_arguments(_p "" "VERSION" "LANGUAGES" ${ARGN})
    set(_game_name "${name}")
    set(_game_version "${_p_VERSION}")
endmacro()

function(patchfix_add_game)
    patchfix_parse_game_args(${ARGV})
    set(_game_arch "${ARG_ARCH}" PARENT_SCOPE)
endfunction()

include("${_game_file}")

if(NOT _game_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "${_game_file}: project() VERSION must be X.Y.Z, got '${_game_version}'")
endif()
if(NOT _game_arch)
    message(FATAL_ERROR "${_game_file}: does not call patchfix_add_game()")
endif()
patchfix_game_target(_game_target "${GAME_DIR}")

message("name=${_game_name}")
message("target=${_game_target}")
message("version=${_game_version}")
message("arch=${_game_arch}")
