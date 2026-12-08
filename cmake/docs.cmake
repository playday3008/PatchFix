# `docs` target (not in ALL): Doxygen for this build directory's architecture.
# Include after the core and game subdirectories.
option(PATCHFIX_DOCS_WERROR "Treat Doxygen warnings as errors" OFF)

find_package(Doxygen QUIET)
if(NOT DOXYGEN_FOUND)
    return()
endif()

# The source include directories of every target under core/ and games/ in this build, so
# games of the other architecture are left out and new targets need no registration.
function(patchfix_collect_include_dirs dir out)
    set(dirs ${${out}})
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        foreach(property INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES)
            get_target_property(target_dirs ${target} ${property})
            foreach(include_dir IN LISTS target_dirs)
                cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${include_dir}" in_source)
                if(in_source AND NOT include_dir MATCHES "\\$<")
                    list(APPEND dirs "${include_dir}")
                endif()
            endforeach()
        endforeach()
    endforeach()
    get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(subdir IN LISTS subdirs)
        patchfix_collect_include_dirs("${subdir}" dirs)
    endforeach()
    list(REMOVE_DUPLICATES dirs)
    set(${out} ${dirs} PARENT_SCOPE)
endfunction()

set(include_dirs)
patchfix_collect_include_dirs("${PATCHFIX_CORE_DIR}" include_dirs)
patchfix_collect_include_dirs("${PATCHFIX_GAMES_DIR}" include_dirs)

# The macro the compiler defines for this arch, so core/arch.hpp takes the same branch.
set(docs_arch_macro_x64 _M_X64)
set(docs_arch_macro_x86 _M_IX86)
set(docs_arch_macro_arm64 _M_ARM64)
set(docs_arch_macro "${docs_arch_macro_${PATCHFIX_ARCH}}")
if(NOT docs_arch_macro)
    message(FATAL_ERROR "docs: unsupported architecture '${PATCHFIX_ARCH}'")
endif()

set(DOXYGEN_PROJECT_NAME PatchFix)
set(DOXYGEN_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/docs")
set(DOXYGEN_FILE_PATTERNS *.hpp)
set(DOXYGEN_RECURSIVE YES)
set(DOXYGEN_GENERATE_LATEX NO)
set(DOXYGEN_JAVADOC_AUTOBRIEF YES)
set(DOXYGEN_MARKDOWN_SUPPORT YES)
set(DOXYGEN_EXTRACT_ALL YES)
set(DOXYGEN_ENABLE_PREPROCESSING YES)
set(DOXYGEN_PREDEFINED ${docs_arch_macro})
set(DOXYGEN_INCLUDE_PATH ${include_dirs})
set(DOXYGEN_QUIET YES)
set(DOXYGEN_WARN_IF_UNDOCUMENTED NO)
# Quoted here, inner quotes escaped, for paths with spaces: doxygen_add_docs would wrap the
# value in quotes but leave the inner ones bare.
set(DOXYGEN_INPUT_FILTER
    "\"\\\"${CMAKE_COMMAND}\\\" \\\"-DOUT=${CMAKE_BINARY_DIR}/docs/filtered\\\" -P \\\"${CMAKE_CURRENT_LIST_DIR}/doxygen-filter.cmake\\\"\""
)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/docs/filtered")
if(PATCHFIX_DOCS_WERROR)
    set(DOXYGEN_WARN_AS_ERROR YES)
endif()

doxygen_add_docs(docs ${include_dirs} COMMENT "Generating Doxygen docs (${PATCHFIX_ARCH})")
