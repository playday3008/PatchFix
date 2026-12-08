# Common toolchain logic for building Windows DLLs with the clang driver
# against the MSVC ABI, headers and libraries, linked by lld-link.
#
# On Windows, run from a VS developer environment (Developer PowerShell, VS
# Open Folder), which puts VS's LLVM on PATH; clang finds the newest VS toolset
# and Windows SDK by itself. Elsewhere, the MSVC tools and SDK come from an
# msvc-wine installation.
#
# Do not use directly: include from an arch-specific toolchain file that sets
# the compiler target first. Its CMAKE_SYSTEM_PROCESSOR only applies when
# cross-compiling; on a Windows host CMake reports the host processor.

# --- Compilers and tools ---

# CMake 3.29+ adds -fuse-ld=lld-link for clang targeting the MSVC ABI.
set(CMAKE_C_COMPILER   clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_AR           llvm-ar)
set(CMAKE_RANLIB       llvm-ranlib)
set(CMAKE_RC_COMPILER  llvm-rc)
set(CMAKE_MT           llvm-mt)

# Stack cookies (the /GS equivalent) for every target, dependencies included.
# The clang driver leaves them off for the MSVC target.
set(CMAKE_C_FLAGS_INIT   "-fstack-protector-strong")
set(CMAKE_CXX_FLAGS_INIT "-fstack-protector-strong")

# Instantiate the PCH's templates once, in the PCH. Windows-Clang.cmake does not
# set this, unlike the non-Windows Clang module, so every source using the PCH
# would instantiate them again (about 20% more compile time).
set(CMAKE_CXX_COMPILE_OPTIONS_INSTANTIATE_TEMPLATES_PCH -fpch-instantiate-templates)

# Leave the PCH timestamp out so ccache can cache sources that use it, given
# CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime.
string(APPEND CMAKE_CXX_FLAGS_INIT " -Xclang -fno-pch-timestamp")

if(CMAKE_HOST_WIN32)
    return()
endif()

# Set only when cross-compiling: setting it on a Windows host would also mark
# the build as cross-compiled.
set(CMAKE_SYSTEM_NAME Windows)

# --- msvc-wine installation root ---

if(NOT DEFINED MSVC_WINE_ROOT)
    set(MSVC_WINE_ROOT "$ENV{HOME}/.msvc")
endif()
# try_compile projects re-read this file; pass an override through to them.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MSVC_WINE_ROOT)

# --- System include and library paths ---

# clang's /winsysroot: picks the newest MSVC and SDK under the root and adds
# both include and library paths, keeping clang's own headers ahead of MSVC's.
# With -isystem, MSVC's intrinsics headers win and the link fails on undefined
# _mm_* symbols.
string(APPEND CMAKE_C_FLAGS_INIT   " -Xmicrosoft-windows-sys-root ${MSVC_WINE_ROOT}")
string(APPEND CMAKE_CXX_FLAGS_INIT " -Xmicrosoft-windows-sys-root ${MSVC_WINE_ROOT}")

# --- Newest MSVC and Windows SDK, for resource scripts ---

# llvm-rc runs its own clang preprocessor and passes it no compiler flags, so
# it needs the include directories spelled out.

file(GLOB _msvc_vers LIST_DIRECTORIES true "${MSVC_WINE_ROOT}/VC/Tools/MSVC/*")
if(NOT _msvc_vers)
    message(FATAL_ERROR
        "No MSVC installation found under ${MSVC_WINE_ROOT}/VC/Tools/MSVC/. "
        "Run msvc-wine install first: vsdownload.py --accept-license --dest ~/.msvc")
endif()
list(SORT _msvc_vers COMPARE NATURAL ORDER DESCENDING)
list(GET  _msvc_vers 0 MSVC_DIR)

file(GLOB _sdk_vers LIST_DIRECTORIES true "${MSVC_WINE_ROOT}/kits/10/Include/*")
if(NOT _sdk_vers)
    message(FATAL_ERROR
        "No Windows SDK found under ${MSVC_WINE_ROOT}/kits/10/Include/. "
        "Run msvc-wine install first.")
endif()
list(SORT _sdk_vers COMPARE NATURAL ORDER DESCENDING)
list(GET  _sdk_vers 0 SDK_DIR)

string(JOIN " " CMAKE_RC_FLAGS_INIT
    "-I${MSVC_DIR}/include"
    "-I${SDK_DIR}/ucrt"
    "-I${SDK_DIR}/shared"
    "-I${SDK_DIR}/um"
)

# --- Running the cross-compiled test binary ---

# Lets ctest execute the Windows test exe on the build host. Probed at configure
# time, so wine has to be installed before the project is configured, not merely
# before the tests run. Without an emulator ctest hands the PE binary to the
# shell, which fails with a syntax error rather than anything mentioning wine.
find_program(WINE_EXECUTABLE wine)
if(WINE_EXECUTABLE)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${CMAKE_CURRENT_LIST_DIR}/../wine-run.sh;${WINE_EXECUTABLE}")
else()
    message(WARNING "wine not found: the cross-compiled tests will build but cannot be run")
endif()

# --- Don't search Linux system paths ---

set(CMAKE_FIND_ROOT_PATH "${MSVC_WINE_ROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
