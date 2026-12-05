#include "core/diagnostics/stack_walker.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <concepts>
#include <mutex>
#include <ranges>
#include <span>
#include <string_view>

#include <Windows.h>
#include <DbgHelp.h>

#include "core/arch.hpp"
#include "core/win32/module.hpp"

namespace diagnostics {
    namespace {
        // Size of the symbol name buffer, terminator included.
        constexpr std::size_t k_max_sym_len = 256;

        std::mutex g_dbghelp_mutex;

        // Every dbghelp export used here, as X(name). Each becomes a `p<name>`
        // member typed from the SDK declaration and resolved by that name.
#ifdef PATCHFIX_ARCH_X86
#    define DBGHELP_EXPORTS(X)      \
        X(SymInitialize)            \
        X(SymGetOptions)            \
        X(SymSetOptions)            \
        X(SymFromAddr)              \
        X(SymRefreshModuleList)     \
        X(StackWalk64)              \
        X(SymFunctionTableAccess64) \
        X(SymGetModuleBase64)
#elif defined(PATCHFIX_ARCH_X64) || defined(PATCHFIX_ARCH_ARM64)
#    define DBGHELP_EXPORTS(X) \
        X(SymInitialize)       \
        X(SymGetOptions)       \
        X(SymSetOptions)       \
        X(SymFromAddr)         \
        X(SymRefreshModuleList)
#else
#    error Unsupported architecture
#endif

        struct DbgHelp {
#define DBGHELP_MEMBER(name) decltype(name) *p##name {};
            DBGHELP_EXPORTS(DBGHELP_MEMBER)
#undef DBGHELP_MEMBER
            // Our own handle as the session key, so another dbghelp user in the
            // process can neither collide with this session nor tear it down.
            HANDLE session {};
        };

        std::atomic<const DbgHelp *> g_dbghelp {nullptr};

        auto load_dbghelp() -> DbgHelp {
            DbgHelp d {};
            auto   *h = LoadLibraryA("dbghelp.dll");
            if (h == nullptr) {
                return d;
            }
#define DBGHELP_RESOLVE(name) d.p##name = win32::module::proc<decltype(name)>(h, #name);
            DBGHELP_EXPORTS(DBGHELP_RESOLVE)
#undef DBGHELP_RESOLVE
            if (d.pSymInitialize == nullptr || d.pSymGetOptions == nullptr ||
                d.pSymSetOptions == nullptr ||
                DuplicateHandle(GetCurrentProcess(),
                                GetCurrentProcess(),
                                GetCurrentProcess(),
                                &d.session,
                                0,
                                FALSE,
                                DUPLICATE_SAME_ACCESS) == FALSE) {
                d.session = nullptr;
                return d;
            }
            // Deferred loads: a crash reads symbols only for modules on its stack.
            // Options are process-wide, so keep any another dbghelp user set.
            d.pSymSetOptions(d.pSymGetOptions() | SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
            if (d.pSymInitialize(d.session, nullptr, TRUE) == FALSE) {
                CloseHandle(d.session);
                d.session = nullptr;
            }
            return d;
        }
#undef DBGHELP_EXPORTS

        auto dbghelp() -> const DbgHelp * {
            return g_dbghelp.load(std::memory_order_acquire);
        }

        // The session was set up at startup and knows only the modules loaded by then;
        // picks up the ones loaded since. Caller holds g_dbghelp_mutex.
        void refresh_modules(const DbgHelp &api) {
            if (api.pSymRefreshModuleList != nullptr) {
                api.pSymRefreshModuleList(api.session);
            }
        }

        // Runs fn() under SEH and returns whether it completed. Kept free of objects with
        // destructors, and fn must be too: __except does not unwind them. dbghelp allocates, so on
        // a corrupt heap it can fault and leave its state half-updated; a fault turns dbghelp off
        // for the rest of the session. Caller holds g_dbghelp_mutex.
        template<std::invocable Fn>
        auto call_guarded(const Fn &fn) -> bool {
            bool completed = true;
            __try {
                fn();
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                g_dbghelp.store(nullptr, std::memory_order_release);
                completed = false;
            }
            return completed;
        }

        // Runs fn(api) holding dbghelp, its module list refreshed. api is null when init_dbghelp()
        // did not succeed, an earlier call faulted, or another thread holds dbghelp. DbgHelp
        // requires caller-side serialization, and this is reachable from the fault filter of a
        // hook callback on whatever game thread faulted. try_lock rather than lock: a thread
        // already in DbgHelp may be the one that is stuck, and a crash report without symbols
        // beats a crash reporter that hangs. A function holding the lock cannot contain a __try,
        // so fn makes each dbghelp call through call_guarded and stops after one faults.
        template<std::invocable<const DbgHelp *> Fn>
        void with_dbghelp(const Fn &fn) {
            const std::unique_lock<std::mutex> lock(g_dbghelp_mutex, std::try_to_lock);
            // Loaded under the lock, so the thread after a faulting holder sees the poison.
            const auto *api = lock.owns_lock() ? dbghelp() : nullptr;
            if (api != nullptr && !call_guarded([api] -> void { refresh_modules(*api); })) {
                api = nullptr;
            }
            fn(api);
        }

        // Appends a frame. False once the buffer is full, so callers stop there.
        auto record(std::span<std::uintptr_t> buf, std::size_t &count, std::uintptr_t address)
            -> bool {
            if (count == buf.size()) {
                return false;
            }
            buf.subspan(count, 1).front() = address;
            ++count;
            return count != buf.size();
        }

        // SYMBOL_INFO with room for the name DbgHelp writes past its one-char `Name`.
        struct SymbolBuffer {
            SYMBOL_INFO                     info;
            std::array<char, k_max_sym_len> name_tail;
        };
        static_assert(offsetof(SymbolBuffer, name_tail) == sizeof(SYMBOL_INFO));

        // Fills the symbol fields of `frame`, the name pointing into `buf`. False when dbghelp
        // faulted. Caller holds g_dbghelp_mutex.
        auto find_symbol(const DbgHelp &api, SymbolBuffer &buf, StackFrame &frame, bool is_return)
            -> bool {
            // A return address can be the next function's first byte; look up the call.
            const std::uintptr_t lookup       = is_return && frame.address != 0 ? frame.address - 1
                                                                                : frame.address;
            DWORD64              displacement = 0;
            BOOL                 found        = FALSE;
            if (!call_guarded([&] -> void {
                    found = api.pSymFromAddr(api.session, lookup, &displacement, &buf.info);
                })) {
                return false;
            }
            if (found != FALSE) {
                // SYMBOL_INFO::Name is declared CHAR[1] but is a flexible array member; the real
                // storage runs on into buf.name_tail. Decay it explicitly.
                frame.symbol = static_cast<const char *>(buf.info.Name);
                frame.symbol_offset =
                    static_cast<std::uintptr_t>(displacement) + (frame.address - lookup);
            }
            return true;
        }
    } // namespace

