#pragma once

#include <cstddef>
#include <cstdint>

#include <expected>
#include <string>
#include <string_view>

namespace patterns {
    /// Finds the single match of the IDA-style byte pattern `pat_str` (`?` for a wildcard byte) in
    /// the process executable and returns its address plus `offset`.
    ///
    /// The scan runs from the first to the last committed executable page of the executable's
    /// `.text` section, falling back to Hooking.Patterns' default range if there are none. That
    /// range is computed on the first call and cached. On zero or several matches, the error is a
    /// log-ready message naming `name`.
    [[nodiscard]] auto
        find_unique(std::string_view name, std::string_view pat_str, std::ptrdiff_t offset)
            -> std::expected<std::uintptr_t, std::string>;
} // namespace patterns
