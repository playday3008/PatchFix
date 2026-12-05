#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"
#include "core/hooks/registry/parsers.hpp"

#include "games/ac/syndicate/game_data.hpp"
#include "games/ac/syndicate/structs.hpp"

namespace games::ac::syndicate {
    struct PromptOverrideHook {};
} // namespace games::ac::syndicate

namespace hooks {
    /// The `PromptType` setting: the device type to report for the active controller. Accepts
    /// each `DeviceSlot::Type` name, `Xbox` for `XInput` and `PlayStation` for `DualShock4`, in
    /// any case, or the integers 0 to 5. Anything else yields `DualShock4`.
    template<>
    struct default_parser<games::ac::syndicate::DeviceSlot::Type> {
        [[maybe_unused]] static auto operator()(const std::string &s)
            -> games::ac::syndicate::DeviceSlot::Type {
            using Type           = games::ac::syndicate::DeviceSlot::Type;
            constexpr auto table = std::to_array<std::pair<std::string_view, Type>>({
                {"KeyboardMouse", Type::KeyboardMouse},
                {"DirectInput", Type::DirectInput},
                {"XInput", Type::XInput},
                {"DirectInputPad", Type::DirectInputPad},
                {"DualShock3", Type::DualShock3},
                {"DualShock4", Type::DualShock4},
                // Backwards compatibility for the old names, which are not in the enum.
                {"Xbox", Type::XInput},
                {"PlayStation", Type::DualShock4},
            });
            return detail::parse_enum(s, table, Type::DualShock4);
        }
    };

    template<>
    struct HookTraits<games::ac::syndicate::PromptOverrideHook> {
        using Addrs        = games::game_data<games::ac::Syndicate>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "PromptOverride";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::get_active_device_type,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<games::ac::syndicate::DeviceSlot::Type> type {
                "Input", "PromptType", games::ac::syndicate::DeviceSlot::Type::DualShock4};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::type};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
