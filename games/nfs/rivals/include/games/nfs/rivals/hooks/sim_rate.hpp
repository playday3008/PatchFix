#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/nfs/rivals/game_data.hpp"
#include "games/nfs/rivals/hooks/settings_override.hpp"

namespace games::nfs::rivals {
    /// Code that steps by one tick but reads the length of a tick from the game's 1/30 constant
    /// instead of from the simulation: `count` copies of `bytes`, each starting with the scalar
    /// load or multiply of that constant. Almost all are the sliced-updater template of entities
    /// whose timers count in ticks (pursuit tech, triggers, health, explosions, the
    /// did-not-finish countdown, the attack helicopter); the rest are the generic sliced component
    /// updater, the weapon fire state machine and the track wheel component. The constant has 44
    /// references; these are the 28 that step a timer, and the other 16 are left alone as
    /// harmless at any rate, among them the fade at 0x1403661CE.
    struct TickLengthLoad {
        std::string_view name;
        std::string_view bytes;
        std::size_t      count {1};
    };

    inline constexpr auto k_tick_length_loads = std::to_array<TickLengthLoad>({
        {
            .name  = "ClientExplosionEntity",
            .bytes = "F3 44 0F 10 0D ? ? ? ? 45 0F 57 C0 66 90",
        },
        {
            .name  = "ServerDamageAreaTriggerEntity",
            .bytes = "F3 44 0F 10 05 ? ? ? ? 0F 57 FF 48 8B 1F",
        },
        {
            .name  = "ServerTriggerEntity",
            .bytes = "F3 44 0F 10 05 ? ? ? ? 0F 1F 80 00 00 00 00 48 8B 3E",
        },
        {
            .name  = "ServerVehicleHealthComponent",
            .bytes = "F3 0F 10 3D ? ? ? ? 0F 29 74 24 30 48 8B 1F",
        },
        {
            .name  = "ServerCharacterHealthComponent",
            .bytes = "F3 0F 10 3D ? ? ? ? 0F 57 F6 0F 1F 84 00 00 00 00 00",
        },
        {
            .name  = "ServerAreaTriggerEntity",
            .bytes = "F3 44 0F 10 0D ? ? ? ? F3 44 0F 10 05 ? ? ? ? F3 0F 10 3D",
        },
        {
            .name  = "ServerCombatActionTriggerEntity",
            .bytes = "F3 0F 10 35 ? ? ? ? 33 F6 48 8B 0F",
        },
        {
            .name  = "ClientGameplayEntity",
            .bytes = "F3 0F 10 3D ? ? ? ? 0F 57 F6 49 8B 3F",
        },
        {
            .name  = "ClientDurangoEventHelper",
            .bytes = "F3 0F 10 3D ? ? ? ? 0F 29 74 24 70",
        },
        {
            .name  = "ClientHomingBehaviorEntity",
            .bytes = "F3 0F 10 35 ? ? ? ? 48 8B 0B",
        },
        {
            .name  = "ClientAllDriveEntity",
            .bytes = "F3 44 0F 10 15 ? ? ? ? 49 8B 3E",
        },
        {
            .name  = "ClientUIBillboardHelperEntity",
            .bytes = "F3 44 0F 10 3D ? ? ? ? 48 89 B4 24 E0 01 00 00",
        },
        {
            .name  = "ClientGameModeDnfHandlerBaseEntity",
            .bytes = "F3 0F 10 3D ? ? ? ? 0F 57 F6 0F 1F 00",
        },
        {
            .name  = "ClientUIVehiclePointOfInterestProviderEntity",
            .bytes = "F3 0F 10 15 ? ? ? ? 0F 57 DB 66 0F 1F 44 00 00",
        },
        {
            .name  = "ServerAttackHeliEntity",
            .bytes = "F3 0F 10 35 ? ? ? ? 33 ED 0F 1F 40 00",
        },
        {
            .name  = "ServerOverwatchWeaponJamEntity",
            .bytes = "F3 0F 10 3D ? ? ? ? 48 89 74 24 60",
        },
        {
            .name = "sliced entity updaters",
            .bytes =
                "F3 0F 10 35 ? ? ? ? 0F 1F 44 00 00 48 8B 0B 8B 41 18 C1 E8 03 A8 01 74 ? 66 FF 43 0A",
            .count = 5,
        },
        {
            .name  = "sliced component updater",
            .bytes = "F3 0F 10 35 ? ? ? ? 66 66 0F 1F 84 00 00 00 00 00 8B 4B 48",
        },
        {
            .name = "sliced component updater passes",
            .bytes =
                "F3 0F 10 35 ? ? ? ? 66 66 66 66 66 66 66 0F 1F 84 00 00 00 00 00 8B 4B 48 48 C1 E1 04 "
                "48 03 8B 90 00 00 00 8B 11 85 D2 74",
            .count = 4,
        },
        {
            .name  = "weapon fire state",
            .bytes = "F3 0F 10 05 ? ? ? ? EB ? F3 0F 10 42 18",
        },
        {
            .name  = "ServerTrackWheelComponent",
            .bytes = "F3 0F 10 35 ? ? ? ? 48 8B 06",
        },
    });

