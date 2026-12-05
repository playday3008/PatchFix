#include "core/diagnostics/patch_registry.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <mutex>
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
        // `next` is the first patch above `addr`; only the one before it can contain `addr`.
        const auto   next = std::ranges::upper_bound(g_patches, addr, {}, &Entry::base);
        const Entry *best = nullptr;
        std::size_t  best_dist {};
        if (next != g_patches.begin()) {
            const auto &prev     = *std::prev(next);
            const auto  past_end = prev.base + prev.size;
            if (addr < past_end) {
                return {.match = Match::contains, .entry = prev};
            }
            if (addr - past_end <= threshold) {
                best      = &prev;
                best_dist = addr - past_end;
            }
        }
        if (next != g_patches.end()) {
            const auto gap = next->base - addr;
            // Strict `<`: a tie stays with the patch before.
            if (gap <= threshold && (best == nullptr || gap < best_dist)) {
                best      = &*next;
                best_dist = gap;
            }
        }
        if (best == nullptr) {
            return {};
        }
        return {.match = Match::nearby, .entry = *best, .distance = best_dist};
    }
} // namespace diagnostics::patch_registry
