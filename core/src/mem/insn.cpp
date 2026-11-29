#include "core/mem/insn.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <optional>
#include <utility>

#include "core/arch.hpp"

namespace mem::insn {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"

#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
    auto read_rel(std::uintptr_t addr, std::size_t sizeof_operand) -> std::uintptr_t {
        switch (sizeof_operand) {
            case 1: {
                std::int8_t rel = 0;
                // Reads code bytes at a raw address.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                std::memcpy(&rel, reinterpret_cast<const void *>(addr), 1);
                return addr + 1 + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(rel));
            }
            case 2: {
                std::int16_t rel = 0;
                // Reads code bytes at a raw address.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                std::memcpy(&rel, reinterpret_cast<const void *>(addr), 2);
                return addr + 2 + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(rel));
            }
            case 4: {
                std::int32_t rel = 0;
                // Reads code bytes at a raw address.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                std::memcpy(&rel, reinterpret_cast<const void *>(addr), 4);
                return addr + 4 + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(rel));
            }
            default:
                std::unreachable();
        }
    }
#elifdef PATCHFIX_ARCH_ARM64
    auto read_rel(std::uintptr_t addr, std::size_t sizeof_operand) -> std::uintptr_t {
        static_assert(false, "read_rel has x86 operand semantics only");
        static_cast<void>(addr);
        static_cast<void>(sizeof_operand);
        return 0;
    }
#else
#    error Unsupported architecture
#endif

#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
    namespace {
        constexpr std::uint8_t op_call_rel32  = 0xE8;
        constexpr std::uint8_t op_jmp_rel32   = 0xE9;
        constexpr std::uint8_t op_indirect    = 0xFF;
        constexpr std::uint8_t modrm_call_rip = 0x15;
        constexpr std::uint8_t modrm_jmp_rip  = 0x25;
    } // namespace

    auto branch_target(std::uintptr_t addr) -> std::optional<std::uintptr_t> {
        // Reads code bytes at a raw address.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        auto opcode = *reinterpret_cast<const std::uint8_t *>(addr);
        switch (opcode) {
            case op_call_rel32:
            case op_jmp_rel32:
                return read_rel(addr + 1, 4);
            case op_indirect: {
                // Reads code bytes at a raw address.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                auto modrm = *reinterpret_cast<const std::uint8_t *>(addr + 1);
                if (modrm == modrm_call_rip || modrm == modrm_jmp_rip) {
#    ifdef PATCHFIX_ARCH_X86
                    // x86 encodes this form as an absolute [disp32], not RIP-relative.
                    std::uint32_t disp = 0;
                    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                    std::memcpy(&disp, reinterpret_cast<const void *>(addr + 2), sizeof(disp));
                    const std::uintptr_t ptr_addr = disp;
#    elifdef PATCHFIX_ARCH_X64
                    auto ptr_addr = read_rel(addr + 2, 4);
#    else
#        error Unsupported architecture
#    endif
                    std::uintptr_t target = 0;
                    // Reads code bytes at a raw address.
                    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                    std::memcpy(&target, reinterpret_cast<const void *>(ptr_addr), sizeof(target));
                    return target;
                }
                return std::nullopt;
            }
            default:
                return std::nullopt;
        }
    }

#elifdef PATCHFIX_ARCH_ARM64
    auto branch_target(std::uintptr_t addr) -> std::optional<std::uintptr_t> {
        // ponytail: no AArch64 decoder yet. Decode B/BL imm26 and ADRP+LDR+BR
        // thunks here once an ARM64 target needs it.
        static_assert(false, "branch_target has no AArch64 decoder");
        static_cast<void>(addr);
        return std::nullopt;
    }
#else
#    error Unsupported architecture
#endif

#pragma clang diagnostic pop
} // namespace mem::insn