    /// A compare of a tick counter against 30, one second at 30 Hz: the traffic manager's count of
    /// ticks a car has been stuck, `cmp eax, 1Eh`, with its 8-bit immediate `imm` bytes in.
    struct TickCountCompare {
        std::string_view name;
        std::string_view bytes;
        std::ptrdiff_t   imm {};
    };

    inline constexpr auto k_tick_count_compares = std::to_array<TickCountCompare>({
        {
            .name  = "TRAFFIC_STUCK_REROUTE",
            .bytes = "0F 84 ? ? ? ? 83 F8 1E 0F 83",
            .imm   = 8,
        },
        {
            .name  = "TRAFFIC_STUCK_RESPAWN",
            .bytes = "41 89 46 20 83 F8 1E 0F 85",
            .imm   = 6,
        },
    });

    /// Offset of the 32-bit displacement in `insn` when it starts with a scalar single load or
    /// multiply from a RIP-relative address (`F3 [REX] 0F 10|59` with a RIP-relative ModRM), or
    /// `std::nullopt` for anything else or too few bytes.
    [[nodiscard]] constexpr auto sse_rip_disp(std::span<const std::uint8_t> insn)
        -> std::optional<std::size_t> {
        // A value no byte has stands for one past the end.
        const auto byte = [insn](std::size_t at) -> unsigned {
            return at < insn.size() ? insn.subspan(at, 1).front() : 0x100U;
        };
        std::size_t at = 0;
        if (byte(at) != 0xF3U) {
            return std::nullopt;
        }
        ++at;
        if ((byte(at) & 0xF0U) == 0x40U) {
            ++at;
        }
        if (byte(at) != 0x0FU || (byte(at + 1) != 0x10U && byte(at + 1) != 0x59U) ||
            (byte(at + 2) & 0xC7U) != 0x05U) {
            return std::nullopt;
        }
        const std::size_t disp = at + 3;
        return insn.size() >= disp + 4 ? std::optional(disp) : std::nullopt;
    }

