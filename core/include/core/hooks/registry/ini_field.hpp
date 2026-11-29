#pragma once

#include <atomic>
#include <string>
#include <string_view>

#include <mini/ini.h>

#include "core/hooks/registry/parsers.hpp"

namespace hooks {
    /// One INI setting, `key` in `section`, parsed by `Parser`. The value is a relaxed atomic, so
    /// `get()` is safe from hook callbacks while the watcher thread reloads.
    template<typename T, typename Parser = default_parser<T>>
    struct ini_field {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::string_view section;       ///< INI section name, without brackets; not owned.
        std::string_view key;           ///< Key within `section`; not owned.
        T                default_value; ///< Used until the first load and whenever `key` is absent.
        std::atomic<T>   value;         ///< Written by `load_from` and `store`, read by `get`.
        // NOLINTEND(misc-non-private-member-variables-in-classes)

        /// Starts `value` at `default_val`; the INI is not read until `load_from`.
        constexpr ini_field(std::string_view sec, std::string_view k, T default_val)
            : section(sec),
              key(k),
              default_value(default_val),
              value(default_val) {}

        /// Current value, as a relaxed load that is safe from any thread.
        auto get() const -> T { return value.load(std::memory_order_relaxed); }
        /// Overwrites the value until the next `load_from` replaces it.
        void store(T val) { value.store(val, std::memory_order_relaxed); }

        /// Re-reads the value from `ini`. A missing key restores `default_value` rather than
        /// keeping the previous value. A present but malformed value gets whatever `Parser` returns
        /// for it, which is not necessarily `default_value`.
        void load_from(mINI::INIStructure &ini) {
            const std::string s(section);
            const std::string k(key);
            const auto        sec = ini.get(s);
            const T           val = sec.has(k) ? Parser {}(sec.get(k)) : default_value;
            value.store(val, std::memory_order_relaxed);
        }
    };
} // namespace hooks
