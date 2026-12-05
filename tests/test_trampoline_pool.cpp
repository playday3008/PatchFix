#include <cstdint>

#include <algorithm>
#include <array>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include <safetyhook/allocator.hpp>
#include <safetyhook/mid_hook.hpp>

#include "core/mem/lifetime.hpp"
#include "core/mem/trampoline_pool.hpp"

namespace {
    constexpr std::uintptr_t k_reach       = mem::trampoline_pool::k_reach;
    constexpr std::uintptr_t k_granularity = 0x1'0000;

    struct ImageRange {
        std::uintptr_t lo;
        std::uintptr_t hi;
    };

    auto test_image() -> ImageRange {
        const auto  base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        const auto *dos  = mem::start_lifetime_as<const IMAGE_DOS_HEADER>(base);
        const auto *nt   = mem::start_lifetime_as<const IMAGE_NT_HEADERS>(
            base + static_cast<std::uintptr_t>(dos->e_lfanew));
        return {.lo = base, .hi = base + nt->OptionalHeader.SizeOfImage};
    }

    auto distance(std::uintptr_t a, std::uintptr_t b) -> std::uintptr_t {
        return a > b ? a - b : b - a;
    }

    // Reserves every free region around [lo, hi] so nothing new can be placed in
    // rel32 reach of it, mirroring an engine that has claimed that range.
    class NearMemoryHog {
        std::vector<void *> regions_;

      public:
        NearMemoryHog(std::uintptr_t lo, std::uintptr_t hi) {
            SYSTEM_INFO si {};
            GetSystemInfo(&si);
            const auto min_addr = reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress);
            const auto max_addr = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);

            const std::uintptr_t start = lo > min_addr + k_reach ? lo - k_reach : min_addr;
            const std::uintptr_t end   = std::min(hi + k_reach, max_addr);

            MEMORY_BASIC_INFORMATION mbi {};
            for (std::uintptr_t p = start; p < end;
                 p = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize) {
                if (VirtualQuery(reinterpret_cast<void *>(p), &mbi, sizeof(mbi)) == 0) {
                    break;
                }
                if (mbi.State != MEM_FREE) {
                    continue;
                }
                const auto region_lo = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
                // Wine backs every reserved page with bookkeeping, so the free
                // region past the top of the reach must not be reserved whole.
                const auto region_hi = std::min<std::uintptr_t>(region_lo + mbi.RegionSize, end);
                const auto aligned   = (region_lo + k_granularity - 1) & ~(k_granularity - 1);
                if (aligned >= region_hi) {
                    continue;
                }
                // VirtualFree in the destructor needs the pointee non-const.
                // NOLINTNEXTLINE(misc-const-correctness)
                if (void *r = VirtualAlloc(reinterpret_cast<void *>(aligned),
                                           region_hi - aligned,
                                           MEM_RESERVE,
                                           PAGE_NOACCESS)) {
                    regions_.push_back(r);
                }
            }
        }

        ~NearMemoryHog() {
            for (void *const r : regions_) {
                VirtualFree(r, 0, MEM_RELEASE);
            }
        }

        NearMemoryHog(const NearMemoryHog &)                     = delete;
        auto operator=(const NearMemoryHog &) -> NearMemoryHog & = delete;
        NearMemoryHog(NearMemoryHog &&)                          = delete;
        auto operator=(NearMemoryHog &&) -> NearMemoryHog &      = delete;
    };

    // A PC-relative load, which a far trampoline cannot relocate, then a return
    // and padding so the hook has room to overwrite. The hook must start with a
    // direct branch into the pool.
#ifdef PATCHFIX_ARCH_X86
    // Unused: x86 keeps no pool and skips these tests.
    alignas(16) std::array<std::uint8_t, 1> g_pc_relative_target {};
#elifdef PATCHFIX_ARCH_X64
    // mov eax, [rip+0]; ret; int3...; the hook starts with jmp rel32 (E9).
    alignas(16) std::array<std::uint8_t, 23> g_pc_relative_target {
        0x8B, 0x05, 0x00, 0x00, 0x00, 0x00, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
        0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
    };
    constexpr std::uint8_t k_direct_branch = 0xE9;
#elifdef PATCHFIX_ARCH_ARM64
    // ldr w0, [pc]; ret; brk #0...; the hook starts with B imm26, whose top
    // byte (little-endian last) is 0b000101xx.
    alignas(16) std::array<std::uint8_t, 24> g_pc_relative_target {
        0x00, 0x00, 0x00, 0x18, 0xC0, 0x03, 0x5F, 0xD6, 0x00, 0x00, 0x20, 0xD4,
        0x00, 0x00, 0x20, 0xD4, 0x00, 0x00, 0x20, 0xD4, 0x00, 0x00, 0x20, 0xD4,
    };
    constexpr std::uint8_t k_direct_branch = 0x14;
#else
#    error Unsupported architecture
#endif

    auto starts_with_direct_branch(const std::uint8_t *code) -> bool {
#ifdef PATCHFIX_ARCH_X86
        static_cast<void>(code);
        return false;
#elifdef PATCHFIX_ARCH_X64
        return code[0] == k_direct_branch;
#elifdef PATCHFIX_ARCH_ARM64
        return (code[3] & 0xFCU) == k_direct_branch;
#else
#    error Unsupported architecture
#endif
    }
} // namespace

TEST_CASE("pool is within branch reach of both ends of the range", "[trampoline_pool]") {
    // On x86 the hog below would exhaust the whole address space.
    if (!mem::trampoline_pool::k_needed) {
        SKIP("no trampoline pool on this architecture");
    }
    const auto image = test_image();

    auto pool = mem::trampoline_pool::reserve(image.lo, image.hi);

    REQUIRE(pool);
    CHECK(distance(*pool, image.lo) <= k_reach);
    CHECK(distance(*pool, image.hi) <= k_reach);
}

TEST_CASE("mid hook on a PC-relative instruction installs after near memory is exhausted",
          "[trampoline_pool]") {
    // On x86 the hog below would exhaust the whole address space.
    if (!mem::trampoline_pool::k_needed) {
        SKIP("no trampoline pool on this architecture");
    }
    const auto image = test_image();
    REQUIRE(mem::trampoline_pool::reserve(image.lo, image.hi));

    auto *target = g_pc_relative_target.data();

    const NearMemoryHog hog(image.lo, image.hi);

    // Without the pool there must be no room left, or this test proves nothing.
    auto fresh = safetyhook::Allocator::create()->allocate_near({target}, 1, k_reach);
    REQUIRE_FALSE(fresh);
    REQUIRE(fresh.error() == safetyhook::Allocator::Error::NO_MEMORY_IN_RANGE);

    auto hook = safetyhook::MidHook::create(target, [](safetyhook::Context &) -> void {});

    REQUIRE(hook);
    CHECK(starts_with_direct_branch(target));
}