    /// Displacement from `next_ip`, the address after an instruction, to `target`, or
    /// `std::nullopt` when it is beyond the reach of a signed 32-bit displacement.
    [[nodiscard]] constexpr auto rel32_to(std::uintptr_t next_ip, std::uintptr_t target)
        -> std::optional<std::int32_t> {
        const auto delta = static_cast<std::int64_t>(target - next_ip);
        if (delta < std::numeric_limits<std::int32_t>::min() ||
            delta > std::numeric_limits<std::int32_t>::max()) {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(delta);
    }

    /// Slot for the tick length: the first 16-aligned address at or after `data_end`, the end of
    /// `.data`'s contents, when one `float` fits there before the next page boundary; past that
    /// boundary the memory may not be committed. `std::nullopt` otherwise.
    [[nodiscard]] constexpr auto tick_length_slot_after(std::uintptr_t data_end)
        -> std::optional<std::uintptr_t> {
        constexpr std::uintptr_t k_align = 16;
        constexpr std::uintptr_t k_page  = 0x1000;
        const auto               slot    = (data_end + k_align - 1) & ~(k_align - 1);
        const auto               page    = (data_end + k_page - 1) & ~(k_page - 1);
        return slot + sizeof(float) <= page ? std::optional(slot) : std::nullopt;
    }

    /// Decides when SimRate patches: once its plan is ready (`planned`, from the init thread) and
    /// the game's first timing settings apply has given the rate (`applied`), whichever comes
    /// last, at the next main-thread call. The first applied rate is final and is handed out at
    /// most once over all calls. Thread-safe.
    class PatchGate {
        std::atomic<bool>          planned_ {false};
        std::atomic<std::uint32_t> rate_ {0}; ///< First applied rate, 0 before.
        std::atomic<bool>          handed_ {false};

        auto hand_out() -> std::optional<std::uint32_t> {
            const std::uint32_t rate = rate_.load();
            if (rate == 0 || !planned_.load() || handed_.exchange(true)) {
                return std::nullopt;
            }
            return rate;
        }

      public:
        /// The plan is ready. Never patches: the init thread calls it.
        void planned() { planned_.store(true); }

        /// The game applied its timing settings with `rate`, nonzero; only the first call records
        /// its rate. The rate to patch for, when the plan is ready and it was not handed out yet.
        [[nodiscard]] auto applied(std::uint32_t rate) -> std::optional<std::uint32_t> {
            std::uint32_t none = 0;
            rate_.compare_exchange_strong(none, rate);
            return hand_out();
        }

        /// A frame started. The recorded rate to patch for, when the plan is ready and it was not
        /// handed out yet.
        [[nodiscard]] auto frame() -> std::optional<std::uint32_t> {
            if (handed_.load(std::memory_order_relaxed)) {
                return std::nullopt;
            }
            return hand_out();
        }

        /// Whether `planned` was called.
        [[nodiscard]] auto is_planned() const -> bool { return planned_.load(); }
    };

    /// The game applied its `GameTimeSettings` with `ForceSimRate` `rate`, on its main thread.
    /// Patches right away when SimRate's plan is ready and this is the first apply; when the apply
    /// came first, `on_frame_start` patches instead. Only the first apply's rate counts.
    void on_gametime_applied(std::uint32_t rate);

    /// A client frame started, on the game's main thread: patches when SimRate's plan became ready
    /// after the first timing settings apply. SimRate's own frame hook calls it.
    void on_frame_start();

    /// Whether SimRate's install found everything to patch; false before it and after it failed.
    [[nodiscard]] auto sim_rate_planned() -> bool;

    /// Keeps the game's own timers at their speed when a `-GameTime.ForceSimRate` launch option
    /// runs the simulation at a rate other than 30 Hz. About thirty places step their timers by a
    /// fixed 1/30 s per tick, so at 60 Hz pursuit tech, busts, triggers and the did-not-finish
    /// countdown ran twice as fast; they now read the real tick length, kept in the padding at the
    /// end of the executable's `.data` section, within reach of every one of them. The traffic
    /// manager's one-second stuck check counts the real number of ticks too. The rate is the one
    /// the game's first timing settings apply holds; at 30 Hz nothing is changed. Install only
    /// plans; the code is patched once, on the game's main thread and never from the plugin's own,
    /// at that apply or at the first frame after the plan is ready. With `[FPS] SimCatchUp` the
    /// simulation also runs extra ticks when a frame takes longer than a tick, instead of slowing
    /// down.
    struct SimRateHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::SimRateHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "SimRate";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::array<PatternField, 0> {};
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::client_frame_start,
        });

        struct Config : config_base<Config> {
            /// While the simulation runs at a rate other than 30 Hz, turn off the engine's
            /// single-player rule of at most one tick per frame. Applied with the other settings.
            ini_field<bool> catch_up {"FPS", "SimCatchUp", true};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::catch_up};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
