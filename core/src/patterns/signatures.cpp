#include "core/patterns/signatures.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <expected>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Windows.h>

#include <Hooking.Patterns.h>

#include "core/win32/pe.hpp"

namespace {
    struct ScanRange {
        std::uintptr_t begin = 0;
        std::uintptr_t end   = 0;
    };

    auto find_text_range() -> ScanRange {
        auto text = win32::pe::find_section(nullptr, ".text");
        if (!text) {
            return {};
        }

        std::uintptr_t           scan_begin = 0;
        std::uintptr_t           scan_end   = 0;
        std::uintptr_t           addr       = text->base;
        const std::uintptr_t     limit      = text->end();
        MEMORY_BASIC_INFORMATION mbi;

        while (addr < limit) {
            if (VirtualQuery(reinterpret_cast<const void *>(addr), &mbi, sizeof(mbi)) == 0) {
                break;
            }

            constexpr DWORD exec_mask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                        PAGE_EXECUTE_WRITECOPY;

            if (mbi.State == MEM_COMMIT && (mbi.Protect & exec_mask) != 0) {
                auto region_start = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
                auto region_end   = region_start + mbi.RegionSize;
                if (scan_begin == 0) {
                    scan_begin = region_start;
                }
                scan_end = region_end;
            }

            addr = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        }

        return {.begin = scan_begin, .end = scan_end};
    }
} // namespace

namespace {
    /// The cached range lives behind a lock because `refresh_text_range()` may replace it while
    /// a scan on another thread reads it.
    auto cached_range(bool refresh) -> ScanRange {
        static std::mutex                  lock;
        static std::optional<ScanRange>    range;
        const std::scoped_lock<std::mutex> guard(lock);
        if (refresh || !range) {
            range = find_text_range();
        }
        return *range;
    }

    auto text_pattern(std::string_view pat_str) -> hook::pattern {
        const auto range = cached_range(false);
        return (range.begin != 0) ? hook::make_range_pattern(range.begin, range.end, pat_str)
                                  : hook::pattern(pat_str);
    }
} // namespace

auto patterns::find_unique(std::string_view name, std::string_view pat_str, std::ptrdiff_t offset)
    -> std::expected<std::uintptr_t, std::string> {
    auto pattern = text_pattern(pat_str);

    if (pattern.size() != 1) {
        return std::unexpected(std::format("Pattern {}: {} (found {})",
                                           name,
                                           pattern.size() == 0 ? "NOT FOUND" : "AMBIGUOUS",
                                           pattern.size()));
    }
    return reinterpret_cast<std::uintptr_t>(pattern.get_first(offset));
}

auto patterns::find_all(std::string_view pat_str, std::ptrdiff_t offset)
    -> std::vector<std::uintptr_t> {
    auto                        pattern = text_pattern(pat_str);
    std::vector<std::uintptr_t> found;
    found.reserve(pattern.size());
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        found.push_back(reinterpret_cast<std::uintptr_t>(pattern.get(i).get<void>(offset)));
    }
    std::ranges::sort(found);
    return found;
}

void patterns::refresh_text_range() {
    (void)cached_range(true);
}

namespace {
    constexpr std::size_t fingerprint_sample = 16;

    /// Copies the sample at `p` under SEH: a page can be decommitted or reprotected between the
    /// `VirtualQuery` and the read. Kept free of objects with destructors, which `__try` cannot
    /// unwind.
    /// A fault caught here still shows up as a crash report in the log: the crash handler's
    /// vectored handler runs before this `__except` and sees a fault inside the plugin.
    __declspec(noinline) auto
        read_sample(std::uintptr_t p, std::array<std::uint8_t, fingerprint_sample> &out) -> bool {
        __try {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
            const std::span<const volatile std::uint8_t> src(
                reinterpret_cast<const volatile std::uint8_t *>(p),
                fingerprint_sample);
#pragma clang diagnostic pop
            std::ranges::copy(src, out.begin());
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }
} // namespace

auto patterns::text_fingerprint() -> std::uint64_t {
    constexpr std::uint64_t fnv_prime    = 0x100000001B3ULL;
    constexpr std::uint64_t fault_marker = 0xDEADFA17DEADFA17ULL;
    constexpr std::size_t   page         = 0x1000;
    constexpr std::size_t   sample       = fingerprint_sample;

    auto text = win32::pe::find_section(nullptr, ".text");
    if (!text) {
        return 0;
    }

    std::uint64_t hash = 0xCBF29CE484222325ULL;
    const auto    mix  = [&](std::uint64_t v) -> void {
        hash = (hash ^ v) * fnv_prime;
    };

    std::uintptr_t           addr  = text->base;
    const std::uintptr_t     limit = text->end();
    MEMORY_BASIC_INFORMATION mbi;
    while (addr < limit) {
        if (VirtualQuery(reinterpret_cast<const void *>(addr), &mbi, sizeof(mbi)) == 0) {
            break;
        }
        const auto region_start = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const auto region_end   = region_start + static_cast<std::uintptr_t>(mbi.RegionSize);

        // The layout changes as a decryptor commits pages and flips their protection.
        mix(region_start);
        mix(mbi.RegionSize);
        mix((static_cast<std::uint64_t>(mbi.State) << 32U) |
            static_cast<std::uint64_t>(mbi.Protect));

        constexpr DWORD readable = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                   PAGE_EXECUTE_WRITECOPY | PAGE_READONLY | PAGE_READWRITE |
                                   PAGE_WRITECOPY;
        if (mbi.State == MEM_COMMIT && (mbi.Protect & readable) != 0 &&
            (mbi.Protect & PAGE_GUARD) == 0) {
            const auto from = std::max(region_start, text->base);
            const auto to   = std::min(region_end, limit);
            for (std::uintptr_t p = from; p + sample <= to; p += page) {
                std::array<std::uint8_t, sample> bytes {};
                if (!read_sample(p, bytes)) {
                    mix(fault_marker);
                    continue;
                }
                for (const auto b : bytes) {
                    mix(b);
                }
            }
        }
        addr = region_end;
    }
    return hash;
}
