# `tidy` target (not in ALL): clang-tidy over every C++ source of core, the games in this build
# directory and the tests, with this config's compile commands. Needs a configured build only.
# Include after the core, test and game subdirectories.
find_program(PATCHFIX_CLANG_TIDY clang-tidy)
if(NOT PATCHFIX_CLANG_TIDY OR NOT CMAKE_EXPORT_COMPILE_COMMANDS OR NOT CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
    return()
endif()

# The sources under core/src, games and tests of the targets in <dir> and below that export
# compile commands.
function(patchfix_collect_tidy_sources dir out)
    set(sources ${${out}})
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(type ${target} TYPE)
        get_target_property(exported ${target} EXPORT_COMPILE_COMMANDS)
        if(type STREQUAL "INTERFACE_LIBRARY" OR type STREQUAL "UTILITY" OR NOT exported)
            continue()
        endif()
        get_target_property(target_dir ${target} SOURCE_DIR)
        get_target_property(target_sources ${target} SOURCES)
        foreach(source IN LISTS target_sources)
            if(source MATCHES "\\$<")
                continue()
            endif()
            cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${target_dir}" NORMALIZE)
            cmake_path(RELATIVE_PATH source BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE name)
            if(name MATCHES "^(core/src|games|tests)/.*\\.cpp$")
                list(APPEND sources "${source}")
            endif()
        endforeach()
    endforeach()
    get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(subdir IN LISTS subdirs)
        patchfix_collect_tidy_sources("${subdir}" sources)
    endforeach()
    list(REMOVE_DUPLICATES sources)
    set(${out} ${sources} PARENT_SCOPE)
endfunction()

set(tidy_sources)
patchfix_collect_tidy_sources("${CMAKE_SOURCE_DIR}" tidy_sources)

# The build's compile database holds every config; clang-tidy reads only this one's.
set(tidy_dir "${CMAKE_BINARY_DIR}/tidy/$<CONFIG>")
add_custom_command(
    OUTPUT "${tidy_dir}/compile_commands.json"
    COMMAND "${CMAKE_COMMAND}"
        "-DINPUT=${CMAKE_BINARY_DIR}/compile_commands.json"
        "-DOUTPUT=${tidy_dir}/compile_commands.json"
        "-DCONFIG=$<CONFIG>"
        -P "${CMAKE_CURRENT_LIST_DIR}/tidy-db.cmake"
    DEPENDS "${CMAKE_BINARY_DIR}/compile_commands.json" "${CMAKE_CURRENT_LIST_DIR}/tidy-db.cmake"
    VERBATIM
)

# One command per source, so the build tool runs them in parallel. Symbolic outputs: a header
# change re-lints every source that includes it.
set(tidy_outputs)
foreach(source IN LISTS tidy_sources)
    file(RELATIVE_PATH name "${CMAKE_SOURCE_DIR}" "${source}")
    set(output "${tidy_dir}/${name}.tidy")
    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${PATCHFIX_CLANG_TIDY}" -p "${tidy_dir}" --quiet --warnings-as-errors=* "${source}"
        DEPENDS "${tidy_dir}/compile_commands.json"
        COMMENT "clang-tidy ${name}"
        VERBATIM
    )
    set_source_files_properties("${output}" PROPERTIES SYMBOLIC TRUE)
    list(APPEND tidy_outputs "${output}")
endforeach()
add_custom_target(tidy DEPENDS ${tidy_outputs})
