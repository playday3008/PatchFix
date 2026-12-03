#include "core/diagnostics/crash_handler.hpp"

#include <cstdint>

#include <atomic>

#include <Windows.h>

#include "core/diagnostics/address_registry.hpp"
#include "core/diagnostics/crash_report.hpp"
#include "core/diagnostics/patch_registry.hpp"

namespace diagnostics::crash_handler {
    namespace {
        constexpr unsigned k_max_foreign_faults = 8;

        void *g_veh_handle = nullptr;

        // Reporting allocates and logs. A fault raised by that work would re-enter
        // the handler on the same thread, so the second entry reports nothing.
        thread_local bool tl_in_veh = false;

        struct VehReentryGuard {
            VehReentryGuard() { tl_in_veh = true; }
            ~VehReentryGuard() { tl_in_veh = false; }
            VehReentryGuard(const VehReentryGuard &)                     = delete;
            VehReentryGuard(VehReentryGuard &&)                          = delete;
            auto operator=(const VehReentryGuard &) -> VehReentryGuard & = delete;
            auto operator=(VehReentryGuard &&) -> VehReentryGuard &      = delete;
        };

        auto NTAPI veh_handler(EXCEPTION_POINTERS *ep) -> LONG {
            auto code = static_cast<std::uint32_t>(ep->ExceptionRecord->ExceptionCode);
            if (!is_hardware_exception(code)) {
                return EXCEPTION_CONTINUE_SEARCH;
            }
            if (code == EXCEPTION_STACK_OVERFLOW) {
                return EXCEPTION_CONTINUE_SEARCH;
            }
            if (tl_in_veh) {
                return EXCEPTION_CONTINUE_SEARCH;
            }
            const VehReentryGuard guard;

            auto rip = context_ip(ep->ContextRecord);

            if (address_registry::is_plugin_address(rip)) {
                log_crash_report_lightweight(ep);
                return EXCEPTION_CONTINUE_SEARCH;
            }

            const auto patch = patch_registry::attribute(rip);
            if (patch.match == patch_registry::Match::contains ||
                patch.match == patch_registry::Match::nearby) {
                log_crash_report_lightweight(ep);
                log_patch_attribution(patch, rip);
                return EXCEPTION_CONTINUE_SEARCH;
            }

            // Faults elsewhere in the process are not ours, but they are the only
            // record of a crash the game itself leaves behind. Log a bounded number
            // of them so an unattributed crash still names a module and offset.
            static std::atomic<unsigned> foreign_faults {0};
            if (foreign_faults.fetch_add(1, std::memory_order_relaxed) < k_max_foreign_faults) {
                log_crash_report_lightweight(ep);
                // A busy registry may hide one of our patches; say so rather than nothing.
                log_patch_attribution(patch, rip);
            }

            return EXCEPTION_CONTINUE_SEARCH;
        }
    } // namespace

    void install() {
        if (g_veh_handle == nullptr) {
            g_veh_handle = AddVectoredExceptionHandler(0, veh_handler);
        }
    }

    void uninstall() {
        if (g_veh_handle != nullptr) {
            RemoveVectoredExceptionHandler(g_veh_handle);
            g_veh_handle = nullptr;
        }
    }
} // namespace diagnostics::crash_handler
