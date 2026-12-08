#include "games/ac/syndicate/hooks/resolution_fix.hpp"

#include <cstdint>

#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/syndicate/registry.hpp"
#include "games/ac/syndicate/resolution_filter.hpp"
#include "games/ac/syndicate/structs.hpp"

namespace hooks {
    namespace {
        using Tag = games::ac::syndicate::ResolutionFixHook;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        struct FilterModeInsert {
            [[maybe_unused]] static constexpr std::string_view name = "ResolutionFix";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const auto *const entry =
                    reinterpret_cast<const games::ac::syndicate::ModeEntry *>(regs.rdx);

                const auto hidden =
                    games::ac::syndicate::registry().config<Tag>().hidden_ratios.get();
                if (games::ac::syndicate::is_hidden(entry->width, entry->height, hidden)) {
                    logger::get()->trace("Syndicate ResolutionFixHook: filtered {}x{}",
                                         entry->width,
                                         entry->height);
                    // The mid hook stub resumes with `mov rsp, trampoline_rsp; ret`, so
                    // pointing it at the entry rsp returns to the caller and pops the
                    // return address exactly as the original epilogue would.
                    regs.trampoline_rsp = regs.rsp;
                }
            }
        };
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("Syndicate ResolutionFixHook: installing");

        auto addr = addrs.mode_insert.value();
        logger::get()->trace("Syndicate ResolutionFixHook: ModeList_InsertSorted at 0x{:X}", addr);

        auto hook_result = mem::hook::make<FilterModeInsert>(addr);
        if (!hook_result) {
            logger::get()->error("Syndicate ResolutionFixHook: hook failed: {}",
                                 hook_result.error());
            return false;
        }
        g_hook = std::move(*hook_result);

        on_reload(games::ac::syndicate::registry().config<Tag>());
        logger::get()->info("Syndicate ResolutionFixHook: installed");
        return true;
    }

    void HookTraits<Tag>::on_reload(const Config &cfg) {
        const auto hidden = cfg.hidden_ratios.get();
        if (hidden.skipped != 0) {
            logger::get()->warn("Syndicate ResolutionFixHook: HiddenRatios: ignored {} invalid "
                                "or excess entries (comma-separated W:H or WxH, up to {})",
                                hidden.skipped,
                                hidden.items.size());
        }
    }
} // namespace hooks
