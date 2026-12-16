// Must fail to compile: a matcher that does not return std::expected<std::uintptr_t, std::string>
// is rejected at the call rather than deep inside resolve_scan_entries.
// expect: no matching function for call to 'resolve_scan_entries'

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "games/game_data.hpp"
#include "games/scan.hpp"

namespace {
    struct Addrs {
        std::optional<std::uintptr_t> a;
    };

    constexpr auto k_entries = std::to_array<games::ScanEntry<Addrs>>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "90"},
    });
} // namespace

auto resolve_with_wrong_matcher() -> void {
    (void)games::resolve_scan_entries<Addrs>(
        k_entries,
        [](std::string_view, std::string_view, std::ptrdiff_t) -> std::optional<std::uintptr_t> {
            return std::nullopt;
        });
}