    void init_dbghelp() {
        static const DbgHelp api = load_dbghelp();
        if (api.session != nullptr) {
            g_dbghelp.store(&api, std::memory_order_release);
        }
    }

#ifdef PATCHFIX_ARCH_X86
    namespace {
        // A call through null leaves eip at 0 with the return address on top of
        // the stack, which StackWalk64 cannot start from. Returns it by hand.
        auto pop_null_call(CONTEXT &ctx) -> bool {
            DWORD  ret  = 0;
            SIZE_T read = 0;
            if (ReadProcessMemory(GetCurrentProcess(),
                                  reinterpret_cast<const void *>(ctx.Esp),
                                  &ret,
                                  sizeof(ret),
                                  &read) == FALSE ||
                read != sizeof(ret) || ret == 0) {
                return false;
            }
            ctx.Eip = ret;
            ctx.Esp += sizeof(ret);
            return true;
        }

        void walk(CONTEXT &ctx, std::span<std::uintptr_t> buf, std::size_t &count) {
            // x86 has no unwind tables. StackWalk64 follows the EBP chain and uses
            // FPO records where symbols provide them, so a frame-pointer-omitting
            // function without symbols can end the walk early. It reads the stack
            // through ReadProcessMemory, so a corrupt esp or ebp cannot fault it.
            if (ctx.Eip == 0 && (!record(buf, count, 0) || !pop_null_call(ctx))) {
                return;
            }
            const auto start = count;
            const auto eip   = ctx.Eip;
            with_dbghelp([&](const DbgHelp *api) -> void {
                if (api == nullptr || api->pStackWalk64 == nullptr) {
                    return;
                }
                call_guarded([&] -> void {
                    STACKFRAME64 frame {};
                    frame.AddrPC.Offset    = ctx.Eip;
                    frame.AddrPC.Mode      = AddrModeFlat;
                    frame.AddrFrame.Offset = ctx.Ebp;
                    frame.AddrFrame.Mode   = AddrModeFlat;
                    frame.AddrStack.Offset = ctx.Esp;
                    frame.AddrStack.Mode   = AddrModeFlat;
                    while (count != buf.size() && api->pStackWalk64(IMAGE_FILE_MACHINE_I386,
                                                                    api->session,
                                                                    GetCurrentThread(),
                                                                    &frame,
                                                                    &ctx,
                                                                    nullptr,
                                                                    api->pSymFunctionTableAccess64,
                                                                    api->pSymGetModuleBase64,
                                                                    nullptr) != FALSE) {
                        if (frame.AddrPC.Offset == 0) {
                            break;
                        }
                        if (!record(buf, count, static_cast<std::uintptr_t>(frame.AddrPC.Offset))) {
                            break;
                        }
                    }
                });
            });
            // No dbghelp, dbghelp busy, or it failed or faulted before the first frame.
            if (count == start) {
                record(buf, count, eip);
            }
        }
    } // namespace
#elif defined(PATCHFIX_ARCH_X64) || defined(PATCHFIX_ARCH_ARM64)
    namespace {
        auto pc(CONTEXT &ctx) -> DWORD64 & {
#    ifdef PATCHFIX_ARCH_X64
            return ctx.Rip;
#    elifdef PATCHFIX_ARCH_ARM64
            return ctx.Pc;
#    else
#        error Unsupported architecture
#    endif
        }

