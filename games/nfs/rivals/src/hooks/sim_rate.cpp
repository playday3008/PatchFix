#include "games/nfs/rivals/hooks/sim_rate.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/logger.hpp"

#include "core/diagnostics/hook_context.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/write.hpp"
#include "core/patterns/signatures.hpp"
#include "core/win32/pe.hpp"

namespace games::nfs::rivals {
    namespace {
        /// Bytes of a scalar load or multiply read to find its displacement.
        constexpr std::size_t k_load_bytes = 9;
        /// Highest tick count the 8-bit compare of a stuck traffic car can hold.
        constexpr std::uint32_t k_max_imm8_rate = 127;

        /// A displacement to point at the tick length, with the one it replaces.
        struct Retarget {
            std::uintptr_t disp {};
            std::int32_t   value {};
            std::int32_t   original {};
        };

        // Where the tick length goes: just past `.data`'s contents, in the padding of its last
        // page, which is committed, writable and zero.
        auto tick_length_slot() -> std::optional<std::uintptr_t> {
            const auto data = win32::pe::find_section(nullptr, ".data");
            if (!data) {
                return std::nullopt;
            }
            return tick_length_slot_after(data->end());
        }

        // Every tick length load, checked to read one and the same constant holding exactly
        // 1/30, with the displacement that points it at `slot` instead; empty when any of them is
        // off.
        auto plan_retargets(std::uintptr_t slot) -> std::vector<Retarget> {
            std::vector<Retarget> plan;
            std::uintptr_t        constant = 0;
            for (const TickLengthLoad &load : k_tick_length_loads) {
                const auto sites = patterns::find_all(load.bytes, 0);
                if (sites.size() != load.count) {
                    logger::get()->error("NFSRivals SimRateHook: {}: {} matches, expected {}",
                                         load.name,
                                         sites.size(),
                                         load.count);
                    plan.clear();
                    return plan;
                }
                for (const std::uintptr_t site : sites) {
                    const auto insn = mem::read<std::array<std::uint8_t, k_load_bytes>>(site);
                    const auto disp = sse_rip_disp(insn);
                    if (!disp) {
                        logger::get()->error("NFSRivals SimRateHook: {} at 0x{:X} is not a load",
                                             load.name,
                                             site);
                        plan.clear();
                        return plan;
                    }
                    const auto next     = site + *disp + sizeof(std::int32_t);
                    const auto original = mem::read<std::int32_t>(site + *disp);
                    const auto target =
                        next + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(original));
                    if (constant == 0) {
                        constant = target;
                    }
                    const auto value = rel32_to(next, slot);
                    if (target != constant || !value) {
                        logger::get()->error(
                            "NFSRivals SimRateHook: {} at 0x{:X} reads 0x{:X}, not "
                            "0x{:X}, or cannot reach the tick length",
                            load.name,
                            site,
                            target,
                            constant);
                        plan.clear();
                        return plan;
                    }
                    plan.push_back({.disp = site + *disp, .value = *value, .original = original});
                }
            }
            const auto held = std::bit_cast<std::uint32_t>(mem::read<float>(constant));
            if (held != std::bit_cast<std::uint32_t>(tick_length(k_default_sim_rate))) {
                logger::get()->error(
                    "NFSRivals SimRateHook: the constant at 0x{:X} holds 0x{:08X}, not 1/30",
                    constant,
                    held);
                plan.clear();
                return plan;
            }
            return plan;
        }

        // The stuck traffic checks' counts of 30 ticks, checked to read 30.
        auto find_tick_counts() -> std::vector<std::uintptr_t> {
            std::vector<std::uintptr_t> found;
            for (const TickCountCompare &compare : k_tick_count_compares) {
                auto at = patterns::find_unique(compare.name, compare.bytes, compare.imm);
                if (!at || mem::read<std::uint8_t>(*at) != 30) {
                    logger::get()->warn(
                        "NFSRivals SimRateHook: {} not as expected, left at 30 ticks",
                        compare.name);
                    continue;
                }
                found.push_back(*at);
            }
            return found;
        }

        /// What install() found to patch, filled before `g_gate.planned()` and never after.
        struct Plan {
            std::uintptr_t              slot {};
            std::vector<Retarget>       retargets;
            std::vector<std::uintptr_t> tick_counts;
        };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        Plan         g_plan;
        mem::MidHook g_frame_hook;
#pragma clang diagnostic pop

        PatchGate g_gate;

