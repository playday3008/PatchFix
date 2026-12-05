#include "core/diagnostics/seh_guard.hpp"

#include <string_view>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/diagnostics/crash_report.hpp"
#include "core/diagnostics/hook_context.hpp"

namespace diagnostics {
    auto guarded_install(bool (*fn)(const void *), const void *addrs, std::string_view hook_name)
        -> bool {
        hook_context::set_name(hook_name);
        __try {
            return fn(addrs);
        } __except (fault_filter(GetExceptionInformation(), hook_context::name())) {
            logger::crash().critical("{}: hook installation crashed, hook skipped",
                                     hook_context::name());
            return false;
        }
    }
} // namespace diagnostics
