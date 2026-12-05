add_executable(PatchFix.Tests
    test_parsers.cpp
    test_ini_field.cpp
    test_module_path.cpp
    test_utf8.cpp
    test_format_into.cpp
    test_module_version.cpp
    resources/version.rc
    test_topo_sort.cpp
    test_pattern_report.cpp
    test_registry_reload.cpp
    test_pe.cpp
    test_stack_walker.cpp
    test_trampoline_pool.cpp
    test_unhandled_filter.cpp
    test_seh_guard.cpp
    test_mem_read.cpp
    test_lifetime.cpp
    test_notify_records.cpp
    test_registry_install.cpp
    test_wide_paths.cpp
    test_crash_handler.cpp
    test_crash_report.cpp
    test_minidump.cpp
    test_crash_line.cpp
    test_rotating_file.cpp
    "${CMAKE_SOURCE_DIR}/core/src/config/file_watcher.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/address_registry.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/crash_handler.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/crash_journal.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/crash_report.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/hook_context.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/minidump.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/patch_registry.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/seh_guard.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/stack_walker.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/diagnostics/unhandled_filter.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/logger.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/logging/rotating_file.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/mem/trampoline_pool.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/win32/module.cpp"
    "${CMAKE_SOURCE_DIR}/core/src/win32/pe.cpp"
)

target_link_libraries(PatchFix.Tests PRIVATE
    Catch2::Catch2WithMain
    mINI
    safetyhook
    spdlog::spdlog_header_only
    version
)

target_include_directories(PatchFix.Tests PRIVATE
    "${CMAKE_SOURCE_DIR}/core/include"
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
