# Points COMPILE_DB_LINK at one arch's compile database: a symlink where the
# host allows one, else a copy. Windows grants symlinks only to admins with a
# full token or with Developer Mode on, which Visual Studio and plain shells
# usually lack. A copy lags behind its source until the next build refreshes
# it. Failing both is not an error.
#
# Usage: cmake -DCOMPILE_DB_TARGET=<path relative to the link's directory>
#              -DCOMPILE_DB_LINK=<link> -P compile-db-link.cmake
# or set both and include() it.
file(CREATE_LINK "${COMPILE_DB_TARGET}" "${COMPILE_DB_LINK}" RESULT _compile_db_result SYMBOLIC)
if(NOT _compile_db_result EQUAL 0)
    cmake_path(GET COMPILE_DB_LINK PARENT_PATH _compile_db_dir)
    set(_compile_db_source "${_compile_db_dir}/${COMPILE_DB_TARGET}")
    if(EXISTS "${_compile_db_source}")
        file(COPY_FILE "${_compile_db_source}" "${COMPILE_DB_LINK}" RESULT _compile_db_result ONLY_IF_DIFFERENT)
    endif()
endif()
