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
    /// The `PromptType` setting: the device type whose button prompts to force. Accepts `Xbox`
    /// (`XInput`) and `PlayStation` (`DualShock4`) in any case, or the integers 2 and 5. Anything
    /// else yields `DualShock4`.
    template<>
    struct default_parser<games::ac::syndicate::DeviceSlot::Type> {
        [[maybe_unused]] static auto operator()(const std::string &s)
            -> games::ac::syndicate::DeviceSlot::Type {
            using Type            = games::ac::syndicate::DeviceSlot::Type;
            constexpr auto table  = std::to_array<std::pair<std::string_view, Type>>({
                {"Xbox", Type::XInput},
                {"PlayStation", Type::DualShock4},
            });
            auto           result = detail::parse_enum(s, table, Type::DualShock4);
            if (result != Type::XInput && result != Type::DualShock4) {
                return Type::DualShock4;
            }
            return result;
        }
    };

    template<>
    struct HookTraits<games::ac::syndicate::PromptOverrideHook> {
        using Addrs        = games::game_data<games::ac::Syndicate>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "PromptOverride";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::array<PatternField, 1> {
            &Addrs::get_active_device_type,
        };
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
