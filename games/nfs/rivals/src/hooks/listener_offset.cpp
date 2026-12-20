#include "games/nfs/rivals/hooks/listener_offset.hpp"

#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        /// Global holding the object that points to the sim tick counter.
        std::uintptr_t g_sim_tick_global = 0;
        /// Only touched from the listener update, which the game never runs twice at once.
        OffsetHold g_hold;

        // Current sim tick, or nothing while the simulation is not set up.
        auto sim_tick() -> std::optional<std::uint32_t> {
            const auto object = mem::read<std::uintptr_t>(g_sim_tick_global);
            if (object == 0) {
                return std::nullopt;
            }
            const auto counter = mem::read<std::uintptr_t>(object + k_sim_tick_counter);
            if (counter == 0) {
                return std::nullopt;
            }
            return mem::read<std::uint32_t>(counter);
        }

        // In the listener's per-frame update, before it reads the offset to apply and then
        // clears it: audio object in rbx. Updates that skip the apply (no listener, zero frame
        // time) also skip the clear, so the offset keeps adding up until one gets here.
        struct ListenerApply {
            [[maybe_unused]] static constexpr std::string_view name = "ListenerOffset";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!registry().enabled<ListenerOffsetHook>()) {
                    g_hold.reset();
                    return;
                }
                const auto tick = sim_tick();
                if (!tick) {
                    // The counter may restart with the next one; count that as a first update.
                    g_hold.reset();
                    return;
                }
                const auto offset = mem::span_at<float>(regs.rbx + k_audio_listener_offset, 3);
                std::array<float, 3> accumulated {};
                std::ranges::copy(offset, accumulated.begin());
                std::ranges::copy(g_hold.apply(*tick, accumulated), offset.begin());
            }
        };
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::ListenerOffsetHook>::install(const Addrs &addrs) -> bool {
        // mov [global], rbx: disp32 at +3.
        games::nfs::rivals::g_sim_tick_global = mem::insn::read_rel(addrs.sim_tick_ref.value() + 3);

        const auto addr   = addrs.listener_offset_apply.value();
        auto       result = mem::hook::make<games::nfs::rivals::ListenerApply>(addr);
        if (!result) {
            logger::get()->error("NFSRivals ListenerOffsetHook: {}", result.error());
            return false;
        }
        games::nfs::rivals::g_hook = std::move(*result);

        logger::get()->info("NFSRivals ListenerOffsetHook: installed at 0x{:X}", addr);
        return true;
    }
} // namespace hooks
