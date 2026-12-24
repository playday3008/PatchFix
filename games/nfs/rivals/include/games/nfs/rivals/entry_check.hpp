#pragma once

#include <cstdint>

#include <algorithm>
#include <string_view>

#include "core/mem/write.hpp"

namespace games::nfs::rivals {
    /// Whether the bytes at `addr` start with `expected_bytes`. For a signature found through a
    /// negative offset, a match of the function's own entry is what proves the offset landed on
    /// the function and not on the middle of some other one; for a vtable slot it proves the slot
    /// holds the function the hook means to replace. `addr` must be readable for
    /// `expected_bytes.size()` bytes; an empty expectation or a null address never matches.
    inline auto entry_matches(std::uintptr_t addr, std::string_view expected_bytes) -> bool {
        if (addr == 0 || expected_bytes.empty()) {
            return false;
        }
        const auto actual = mem::span_at<const char>(addr, expected_bytes.size());
        return std::ranges::equal(actual, expected_bytes);
    }
} // namespace games::nfs::rivals
