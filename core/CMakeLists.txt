set(PATCHFIX_CORE_SOURCES
    src/logger.cpp
    src/logging/rotating_file.cpp
    src/patterns/signatures.cpp
    src/config/file_watcher.cpp
    src/mem/protect.cpp
    src/mem/hook.cpp
    src/mem/insn.cpp
    src/mem/trampoline_pool.cpp
    src/mem/write.cpp
    src/vmp/integrity_bypass.cpp
    src/vmp/debug_breakin.cpp
    src/win32/module.cpp
    src/win32/pe.cpp
    src/win32/timer_resolution.cpp
    src/diagnostics/stack_walker.cpp
    src/diagnostics/crash_report.cpp
    src/diagnostics/minidump.cpp
    src/diagnostics/address_registry.cpp
    src/diagnostics/crash_handler.cpp
    src/diagnostics/unhandled_filter.cpp
    src/diagnostics/seh_guard.cpp
    src/diagnostics/patch_registry.cpp
    src/diagnostics/hook_context.cpp
    src/diagnostics/crash_journal.cpp
)
list(TRANSFORM PATCHFIX_CORE_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
# Tests compile these themselves so they carry the test sanitizer flags.
set(PATCHFIX_CORE_SOURCES ${PATCHFIX_CORE_SOURCES} PARENT_SCOPE)

# Everything compiling against core needs, for PatchFix.Core and for the tests that compile
# PATCHFIX_CORE_SOURCES again.
add_library(PatchFix.Core.Interface INTERFACE)
target_include_directories(PatchFix.Core.Interface INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(PatchFix.Core.Interface INTERFACE
    safetyhook
    HookingPatterns
    mINI
    spdlog::spdlog_header_only
    ntdll
    version
    winmm
)
target_compile_definitions(PatchFix.Core.Interface INTERFACE ${SHARED_COMPILE_DEFINITIONS})
target_compile_options(PatchFix.Core.Interface INTERFACE ${SHARED_COMPILE_OPTIONS})

add_library(PatchFix.Core OBJECT
    ${PATCHFIX_CORE_SOURCES}
    src/dllmain.cpp
)
target_link_libraries(PatchFix.Core PUBLIC PatchFix.Core.Interface)
set_target_properties(PatchFix.Core PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

target_precompile_headers(PatchFix.Core PRIVATE
    <Windows.h>
    <mini/ini.h>
    <spdlog/spdlog.h>
)
