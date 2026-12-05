#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string_view>
#include <tuple>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/nfs/rivals/game_data.hpp"

namespace games::nfs::rivals {
    /// Main object: paused flag (byte). While set, the main update gives the simulation timer a
    /// time scale of 0, so neither the client nor the local server ticks, and the client takes its
    /// no-tick path that keeps UI and input running.
    inline constexpr std::size_t k_main_paused = 0x22;
    /// Main object: local server (pointer), null when the game is a client of another host.
    inline constexpr std::size_t k_main_server = 0x50;

    /// Decides the writes to the engine's paused flag so the plugin only ever clears a pause it
    /// set or held, and never fights the engine. Not thread-safe.
    class PauseLatch {
        bool holding_ {false}; ///< Whether the plugin currently owns the paused flag.

      public:
        /// The value to write to the flag this frame, or `std::nullopt` for no write, given
        /// whether pause is `want`ed and the flag's current value. A wanted pause sets the flag
        /// whenever it is clear, including after the engine cleared it; an unwanted one clears the
        /// flag only if the plugin holds it and it is still set.
        [[nodiscard]] auto update(bool want, bool engine_flag) -> std::optional<bool> {
            if (want) {
                holding_ = true;
                return engine_flag ? std::nullopt : std::optional(true);
            }
            if (!holding_) {
                return std::nullopt;
            }
            holding_ = false;
            return engine_flag ? std::optional(false) : std::nullopt;
        }
    };

    /// Main object seen by the pause hook on its last frame, or 0 before its first.
    [[nodiscard]] auto last_main() -> std::uintptr_t;

    /// Thread that runs the main update, as seen by the pause hook, or 0 before its first frame.
    [[nodiscard]] auto main_thread_id() -> std::uint32_t;

    /// Whether a `SoundPauseEntity` currently holds game audio paused, which the pause menu does.
    /// False until the audio system exists. Main thread only.
    [[nodiscard]] auto game_audio_paused() -> bool;

    struct PauseHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::PauseHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "Pause";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::main_pause_scale,
            &Addrs::sound_pause_event,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<bool> pause_in_menu {"Gameplay", "PauseInMenu", true};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::pause_in_menu};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
