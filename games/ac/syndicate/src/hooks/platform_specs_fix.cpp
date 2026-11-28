#include "games/ac/syndicate/hooks/platform_specs_fix.hpp"

#include "core/logger.hpp"

#include "core/mem/write.hpp"

namespace hooks {
    namespace {
        using Tag = games::ac::syndicate::PlatformSpecsFixHook;
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("Syndicate PlatformSpecsFixHook: installing");

        auto addr = addrs.specs_enumerate_modes.value();
        if (!mem::ret(addr)) {
            logger::get()->error(
                "Syndicate PlatformSpecsFixHook: failed to stub Display_EnumerateAllModes at 0x{:X}",
                addr);
            return false;
        }

        logger::get()->info(
            "Syndicate PlatformSpecsFixHook: stubbed Display_EnumerateAllModes at 0x{:X}",
            addr);
        return true;
    }
} // namespace hooks
