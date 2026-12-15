#pragma once

#include <cstddef>
#include <cstdint>

#include <expected>
#include <string>
#include <string_view>
#include <vector>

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

    /// Recomputes the cached `.text` range that `find_unique()` and `find_all()` scan, for code
    /// whose pages are committed or made executable after the first call.
    void refresh_text_range();

    /// A cheap hash of how the `.text` section looks right now: its page layout and protection and
    /// a few bytes of every page. It changes while a DRM wrapper decrypts code, so a caller can
    /// poll it instead of running a full scan.
    [[nodiscard]] auto text_fingerprint() -> std::uint64_t;

    /// Every match of the IDA-style byte pattern `pat_str` in the same range as `find_unique()`,
    /// each plus `offset`, in address order. For code duplicated byte for byte, where the caller
    /// checks the count it expects.
    [[nodiscard]] auto find_all(std::string_view pat_str, std::ptrdiff_t offset)
        -> std::vector<std::uintptr_t>;
} // namespace patterns
