#include "core/diagnostics/patch_registry.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <vector>

#include <Windows.h>

namespace diagnostics::patch_registry {
    namespace {
        std::shared_mutex g_mutex;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::vector<Entry> g_patches;
#pragma clang diagnostic pop

        auto find_locked(std::uintptr_t addr) -> std::optional<Entry> {
            auto it = std::ranges::upper_bound(g_patches, addr, {}, &Entry::base);
            if (it != g_patches.begin()) {
                --it;
                if (addr >= it->base && addr < it->base + it->size) {
                    return *it;
                }
            }
            return std::nullopt;
        }

        auto find_nearby_locked(std::uintptr_t addr, std::size_t threshold)
            -> std::optional<Entry> {
            auto it = std::ranges::lower_bound(g_patches, addr, {}, &Entry::base);

            std::optional<Entry> best;
            std::size_t          best_dist = threshold + 1;

            if (it != g_patches.begin()) {
                auto prev     = std::prev(it);
                auto past_end = prev->base + prev->size;
                if (addr >= past_end) {
                    auto dist = addr - past_end;
                    if (dist < best_dist) {
                        best_dist = dist;
                        best      = *prev;
                    }
                }
            }

            if (it != g_patches.end() && it->base > addr) {
                auto dist = it->base - addr;
                if (dist < best_dist) {
                    best = *it;
                }
            }

            return best;
        }
    } // namespace

    void add(std::uintptr_t                base,
             std::size_t                   size,
             std::span<const std::uint8_t> original,
             std::string_view              hook_name,
             Type                          type) {
        Entry entry;
        entry.base      = base;
        entry.size      = size;
        entry.hook_name = hook_name;
        entry.type      = type;

        auto copy_size = std::min(original.size(), entry.original_bytes.size());
        std::copy_n(original.data(), copy_size, entry.original_bytes.data());
        entry.original_size = static_cast<std::uint8_t>(copy_size);

        const std::unique_lock<std::shared_mutex> lock(g_mutex);
        auto it = std::ranges::lower_bound(g_patches, base, {}, &Entry::base);

        // Keep the first record for an address. A reload rewrites the same site
        // repeatedly, and re-registering would both record the already-patched
        // bytes as the "original" and grow the vector without bound.
        if (it != g_patches.end() && it->base == base) {
            return;
        }

        g_patches.insert(it, entry);
    }

    auto find(std::uintptr_t addr) -> std::optional<Entry> {
        const std::shared_lock<std::shared_mutex> lock(g_mutex);
        return find_locked(addr);
    }

    auto find_nearby(std::uintptr_t addr, std::size_t threshold) -> std::optional<Entry> {
        const std::shared_lock<std::shared_mutex> lock(g_mutex);
        return find_nearby_locked(addr, threshold);
    }

    auto attribute(std::uintptr_t addr, std::size_t threshold) -> Attribution {
        // A few tries ride out another thread's brief `add()`; only a holder that never lets go,
        // such as this thread faulting inside `add()`, ends in `busy`.
        constexpr int                       k_tries = 64;
        std::shared_lock<std::shared_mutex> lock(g_mutex, std::defer_lock);
        for (int i = 0; i < k_tries && !lock.try_lock(); ++i) {
            YieldProcessor();
        }
        if (!lock.owns_lock()) {
            return {.match = Match::busy, .entry = {}};
        }
        if (auto entry = find_locked(addr)) {
            return {.match = Match::contains, .entry = *entry};
        }
        if (auto entry = find_nearby_locked(addr, threshold)) {
            return {.match = Match::nearby, .entry = *entry};
        }
        return {};
    }

    auto all() -> std::vector<Entry> {
        const std::shared_lock<std::shared_mutex> lock(g_mutex);
        return {g_patches.begin(), g_patches.end()};
    }
} // namespace diagnostics::patch_registry