        // Writes the tick length and points every load at it, then retimes the tick counts. A
        // failed write puts back the displacements already changed, so the loads never read the
        // tick length while some of them still read 1/30.
        void write_patch(std::uint32_t rate) {
            if (!mem::write(g_plan.slot, tick_length(rate))) {
                logger::get()->error(
                    "NFSRivals SimRateHook: cannot write the tick length at 0x{:X}, SimRate is off",
                    g_plan.slot);
                return;
            }
            const std::span<const Retarget> retargets = g_plan.retargets;
            for (auto it = retargets.begin(); it != retargets.end(); ++it) {
                if (mem::write(it->disp, it->value)) {
                    continue;
                }
                const std::span<const Retarget> applied =
                    retargets.first(static_cast<std::size_t>(it - retargets.begin()));
                std::size_t restored = 0;
                for (const Retarget &retarget : applied) {
                    restored += mem::write(retarget.disp, retarget.original) ? 1 : 0;
                }
                logger::get()->error("NFSRivals SimRateHook: cannot patch 0x{:X} after {} of {} "
                                     "tick length loads, {} put back; SimRate is off",
                                     it->disp,
                                     applied.size(),
                                     retargets.size(),
                                     restored);
                return;
            }
            int counts = 0;
            if (rate <= k_max_imm8_rate) {
                for (const std::uintptr_t at : g_plan.tick_counts) {
                    counts += mem::write(at, static_cast<std::uint8_t>(rate)) ? 1 : 0;
                }
            }
            logger::get()->info(
                "NFSRivals SimRateHook: {} Hz; {} tick length loads read 0x{:X}, {} "
                "tick counts retimed",
                rate,
                g_plan.retargets.size(),
                g_plan.slot,
                counts);
        }

        // Patches for `rate`, on the game's main thread, under SimRate's name so the patch
        // registry and crash reports attribute the writes to it.
        void patch(std::uint32_t rate) {
            if (rate == 0 || rate > k_max_sim_rate) {
                logger::get()->warn("NFSRivals SimRateHook: ForceSimRate {} is out of range, "
                                    "treated as 30 Hz, nothing to change",
                                    rate);
                return;
            }
            if (std::bit_cast<std::uint32_t>(tick_length(rate)) ==
                std::bit_cast<std::uint32_t>(tick_length(k_default_sim_rate))) {
                logger::get()->info(
                    "NFSRivals SimRateHook: simulation runs at 30 Hz, nothing to change");
                return;
            }
            const std::string_view previous = diagnostics::hook_context::name();
            diagnostics::hook_context::set_name(hooks::HookTraits<SimRateHook>::name);
            write_patch(rate);
            diagnostics::hook_context::set_name(previous);
        }

        // Client update, once per frame before its ticks: patches when the plan became ready
        // after the first timing settings apply.
        struct SimRateFrame {
            [[maybe_unused]] static constexpr std::string_view name = "SimRate";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) { on_frame_start(); }
        };
    } // namespace

    void on_gametime_applied(std::uint32_t rate) {
        if (const auto handed = g_gate.applied(rate)) {
            patch(*handed);
        }
    }

    void on_frame_start() {
        if (const auto handed = g_gate.frame()) {
            patch(*handed);
        }
    }

    auto sim_rate_planned() -> bool {
        return g_gate.is_planned();
    }
} // namespace games::nfs::rivals

namespace hooks {
    namespace {
        // Finds everything SimRate patches and hands it to the gate; writes nothing.
        auto plan() -> bool {
            namespace nr    = games::nfs::rivals;
            const auto slot = nr::tick_length_slot();
            if (!slot) {
                logger::get()->error(
                    "NFSRivals SimRateHook: no room for the tick length after .data");
                return false;
            }
            auto retargets = nr::plan_retargets(*slot);
            if (retargets.empty()) {
                return false;
            }
            nr::g_plan = {
                .slot        = *slot,
                .retargets   = std::move(retargets),
                .tick_counts = nr::find_tick_counts(),
            };
            nr::g_gate.planned();
            logger::get()->info("NFSRivals SimRateHook: {} tick length loads found, patched on the "
                                "game's thread once its timing settings are applied",
                                nr::g_plan.retargets.size());
            return true;
        }

        // Installs the frame hook that patches when the game's first timing settings apply came
        // before the plan; installed first so that no frame after the plan goes unseen.
        void install_frame_hook(std::optional<std::uintptr_t> addr) {
            namespace nr       = games::nfs::rivals;
            std::string reason = "not found";
            if (addr) {
                auto result = mem::hook::make<nr::SimRateFrame>(*addr);
                if (result) {
                    nr::g_frame_hook = std::move(*result);
                    return;
                }
                reason = std::move(result.error());
            }
            logger::get()->warn("NFSRivals SimRateHook: frame hook not installed ({}); a timing "
                                "settings apply before the plan can no longer be patched late",
                                reason);
        }
    } // namespace

    auto HookTraits<games::nfs::rivals::SimRateHook>::install(const Addrs &addrs) -> bool {
        install_frame_hook(addrs.client_frame_start);
        const bool planned = plan();
        if (!planned) {
            games::nfs::rivals::g_frame_hook.reset();
        }
        // SettingsOverride applied its overrides at its own install, before SimRate's; the
        // SimCatchUp ones are on only while SimRate has its plan.
        games::nfs::rivals::reapply_settings();
        return planned;
    }
} // namespace hooks
