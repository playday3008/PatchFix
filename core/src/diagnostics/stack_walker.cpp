#include "core/diagnostics/stack_walker.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <span>
#include <string>

#include <Windows.h>
#include <DbgHelp.h>

#include "core/arch.hpp"
#include "core/win32/module.hpp"

namespace diagnostics {
    namespace {
        std::mutex g_dbghelp_mutex;

        // Every dbghelp export used here, as X(name). Each becomes a `p<name>`
        // member typed from the SDK declaration and resolved by that name.
#ifdef PATCHFIX_ARCH_X86
#    define DBGHELP_EXPORTS(X)      \
        X(SymInitialize)            \
        X(SymSetOptions)            \
        X(SymFromAddr)              \
        X(StackWalk64)              \
        X(SymFunctionTableAccess64) \
        X(SymGetModuleBase64)
#elif defined(PATCHFIX_ARCH_X64) || defined(PATCHFIX_ARCH_ARM64)
#    define DBGHELP_EXPORTS(X) \
        X(SymInitialize)       \
        X(SymSetOptions)       \
        X(SymFromAddr)
#else
#    error Unsupported architecture
#endif

        struct DbgHelp {
#define DBGHELP_MEMBER(name) decltype(name) *p##name {};
            DBGHELP_EXPORTS(DBGHELP_MEMBER)
#undef DBGHELP_MEMBER
            bool initialized {};
        };

        std::atomic<const DbgHelp *> g_dbghelp {nullptr};

        auto load_dbghelp() -> DbgHelp {
            DbgHelp d {};
            auto   *h = LoadLibraryA("dbghelp.dll");
            if (h == nullptr) {
                return d;
            }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wcast-function-type-strict"
#define DBGHELP_RESOLVE(name) \
    d.p##name = reinterpret_cast<decltype(name) *>(GetProcAddress(h, #name));
            DBGHELP_EXPORTS(DBGHELP_RESOLVE)
#undef DBGHELP_RESOLVE
#pragma clang diagnostic pop
            if (d.pSymInitialize == nullptr || d.pSymSetOptions == nullptr) {
                return d;
            }
            // Deferred loads: a crash reads symbols only for modules on its stack.
            d.pSymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
            d.initialized = d.pSymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
            return d;
        }
#undef DBGHELP_EXPORTS

        auto dbghelp() -> const DbgHelp * {
            return g_dbghelp.load(std::memory_order_acquire);
        }
    } // namespace

    void init_dbghelp() {
        static const DbgHelp api = load_dbghelp();
        if (api.initialized) {
            g_dbghelp.store(&api, std::memory_order_release);
        }
    }

#ifdef PATCHFIX_ARCH_X86
    // StackWalk64 unwinds x86 frames itself and needs no helpers.
#elif defined(PATCHFIX_ARCH_X64) || defined(PATCHFIX_ARCH_ARM64)
    namespace {
        // The program counter the unwinder reads and advances.
        auto pc(CONTEXT &ctx) -> DWORD64 & {
#    ifdef PATCHFIX_ARCH_X64
            return ctx.Rip;
#    elifdef PATCHFIX_ARCH_ARM64
            return ctx.Pc;
#    else
#        error Unsupported architecture
#    endif
        }

        // Returns from a leaf frame by hand, using where its call left the
        // return address.
        auto pop_leaf_return(CONTEXT &ctx) -> bool {
#    ifdef PATCHFIX_ARCH_X64
            // On top of the stack. The bounds check keeps a corrupt rsp from
            // faulting again inside the crash handler.
            ULONG_PTR low  = 0;
            ULONG_PTR high = 0;
            GetCurrentThreadStackLimits(&low, &high);
            if (ctx.Rsp < low || ctx.Rsp > high - sizeof(DWORD64)) {
                return false;
            }
            ctx.Rip = *reinterpret_cast<const DWORD64 *>(ctx.Rsp);
            ctx.Rsp += sizeof(DWORD64);
            return true;
#    elifdef PATCHFIX_ARCH_ARM64
            // In lr: a leaf never saves it, so it still holds the return address.
            if (ctx.Lr == 0) {
                return false;
            }
            ctx.Pc = ctx.Lr;
            return true;
#    else
#        error Unsupported architecture
#    endif
        }
    } // namespace
#else
#    error Unsupported architecture
#endif