        // Returns from a frame with no unwind data by hand, from where its call
        // left the return address. Only valid for the frame that faulted.
        auto pop_leaf_return(CONTEXT &ctx) -> bool {
#    ifdef PATCHFIX_ARCH_X64
#        ifdef _M_ARM64EC
            // ARM64EC runs native ARM64 code with the x64 CONTEXT layout; an EC
            // leaf keeps its return address in lr, not on the stack.
            if (RtlIsEcCode(ctx.Rip) != FALSE) {
                const auto &ec = reinterpret_cast<const ARM64EC_NT_CONTEXT &>(ctx);
                if (ec.Lr == 0) {
                    return false;
                }
                ctx.Rip = ec.Lr;
                return true;
            }
#        endif
            // On top of the stack. The caller's __try covers a corrupt rsp.
            ctx.Rip = *reinterpret_cast<const DWORD64 *>(ctx.Rsp);
            ctx.Rsp += sizeof(DWORD64);
            return ctx.Rip != 0;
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

        // Kept free of objects with destructors: it runs inside __try, which
        // cannot unwind them.
        void unwind_frames(CONTEXT &ctx, std::span<std::uintptr_t> buf, std::size_t &count) {
            for (bool first = true; count != buf.size(); first = false) {
                const auto ip = pc(ctx);
                if (ip == 0 && !first) {
                    break;
                }

                if (!record(buf, count, ip)) {
                    break;
                }

                DWORD64 image_base = 0;
                auto   *fn_entry   = RtlLookupFunctionEntry(ip, &image_base, nullptr);
                if (fn_entry == nullptr) {
                    // Only the faulting frame can be a leaf or a null call, with its return
                    // address still where the call left it. Trust it only if it lands in
                    // unwindable code; anything else (packed code, stubs) ends the walk.
                    if (!first || !pop_leaf_return(ctx)) {
                        break;
                    }
                    DWORD64 caller_base = 0;
                    if (RtlLookupFunctionEntry(pc(ctx), &caller_base, nullptr) == nullptr) {
                        break;
                    }
                    continue;
                }

                void   *handler_data      = nullptr;
                ULONG64 establisher_frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                                 image_base,
                                 ip,
                                 fn_entry,
                                 &ctx,
                                 &handler_data,
                                 &establisher_frame,
                                 nullptr);
            }
        }

        void walk(CONTEXT &ctx, std::span<std::uintptr_t> buf, std::size_t &count) {
            // A smashed stack makes RtlVirtualUnwind fault; keep the frames found so far.
            __try {
                unwind_frames(ctx, buf, count);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
    } // namespace
#else
#    error Unsupported architecture
#endif

    auto capture_stack(const CONTEXT *ctx, std::span<std::uintptr_t> buf)
        -> std::span<std::uintptr_t> {
        if (buf.empty()) {
            return buf;
        }
        CONTEXT local_ctx = *ctx;

        std::size_t count = 0;
        walk(local_ctx, buf, count);
        return buf.first(count);
    }

    auto resolve_module(std::uintptr_t address, std::span<char> name) -> StackFrame {
        StackFrame frame;
        frame.address   = address;
        HMODULE hModule = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(address),
                               &hModule) != FALSE) {
            frame.module_base   = reinterpret_cast<std::uintptr_t>(hModule);
            frame.module_offset = address - frame.module_base;
            frame.module        = win32::module::base_name(hModule, name);
        }
        return frame;
    }

    void resolve_frames(std::span<const std::uintptr_t> addresses, FrameSink sink) {
        with_dbghelp([&](const DbgHelp *api) -> void {
            if (api != nullptr && api->pSymFromAddr == nullptr) {
                api = nullptr;
            }
            std::array<char, k_max_module_name_len> module_name {};
            SymbolBuffer                            symbol {};
            symbol.info.SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol.info.MaxNameLen   = k_max_sym_len - 1;

            for (const auto [i, address] : std::views::enumerate(addresses)) {
                auto frame = resolve_module(address, module_name);
                if (api != nullptr && !find_symbol(*api, symbol, frame, i > 0)) {
                    api = nullptr;
                }
                sink(static_cast<std::size_t>(i), frame);
            }
        });
    }
} // namespace diagnostics
