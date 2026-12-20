#include <cstddef>

#include <array>
#include <chrono>
#include <stop_token>

#include <catch2/catch_test_macros.hpp>

#include "core/patterns/scan_settled.hpp"

TEST_CASE("scan_settled once every signature is found", "[patterns]") {
    CHECK(patterns::scan_settled(0, 5, 5));
}

TEST_CASE("scan_settled while code is still being decrypted", "[patterns]") {
    // Nothing yet, or more than the scan before: the decryptor is still writing.
    CHECK_FALSE(patterns::scan_settled(0, 0, 5));
    CHECK_FALSE(patterns::scan_settled(0, 3, 5));
    CHECK_FALSE(patterns::scan_settled(2, 3, 5));
}

TEST_CASE("scan_settled when the same signatures are found twice", "[patterns]") {
    // The rest are missing from this build, not still encrypted.
    CHECK(patterns::scan_settled(3, 3, 5));
}

namespace {
    using namespace std::chrono_literals;

    /// A clock the fake `sleep` advances, so the limits run in no real time.
    struct FakeClock {
        std::chrono::steady_clock::time_point t;

        auto timing() -> patterns::SettleTiming {
            patterns::SettleTiming timing;
            timing.now = [this] -> std::chrono::steady_clock::time_point {
                return t;
            };
            timing.sleep = [this](std::chrono::milliseconds d) -> void {
                t += d;
            };
            return timing;
        }
        [[nodiscard]] auto elapsed() const -> std::chrono::steady_clock::duration {
            return t - std::chrono::steady_clock::time_point {};
        }
    };
} // namespace

TEST_CASE("settle_scan settles on two equal nonzero counts", "[patterns]") {
    FakeClock                        clock;
    const std::array<std::size_t, 3> counts {10, 20, 20};
    std::size_t                      calls = 0;

    const auto out = patterns::settle_scan([] -> bool { return true; },
                                           [&] -> std::size_t { return counts.at(calls++); },
                                           30,
                                           clock.timing(),
                                           std::stop_token {});
    CHECK(out.result == patterns::SettleResult::settled);
    CHECK(out.attempts == 3);
}

TEST_CASE("settle_scan settles at once when everything is found", "[patterns]") {
    FakeClock clock;

    const auto out = patterns::settle_scan([] -> bool { return true; },
                                           [] -> std::size_t { return 5; },
                                           5,
                                           clock.timing(),
                                           {});
    CHECK(out.result == patterns::SettleResult::settled);
    CHECK(out.attempts == 1);
}

TEST_CASE("settle_scan waits on the probe while nothing matches, past the changing limit",
          "[patterns]") {
    FakeClock   clock;
    std::size_t scans              = 0;
    std::size_t probes_before_true = 0;
    bool        probe_true_seen    = false;

    const auto out = patterns::settle_scan(
        [&] -> bool {
            probe_true_seen = clock.elapsed() >= 60s;
            if (!probe_true_seen) {
                ++probes_before_true;
            }
            return probe_true_seen;
        },
        [&] -> std::size_t {
            ++scans;
            return probe_true_seen ? 5 : 0;
        },
        5,
        clock.timing(),
        {});
    CHECK(out.result == patterns::SettleResult::settled);
    // One scan at start, one once the probe fired; none in between.
    CHECK(scans == 2);
    CHECK(probes_before_true > 100);
    CHECK(out.attempts == 2);
}

TEST_CASE("settle_scan gives up on a scan that keeps changing after the changing limit",
          "[patterns]") {
    FakeClock   clock;
    std::size_t n = 0;

    const auto out = patterns::settle_scan([] -> bool { return true; },
                                           [&] -> std::size_t { return ++n; },
                                           1000000,
                                           clock.timing(),
                                           {});
    CHECK(out.result == patterns::SettleResult::still_changing);
    CHECK(clock.elapsed() >= 30s);
    CHECK(clock.elapsed() < 31s);
}

TEST_CASE("settle_scan reports never_found at the nothing limit", "[patterns]") {
    FakeClock   clock;
    std::size_t scans = 0;

    const auto out = patterns::settle_scan([] -> bool { return false; },
                                           [&] -> std::size_t {
                                               ++scans;
                                               return 0;
                                           },
                                           5,
                                           clock.timing(),
                                           {});
    CHECK(out.result == patterns::SettleResult::never_found);
    CHECK(scans >= 1);
    CHECK(clock.elapsed() >= 10min);
    CHECK(clock.elapsed() < 11min);
}

TEST_CASE("settle_scan stops on request", "[patterns]") {
    FakeClock        clock;
    std::stop_source source;
    std::size_t      n = 0;

    const auto out = patterns::settle_scan([] -> bool { return true; },
                                           [&] -> std::size_t {
                                               source.request_stop();
                                               return ++n;
                                           },
                                           100,
                                           clock.timing(),
                                           source.get_token());
    CHECK(out.result == patterns::SettleResult::stopped);
    CHECK(out.attempts == 1);
}

TEST_CASE("settle_scan stops on request during the probe wait", "[patterns]") {
    FakeClock        clock;
    std::stop_source source;
    std::size_t      probes = 0;

    const auto out = patterns::settle_scan(
        [&] -> bool {
            if (++probes == 3) {
                source.request_stop();
            }
            return false;
        },
        [] -> std::size_t { return 0; },
        5,
        clock.timing(),
        source.get_token());
    CHECK(out.result == patterns::SettleResult::stopped);
    CHECK(out.attempts == 1);
    CHECK(clock.elapsed() < 1s);
}

TEST_CASE("settle_scan counts the changing limit from the first nonzero scan", "[patterns]") {
    FakeClock   clock;
    std::size_t n = 0;

    const auto out =
        patterns::settle_scan([&] -> bool { return clock.elapsed() >= 20s; },
                              [&] -> std::size_t { return clock.elapsed() >= 20s ? ++n : 0; },
                              1000000,
                              clock.timing(),
                              {});
    CHECK(out.result == patterns::SettleResult::still_changing);
    CHECK(clock.elapsed() >= 50s);
    CHECK(clock.elapsed() < 50s + 1s);
}
