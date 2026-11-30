#pragma once

#include <cstddef>

#include <tuple>

#include <mini/ini.h>

namespace hooks {
    /// CRTP base for a hook's `Config`. `Derived` lists its `ini_field` members in `field_ptrs` and
    /// their count in `field_count`; a mismatch fails to compile.
    template<typename Derived>
    class config_base {
        friend Derived;
        config_base() = default;

      public:
        /// Calls `load_from(ini)` on every field in `Derived::field_ptrs`, in tuple order.
        void load_all(mINI::INIStructure &ini) {
            static_assert(std::tuple_size_v<decltype(Derived::field_ptrs)> == Derived::field_count,
                          "field_ptrs size must match field_count");
            std::apply([&](auto... ptrs)
                           -> void { ((static_cast<Derived *>(this)->*ptrs).load_from(ini), ...); },
                       Derived::field_ptrs);
        }
    };

    /// `Config` for a hook with no INI settings; `load_all` does nothing.
    struct empty_config : config_base<empty_config> {
        static constexpr std::size_t field_count = 0;            ///< No `ini_field` members.
        static constexpr auto        field_ptrs = std::tuple {}; ///< Empty, matching `field_count`.
    };
} // namespace hooks
