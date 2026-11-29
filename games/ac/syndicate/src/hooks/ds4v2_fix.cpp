#include "games/ac/syndicate/hooks/ds4v2_fix.hpp"

#include <cstdint>

#include <bit>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/write.hpp"

namespace hooks {
    namespace {
        using Tag = games::ac::syndicate::DS4v2FixHook;

        constexpr std::uint16_t k_ds4_v1_pid = 0x05C4;
        constexpr std::uint16_t k_ds4_v2_pid = 0x09CC;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        std::uintptr_t g_skip_target = 0;

        struct CheckDS4PID {
            [[maybe_unused]] static constexpr std::string_view name = "DS4v2Fix";

            /// Replays the erased `mov ecx, 0x5C4; cmp ax, cx; jnz skip`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                constexpr std::uint32_t k_cf = 1U << 0;
                constexpr std::uint32_t k_pf = 1U << 2;
                constexpr std::uint32_t k_af = 1U << 4;
                constexpr std::uint32_t k_zf = 1U << 6;
                constexpr std::uint32_t k_sf = 1U << 7;
                constexpr std::uint32_t k_of = 1U << 11;

                regs.rcx = k_ds4_v1_pid;

                const auto          lhs = static_cast<std::uint32_t>(regs.rax & 0xFFFFU);
                const std::uint32_t rhs = k_ds4_v1_pid;
                const std::uint32_t res = (lhs - rhs) & 0xFFFFU;

                std::uint32_t flags = 0;
                flags |= lhs < rhs ? k_cf : 0;
                flags |= std::popcount(res & 0xFFU) % 2 == 0 ? k_pf : 0;
                flags |= ((lhs ^ rhs ^ res) & 0x10U) != 0 ? k_af : 0;
                flags |= res == 0 ? k_zf : 0;
                flags |= (res & 0x8000U) != 0 ? k_sf : 0;
                flags |= ((lhs ^ rhs) & (lhs ^ res) & 0x8000U) != 0 ? k_of : 0;
                regs.rflags =
                    (regs.rflags & ~std::uintptr_t {k_cf | k_pf | k_af | k_zf | k_sf | k_of}) |
                    flags;

                if (res != 0) {
                    regs.rip = g_skip_target;
                }
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto pid = static_cast<std::uint16_t>(regs.rax & 0xFFFFU);

                if (pid == k_ds4_v1_pid || pid == k_ds4_v2_pid) {
                    logger::get()->trace("DS4v2FixHook: DS4 controller detected (PID=0x{:04X})",
                                         pid);
                    return;
                }

                regs.rip = g_skip_target;
            }
        };

    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("Syndicate DS4v2FixHook: installing");

        auto match_addr = addrs.ds4_type_classify.value();
        logger::get()->trace("Syndicate DS4v2FixHook: DS4 PID check at 0x{:X}", match_addr);

        auto jnz_disp = mem::read<std::int8_t>(match_addr + 9);
        g_skip_target = match_addr + 10 + static_cast<std::uintptr_t>(jnz_disp);
        logger::get()->trace("Syndicate DS4v2FixHook: skip target at 0x{:X}", g_skip_target);

        auto hook_result = mem::hook::make<CheckDS4PID>(match_addr, match_addr + 10);
        if (!hook_result) {
            logger::get()->error("Syndicate DS4v2FixHook: hook failed: {}", hook_result.error());
            return false;
        }
        g_hook = std::move(*hook_result);

        logger::get()->info(
            "Syndicate DS4v2FixHook: installed — DS4 v2 (PID 0x09CC) now recognized");
        return true;
    }
} // namespace hooks
