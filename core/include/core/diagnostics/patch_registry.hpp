#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace diagnostics::patch_registry {
    /// Which primitive installed a patch.
    enum class Type : std::uint8_t {
        mid_hook,   ///< A SafetyHook mid-function hook from `mem::hook::make`.
        byte_write, ///< Raw bytes from `mem::write`, `mem::nop` or `mem::ret`.
    };

    /// One recorded patch.
    struct Entry {
        std::uintptr_t               base {};           ///< Absolute address of the first byte.
        std::size_t                  size {};           ///< Patched length in bytes.
        std::array<std::uint8_t, 64> original_bytes {}; ///< Bytes before patching, first 64.
        std::uint8_t                 original_size {};  ///< Valid bytes in `original_bytes`.
        Type                         type {};           ///< Primitive that wrote it.
        std::string_view             hook_name;         ///< Hook that made it; a view, not a copy.
    };

    /// Records a patch of `size` bytes at `base`. Only the first record per address is kept, so
    /// `original` stays the unpatched bytes when a reload rewrites the site. Only the `hook_name`
    /// view is stored. All functions here are thread-safe.
    void add(std::uintptr_t                base,
             std::size_t                   size,
             std::span<const std::uint8_t> original,
             std::string_view              hook_name,
             Type                          type);

    /// The patch whose range contains `addr`. Returned by value: a pointer into the registry would
    /// outlive its lock, and a concurrent `add()` can reallocate the storage while the crash path
    /// is still reading through it.
    auto find(std::uintptr_t addr) -> std::optional<Entry>;

    /// The nearer of the patches just before and just after `addr`, if within `threshold` bytes. A
    /// patch that contains `addr` is not considered, and a tie goes to the patch before.
    /// @param addr Address to look up, usually a fault address.
    /// @param threshold Largest gap still counted as near, inclusive, measured from the end of the
    /// patch before or to the start of the patch after.
    auto find_nearby(std::uintptr_t addr, std::size_t threshold = 64) -> std::optional<Entry>;

    /// How `attribute()` matched an address.
    enum class Match : std::uint8_t {
        none,     ///< No patch contains it or lies within the threshold.
        contains, ///< `Attribution::entry` contains it.
        nearby,   ///< `Attribution::entry` is the nearest patch within the threshold.
        busy,     ///< The registry stayed locked, or a writer kept waiting; nothing was looked up.
    };

    /// Result of `attribute()`.
    struct Attribution {
        Match match = Match::none; ///< How the address matched.
        Entry entry;               ///< The matched patch; meaningful for `contains` and `nearby`.
    };

    /// `find()`, else `find_nearby()`, under one lock that is tried a bounded number of times
    /// instead of waited for. For exception handlers: a fault inside `add()` leaves the registry
    /// locked by the faulting thread, where waiting would deadlock.
    /// @param addr Address to look up, usually a fault address.
    /// @param threshold As for `find_nearby()`.
    auto attribute(std::uintptr_t addr, std::size_t threshold = 64) -> Attribution;

    /// A copy of every recorded patch, sorted by address.
    auto all() -> std::vector<Entry>;
} // namespace diagnostics::patch_registry
