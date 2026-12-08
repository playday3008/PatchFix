#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <safetyhook/context.hpp>

#include "core/arch.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"
#include "core/util/bitfield.hpp"

using Catch::Matchers::ContainsSubstring;

namespace {
    /// One committed page holding `bytes` and then zeros, made execute-read as code is.
    class CodePage {
      public:
        explicit CodePage(std::span<const std::uint8_t> bytes)
            : m_base(VirtualAlloc(nullptr, k_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {
            REQUIRE(m_base != nullptr);
            std::ranges::copy(bytes, mem::span_at<std::uint8_t>(addr(), k_size).begin());
            DWORD old = 0;
            REQUIRE(VirtualProtect(m_base, k_size, PAGE_EXECUTE_READ, &old) != FALSE);
        }
        CodePage(const CodePage &)                     = delete;
        CodePage(CodePage &&)                          = delete;
        auto operator=(const CodePage &) -> CodePage & = delete;
        auto operator=(CodePage &&) -> CodePage &      = delete;
        ~CodePage() { VirtualFree(m_base, 0, MEM_RELEASE); }

        [[nodiscard]] auto addr() const -> std::uintptr_t {
            return reinterpret_cast<std::uintptr_t>(m_base);
        }

        [[nodiscard]] auto bytes(std::size_t count) const -> std::vector<std::uint8_t> {
            const auto view = mem::span_at<const std::uint8_t>(addr(), count);
            return {view.begin(), view.end()};
        }

        [[nodiscard]] auto protection() const -> DWORD {
            MEMORY_BASIC_INFORMATION info {};
            VirtualQuery(m_base, &info, sizeof(info));
            return info.Protect;
        }

      private:
        static constexpr std::size_t k_size = 4096;

        void *m_base;
    };

    auto addr_of(const auto &buf, std::size_t offset = 0) -> std::uintptr_t {
        return reinterpret_cast<std::uintptr_t>(buf.data()) + offset;
    }

    // A replaying hook that never runs: every install below fails.
    struct NeverRuns {
        static constexpr std::string_view name = "test/NeverRuns";
        static void                       operator()(safetyhook::Context                       &/*regs*/) {}
        static void                       replay(safetyhook::Context                       &/*regs*/) {}
    };

    enum class Three : std::uint8_t { a, b, c, _count };
    enum class Nine : std::uint8_t { _count = 9 };
    enum class Seventeen : std::uint8_t { _count = 17 };
    enum class ThirtyThree : std::uint8_t { _count = 33 };
    enum class Eight : std::uint8_t { _count = 8 };
    enum class SixtyFour : std::uint8_t { _count = 64 };
    enum class Uncounted : std::uint8_t { a };

    namespace bitfield = util::bitfield;

    static_assert(bitfield::counted_enum<Three>);
    static_assert(!bitfield::counted_enum<Uncounted>);
    static_assert(!bitfield::counted_enum<int>);

    static_assert(std::is_same_v<bitfield::mask_t<Three>, std::uint8_t>);
    static_assert(std::is_same_v<bitfield::mask_t<Eight>, std::uint8_t>);
    static_assert(std::is_same_v<bitfield::mask_t<Nine>, std::uint16_t>);
    static_assert(std::is_same_v<bitfield::mask_t<Seventeen>, std::uint32_t>);
    static_assert(std::is_same_v<bitfield::mask_t<ThirtyThree>, std::uint64_t>);

    static_assert(bitfield::bit(Three::a) == 0b001);
    static_assert(bitfield::bit(Three::c) == 0b100);
    static_assert(bitfield::has(0b101, Three::a));
    static_assert(!bitfield::has(0b101, Three::b));
    static_assert(bitfield::has(0b101, Three::c));

    static_assert(bitfield::make(Three::b, Three::_count) == 0b110);
    static_assert(bitfield::make(Three::a, Three::b) == 0b001);
    static_assert(bitfield::make(Three::b, Three::b) == 0);
    static_assert(bitfield::make_all<Three>() == 0b111);
    static_assert(bitfield::make_all<Eight>() == 0xFF);
    static_assert(bitfield::make_all<SixtyFour>() == ~std::uint64_t {0});
} // namespace

TEST_CASE("read_rel sign-extends 1, 2 and 4 byte displacements from the operand's end", "[mem]") {
    const auto rel8 = std::to_array<std::uint8_t>({0x80, 0x7F});
    CHECK(mem::insn::read_rel(addr_of(rel8), 1) == addr_of(rel8) + 1 - 128);
    CHECK(mem::insn::read_rel(addr_of(rel8, 1), 1) == addr_of(rel8, 1) + 1 + 127);

    const auto rel16 = std::to_array<std::uint8_t>({0x00, 0x80, 0xFF, 0x7F});
    CHECK(mem::insn::read_rel(addr_of(rel16), 2) == addr_of(rel16) + 2 - 0x8000);
    CHECK(mem::insn::read_rel(addr_of(rel16, 2), 2) == addr_of(rel16, 2) + 2 + 0x7FFF);

    const auto rel32 =
        std::to_array<std::uint8_t>({0xF0, 0xFF, 0xFF, 0xFF, 0x10, 0x00, 0x00, 0x00});
    CHECK(mem::insn::read_rel(addr_of(rel32)) == addr_of(rel32) + 4 - 16);
    CHECK(mem::insn::read_rel(addr_of(rel32, 4), 4) == addr_of(rel32, 4) + 4 + 16);
}

TEST_CASE("branch_target follows a rel32 call or jump", "[mem]") {
    // call -16, then jmp +0x100.
    const auto code =
        std::to_array<std::uint8_t>({0xE8, 0xF0, 0xFF, 0xFF, 0xFF, 0xE9, 0x00, 0x01, 0x00, 0x00});
    CHECK(mem::insn::branch_target(addr_of(code)) == addr_of(code) + 5 - 16);
    CHECK(mem::insn::branch_target(addr_of(code, 5)) == addr_of(code, 10) + 0x100);
}

TEST_CASE("branch_target reads the pointer an indirect call or jump goes through", "[mem]") {
    constexpr std::uintptr_t target = 0x1234'5678;
    // FF 15 / FF 25 with the operand filled in below, then the pointer at offset 8.
    std::array<std::uint8_t, 8 + sizeof(std::uintptr_t)> code {0xFF, 0x15};
    const auto pointer = std::bit_cast<std::array<std::uint8_t, sizeof(target)>>(target);
    std::ranges::copy(pointer, code.begin() + 8);

#ifdef PATCHFIX_ARCH_X86
    // An absolute [disp32].
    const auto operand = static_cast<std::uint32_t>(addr_of(code, 8));
#elifdef PATCHFIX_ARCH_X64
    // RIP-relative: 2 bytes from the end of the 6-byte instruction.
    constexpr std::uint32_t operand = 2;
#elifdef PATCHFIX_ARCH_ARM64
    static_assert(false, "branch_target has no AArch64 decoder");
#else
#    error Unsupported architecture
#endif
    std::ranges::copy(std::bit_cast<std::array<std::uint8_t, 4>>(operand), code.begin() + 2);

    CHECK(mem::insn::branch_target(addr_of(code)) == target);
    code.at(1) = 0x25;
    CHECK(mem::insn::branch_target(addr_of(code)) == target);
}

TEST_CASE("branch_target rejects anything but those four forms", "[mem]") {
    // nop; push [operand]; inc dword [eax].
    const auto code = std::to_array<std::uint8_t>({0x90, 0xFF, 0x35, 0, 0, 0, 0, 0xFF, 0x00});
    CHECK(mem::insn::branch_target(addr_of(code)) == std::nullopt);
    CHECK(mem::insn::branch_target(addr_of(code, 1)) == std::nullopt);
    CHECK(mem::insn::branch_target(addr_of(code, 7)) == std::nullopt);
}

TEST_CASE("write, nop and ret patch execute-read code and put its protection back", "[mem]") {
    const CodePage page(std::to_array<std::uint8_t>({0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}));
    const auto     addr = page.addr();

    const auto data = std::to_array<std::uint8_t>({0x01, 0x02});
    REQUIRE(mem::write(addr + 1, data.data(), data.size()));
    CHECK(page.bytes(4) == std::vector<std::uint8_t> {0xCC, 0x01, 0x02, 0xCC});
    CHECK(page.protection() == PAGE_EXECUTE_READ);

    REQUIRE(mem::write(addr, std::uint32_t {0x1122'3344}));
    CHECK(page.bytes(5) == std::vector<std::uint8_t> {0x44, 0x33, 0x22, 0x11, 0xCC});

    REQUIRE(mem::nop(addr + 1, 3));
    CHECK(page.bytes(5) == std::vector<std::uint8_t> {0x44, 0x90, 0x90, 0x90, 0xCC});

    REQUIRE(mem::ret(addr));
    CHECK(page.bytes(2) == std::vector<std::uint8_t> {0xC3, 0x90});

    REQUIRE(mem::ret(addr + 2, 0x1234));
    CHECK(page.bytes(6) == std::vector<std::uint8_t> {0xC3, 0x90, 0xC2, 0x34, 0x12, 0xCC});
    CHECK(page.protection() == PAGE_EXECUTE_READ);
}

TEST_CASE("write fails on memory whose protection cannot be changed", "[mem]") {
    void *reserved = VirtualAlloc(nullptr, 4096, MEM_RESERVE, PAGE_NOACCESS);
    REQUIRE(reserved != nullptr);
    const auto byte = std::uint8_t {0x90};

    CHECK_FALSE(mem::write(reinterpret_cast<std::uintptr_t>(reserved), &byte, 1));

    VirtualFree(reserved, 0, MEM_RELEASE);
}

TEST_CASE("make puts the erased instructions back when the hook cannot install", "[mem]") {
    // xor eax, eax; then a lock prefix on nop, which no decoder accepts.
    const CodePage page(std::to_array<std::uint8_t>({0x31, 0xC0, 0xF0, 0x90}));

    auto result = mem::hook::make<NeverRuns>(page.addr(), page.addr() + 2);

    REQUIRE_FALSE(result);
    CHECK_THAT(result.error(), ContainsSubstring("FAILED_TO_DECODE_INSTRUCTION"));
    CHECK(page.bytes(4) == std::vector<std::uint8_t> {0x31, 0xC0, 0xF0, 0x90});
    CHECK(page.protection() == PAGE_EXECUTE_READ);
}
