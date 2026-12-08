add_executable(PatchFix.Tests
    test_parsers.cpp
    test_ini_field.cpp
    test_module_path.cpp
    test_utf8.cpp
    test_format_into.cpp
    test_module_version.cpp
    resources/version.rc
    test_topo_sort.cpp
    test_patch_registry.cpp
    test_pattern_report.cpp
    test_registry_reload.cpp
    test_pe.cpp
    test_stack_walker.cpp
    test_trampoline_pool.cpp
    test_unhandled_filter.cpp
    test_seh_guard.cpp
    test_mem_read.cpp
    test_mem.cpp
    test_lifetime.cpp
    test_notify_records.cpp
    test_registry_install.cpp
    test_wide_paths.cpp
    test_crash_handler.cpp
    test_crash_report.cpp
    test_minidump.cpp
    test_crash_line.cpp
    test_rotating_file.cpp
)

target_sources(PatchFix.Tests PRIVATE ${PATCHFIX_CORE_SOURCES})

target_link_libraries(PatchFix.Tests PRIVATE
    Catch2::Catch2WithMain
    mINI
    safetyhook
    spdlog::spdlog_header_only
    version
    HookingPatterns
    winmm
)

target_include_directories(PatchFix.Tests PRIVATE
    "${PATCHFIX_CORE_DIR}/include"
)

target_compile_definitions(PatchFix.Tests PRIVATE ${SHARED_COMPILE_DEFINITIONS})
target_compile_options(PatchFix.Tests PRIVATE ${SHARED_COMPILE_OPTIONS})

# UB checks, so undefined behaviour such as a misaligned load fails a test
# instead of passing silently. Trap mode needs no sanitizer runtime and works
# under wine. The function check reads a signature before each indirect callee
# and faults on OS callbacks like the previous unhandled-exception filter, so it
# is off.
target_compile_options(PatchFix.Tests PRIVATE
    -fsanitize=undefined,local-bounds
    -fno-sanitize=function
    -fsanitize-trap=all
)

set_target_properties(PatchFix.Tests PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
)

# Register each TEST_CASE with CTest. Without this `ctest` reports success
# having run nothing, since the executable alone is not a registered test.
#
# PRE_TEST defers enumeration to test time. The default runs the freshly linked
# executable during the build, which a cross-compiled target cannot do until an
# emulator is present.
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)
catch_discover_tests(PatchFix.Tests DISCOVERY_MODE PRE_TEST)
# Tests tagged [.isolated] leave process state behind: hidden from the default run, each gets its
# own ctest entry and so its own process.
catch_discover_tests(PatchFix.Tests TEST_SPEC "[isolated]" DISCOVERY_MODE PRE_TEST)

# Each compile_fail/*.cpp must fail to build with the error its `// expect: <regex>` line names.
# Kept out of the compile database, where clang-tidy would report the error.
file(GLOB compile_fail_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/compile_fail/*.cpp")
foreach(source IN LISTS compile_fail_sources)
    cmake_path(GET source STEM name)
    file(STRINGS "${source}" expect REGEX "^// expect: " LIMIT_COUNT 1)
    if(NOT expect)
        message(FATAL_ERROR "${source}: needs a `// expect: <regex>` line")
    endif()
    string(REGEX REPLACE "^// expect: " "" expect "${expect}")

    set(target PatchFix.Tests.CompileFail.${name})
    add_library(${target} OBJECT EXCLUDE_FROM_ALL "${source}")
    target_link_libraries(${target} PRIVATE mINI safetyhook spdlog::spdlog_header_only)
    target_include_directories(${target} PRIVATE
        "${PATCHFIX_CORE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_compile_definitions(${target} PRIVATE ${SHARED_COMPILE_DEFINITIONS})
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 23
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        EXPORT_COMPILE_COMMANDS OFF
    )
    add_test(NAME "compile_fail/${name}"
        COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --config $<CONFIG> --target ${target}
    )
    set_tests_properties("compile_fail/${name}" PROPERTIES PASS_REGULAR_EXPRESSION "${expect}")
endforeach()