    auto capture_stack(const CONTEXT *ctx, std::span<StackFrame> buf) -> std::span<StackFrame> {
        CONTEXT local_ctx {};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"
        std::memcpy(&local_ctx, ctx, sizeof(CONTEXT));
#pragma clang diagnostic pop

        auto out = buf.begin();
#ifdef PATCHFIX_ARCH_X86
        // x86 has no unwind tables. StackWalk64 follows the EBP chain and uses
        // FPO records where symbols provide them, so a frame-pointer-omitting
        // function without symbols can end the walk early.
        const auto                        *api = dbghelp();
        const std::unique_lock<std::mutex> lock(g_dbghelp_mutex, std::try_to_lock);
        if (api == nullptr || api->pStackWalk64 == nullptr || !lock.owns_lock()) {
            if (out != buf.end() && local_ctx.Eip != 0) {
                out->address = local_ctx.Eip;
                ++out;
            }
            return buf.first(static_cast<std::size_t>(out - buf.begin()));
        }

        STACKFRAME64 frame {};
        frame.AddrPC.Offset    = local_ctx.Eip;
        frame.AddrPC.Mode      = AddrModeFlat;
        frame.AddrFrame.Offset = local_ctx.Ebp;
        frame.AddrFrame.Mode   = AddrModeFlat;
        frame.AddrStack.Offset = local_ctx.Esp;
        frame.AddrStack.Mode   = AddrModeFlat;
        while (out != buf.end() && api->pStackWalk64(IMAGE_FILE_MACHINE_I386,
                                                     GetCurrentProcess(),
                                                     GetCurrentThread(),
                                                     &frame,
                                                     &local_ctx,
                                                     nullptr,
                                                     api->pSymFunctionTableAccess64,
                                                     api->pSymGetModuleBase64,
                                                     nullptr) != FALSE) {
            if (frame.AddrPC.Offset == 0) {
                break;
            }
            out->address = static_cast<std::uintptr_t>(frame.AddrPC.Offset);
            ++out;
        }
#elif defined(PATCHFIX_ARCH_X64) || defined(PATCHFIX_ARCH_ARM64)
        for (bool first = true; out != buf.end(); first = false) {
            const auto ip = pc(local_ctx);
            if (ip == 0) {
                break;
            }

            out->address = ip;
            ++out;

            DWORD64 image_base = 0;
            auto   *fn_entry   = RtlLookupFunctionEntry(ip, &image_base, nullptr);
            if (fn_entry == nullptr) {
                // Either a leaf function, which saves nothing, so its return
                // address is still where the call left it; or code with no
                // unwind data at all (packed sections, hook stubs, generated
                // code). Only the faulting frame can be a leaf, and only a return
                // address that lands in unwindable code is trusted, so the
                // latter ends the walk instead of adding made-up frames.
                if (!first || !pop_leaf_return(local_ctx)) {
                    break;
                }
                DWORD64 caller_base = 0;
                if (RtlLookupFunctionEntry(pc(local_ctx), &caller_base, nullptr) == nullptr) {
                    break;
                }
                continue;
            }

            const void *handler_data      = nullptr;
            ULONG64     establisher_frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                             image_base,
                             ip,
                             fn_entry,
                             &local_ctx,
                             const_cast<void **>(&handler_data),
                             &establisher_frame,
                             nullptr);
        }
#else
#    error Unsupported architecture
#endif
        return buf.first(static_cast<std::size_t>(out - buf.begin()));
    }

    void resolve_modules(std::span<StackFrame> frames) {
        for (auto &frame : frames) {
            HMODULE hModule = nullptr;
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCSTR>(frame.address),
                                   &hModule) == FALSE) {
                continue;
            }
            frame.module_base   = reinterpret_cast<std::uintptr_t>(hModule);
            frame.module_offset = frame.address - frame.module_base;

            frame.module_name = win32::module::file_name(hModule);
        }
    }

    void resolve_symbols(std::span<StackFrame> frames) {
        const auto *api = dbghelp();
        if (api == nullptr || api->pSymFromAddr == nullptr) {
            return;
        }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage"
        alignas(SYMBOL_INFO) std::array<std::byte, sizeof(SYMBOL_INFO) + k_max_sym_len> buf {};
        auto *symbol = reinterpret_cast<SYMBOL_INFO *>(buf.data());
#pragma clang diagnostic pop
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen   = k_max_sym_len - 1;

        // DbgHelp requires caller-side serialization. This is reachable from the
        // fault filter of a hook callback, which runs on whatever game thread faulted, so
        // two threads can arrive here at once. try_lock rather than lock: a thread
        // already in DbgHelp may be the one that is stuck, and a crash report
        // without symbols beats a crash reporter that hangs.
        const std::unique_lock<std::mutex> sym_lock(g_dbghelp_mutex, std::try_to_lock);
        if (!sym_lock.owns_lock()) {
            return;
        }

        for (auto &frame : frames) {
            DWORD64 displacement = 0;
            if (api->pSymFromAddr(GetCurrentProcess(), frame.address, &displacement, symbol) !=
                FALSE) {
                // SYMBOL_INFO::Name is declared CHAR[1] but is a flexible array member; the
                // real storage is the k_max_sym_len tail of buf. Decay it explicitly.
                const auto *name     = static_cast<const char *>(symbol->Name);
                auto        name_len = std::char_traits<char>::length(name);
                auto        copy_len = std::min(name_len, k_max_sym_len - 1);
                auto        name_end = std::copy_n(name, copy_len, frame.symbol_name.begin());
                *name_end            = '\0';
                frame.symbol_offset  = displacement;
                frame.has_symbol     = true;
            }
        }
    }
} // namespace diagnostics
