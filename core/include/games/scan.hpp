#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <concepts>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "games/game_data.hpp"

namespace games {
    /// What `resolve_scan_entries` found.
    template<typename Addrs>
    struct ScanOutcome {
        /// Every field some entry resolved; the rest stay empty.
        Addrs addrs {};
        /// Name and address of each entry that resolved its field, in scan order.
        std::vector<std::pair<std::string_view, std::uintptr_t>> resolved;
        /// Errors of entries whose field no entry resolved.
        std::vector<std::string> missing;
        /// Errors of entries whose field another entry resolved, so the miss is expected (an
        /// alternative for a different build).
        std::vector<std::string> superseded;
    };

    /// Satisfied by a callable with the shape of `patterns::find_unique`: `match(name, bytes,
    /// offset)` returning the resolved address or a log-ready error.
    template<typename F>
    concept ScanMatcher =
        std::invocable<F &, std::string_view, std::string_view, std::ptrdiff_t> &&
        std::same_as<std::invoke_result_t<F &, std::string_view, std::string_view, std::ptrdiff_t>,
                     std::expected<std::uintptr_t, std::string>>;

    /// Resolves `entries` in order with `match`. Several entries may share a field as
    /// alternatives for different builds: the first that resolves wins, and the field's later
    /// entries are not scanned.
    template<typename Addrs, ScanMatcher Match>
    auto resolve_scan_entries(std::span<const ScanEntry<Addrs>> entries, Match match)
        -> ScanOutcome<Addrs> {
        ScanOutcome<Addrs>                                                          out;
        std::vector<std::pair<std::optional<std::uintptr_t> Addrs::*, std::string>> failures;

        for (const auto &entry : entries) {
            if ((out.addrs.*entry.field).has_value()) {
                continue;
            }
            auto result = match(entry.name, entry.bytes, entry.offset);
            if (result) {
                out.addrs.*entry.field = *result;
                out.resolved.emplace_back(entry.name, *result);
            } else {
                failures.emplace_back(entry.field, std::move(result.error()));
            }
        }

        for (auto &[field, error] : failures) {
            auto &bucket = (out.addrs.*field).has_value() ? out.superseded : out.missing;
            bucket.push_back(std::move(error));
        }
        return out;
    }

    /// How many distinct fields `entries` name: alternatives for one field count once, which is
    /// the most fields a scan can resolve.
    template<typename Addrs>
    constexpr auto distinct_scan_fields(std::span<const ScanEntry<Addrs>> entries) -> std::size_t {
        // Member pointers compare only for equality, so each entry searches the ones before it.
        std::size_t count = 0;
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (std::ranges::find(entries.begin(), it, it->field, &ScanEntry<Addrs>::field) == it) {
                ++count;
            }
        }
        return count;
    }
} // namespace games
