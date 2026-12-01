#pragma once

#ifdef PATCHFIX_DOXYGEN
/// Targeting x64, including ARM64EC, which also defines `_M_X64` and uses the x64 `CONTEXT`.
#    define PATCHFIX_ARCH_X64
/// Targeting 32-bit x86.
#    define PATCHFIX_ARCH_X86
/// Targeting ARM64.
#    define PATCHFIX_ARCH_ARM64
// The docs build follows the x64 branch everywhere else.
#    undef PATCHFIX_ARCH_X86
#    undef PATCHFIX_ARCH_ARM64
#else
// Target architecture from compiler-defined macros only: MSVC and clang
// targeting the MSVC ABI set _M_*, GCC and clang set __*__. The SDK's
// _X86_/_AMD64_ come from <Windows.h> and are missing from any file that
// includes narrower SDK headers.
#    if defined(_M_X64) || defined(__x86_64__)
#        define PATCHFIX_ARCH_X64
#    elif defined(_M_IX86) || defined(__i386__)
#        define PATCHFIX_ARCH_X86
#    elif defined(_M_ARM64) || defined(__aarch64__)
#        define PATCHFIX_ARCH_ARM64
#    else
#        error Unsupported architecture
#    endif
#endif
