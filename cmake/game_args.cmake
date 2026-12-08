# How a game's CMakeLists.txt is read, shared by PatchFix.cmake and game_info.cmake.

# The architectures a game can target, as patchfix_add_game(ARCH) spells them.
set(PATCHFIX_GAME_ARCHES x64 x86)

# Parses patchfix_add_game's arguments into ARG_ARCH and ARG_LIBRARIES and checks ARCH.
macro(patchfix_parse_game_args)
    cmake_parse_arguments(ARG "" "ARCH" "LIBRARIES" ${ARGN})
    if(NOT ARG_ARCH IN_LIST PATCHFIX_GAME_ARCHES)
        list(JOIN PATCHFIX_GAME_ARCHES " or " _patchfix_arches)
        message(FATAL_ERROR "${CMAKE_CURRENT_LIST_FILE}: patchfix_add_game(ARCH) must be ${_patchfix_arches}, got '${ARG_ARCH}'")
    endif()
endmacro()

# Sets <out> to the target name of the game in <game_dir>: its path under games/, with - for /.
function(patchfix_game_target out game_dir)
    cmake_path(SET games_dir NORMALIZE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../games")
    file(RELATIVE_PATH game_path "${games_dir}" "${game_dir}")
    string(REPLACE "/" "-" game_path "${game_path}")
    set(${out} "${game_path}" PARENT_SCOPE)
endfunction()
