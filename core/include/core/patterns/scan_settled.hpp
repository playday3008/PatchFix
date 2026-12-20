#pragma once

#include <cstddef>
#include <cstdint>

#include <chrono>
#include <functional>
#include <optional>
#include <stop_token>

namespace patterns {
    /// Whether a repeated signature scan can stop: `found` of `total` signatures matched now and
    /// `previous` on the scan before. It can once all match, or once the same nonzero number
    /// matches twice in a row, so the missing ones are absent from this build rather than still
    /// being decrypted. While none matches, or more match than before, code is still being written.
    [[nodiscard]] constexpr auto
        scan_settled(std::size_t previous, std::size_t found, std::size_t total) -> bool {
        return found == total || (found != 0 && found == previous);
    }

    enum class SettleResult : std::uint8_t {
        settled,        ///< `scan_settled` held.
        still_changing, ///< The count kept changing until `changing_limit`.
        never_found,    ///< Nothing matched until `nothing_limit`.
        stopped,        ///< `stop` was requested.
    };

    struct SettleOutcome {
        SettleResult result;
        int          attempts; ///< Full scans run.
    };

    /// Intervals and clock of `settle_scan`; `now` and `sleep` are injected so tests run in no
    /// real time.
    struct SettleTiming {
        std::chrono::milliseconds retry {50};
        /// A scan that keeps changing, counted from the first nonzero scan.
        std::chrono::seconds changing_limit {30};
        /// Nothing decrypted at all, counted from the start.
        std::chrono::minutes                                   nothing_limit {10};
        std::function<std::chrono::steady_clock::time_point()> now;
        std::function<void(std::chrono::milliseconds)>         sleep;
    };

    /// Runs `scan` (the full scan, returning how many of `total` signatures matched) until
    /// `scan_settled` holds, `stop` is requested or a limit of `timing` passes.
    ///
    /// While a scan finds nothing, `probe` (a cheap "has decryption started" check) is polled every
    /// `timing.retry` and the next full scan waits for it to return true. `scan` has run at least
    /// once whatever the result, so the caller can log what is missing.
    [[nodiscard]] inline auto settle_scan(const std::function<bool()>        &probe,
                                          const std::function<std::size_t()> &scan,
                                          std::size_t                         total,
                                          const SettleTiming                 &timing,
                                          const std::stop_token &stop) -> SettleOutcome {
        const auto start = timing.now();
        // Polls `probe` until it fires; empty when it ran out the nothing limit or was stopped.
        const auto wait_for_probe = [&] -> std::optional<SettleResult> {
            for (;;) {
                if (timing.now() - start >= timing.nothing_limit) {
                    return SettleResult::never_found;
                }
                if (stop.stop_requested()) {
                    return SettleResult::stopped;
                }
                timing.sleep(timing.retry);
                if (probe()) {
                    return std::nullopt;
                }
            }
        };

        std::optional<std::chrono::steady_clock::time_point> first_nonzero;
        std::size_t                                          previous = 0;
        for (int attempts = 1;; ++attempts) {
            const std::size_t found = scan();
            if (scan_settled(previous, found, total)) {
                return {.result = SettleResult::settled, .attempts = attempts};
            }
            if (stop.stop_requested()) {
                return {.result = SettleResult::stopped, .attempts = attempts};
            }
            previous = found;
            if (found == 0) {
                if (const auto ended = wait_for_probe()) {
                    return {.result = *ended, .attempts = attempts};
                }
                continue;
            }
            first_nonzero = first_nonzero.value_or(timing.now());
            if (timing.now() - *first_nonzero >= timing.changing_limit) {
                return {.result = SettleResult::still_changing, .attempts = attempts};
            }
            timing.sleep(timing.retry);
        }
    }
} // namespace patterns
