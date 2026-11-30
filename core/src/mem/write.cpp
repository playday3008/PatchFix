#include "core/mem/write.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <array>
#include <bit>
#include <span>
#include <vector>

#include <Windows.h>

#include "core/arch.hpp"
#include "core/diagnostics/hook_context.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/mem/protect.hpp"

namespace mem {
    namespace {
#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
        constexpr std::uint8_t op_nop  = 0x90;
        constexpr std::uint8_t op_ret  = 0xC3;
        constexpr std::uint8_t op_retn = 0xC2;
#elifdef PATCHFIX_ARCH_ARM64
        constexpr std::uint32_t op_nop = 0xD503'201F;
        constexpr std::uint32_t op_ret = 0xD65F'03C0;
#else
#    error Unsupported architecture
#endif

        // Unprotects the range, records it in the patch registry under the
        // running hook's name, writes the new bytes, then restores protection.
        auto patch(std::uintptr_t addr, std::span<const std::uint8_t> bytes) -> bool {
            auto old = detail::protect(addr, bytes.size(), PAGE_EXECUTE_READWRITE);
            if (!old) {
                return false;
            }
            auto hook_name = diagnostics::hook_context::name();
            if (!hook_name.empty()) {
                const auto *src = reinterpret_cast<const std::uint8_t *>(addr);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
                const std::span<const std::uint8_t> original {src, bytes.size()};
#pragma clang diagnostic pop
                diagnostics::patch_registry::add(addr,
                                                 bytes.size(),
                                                 original,
                                                 hook_name,
                                                 diagnostics::patch_registry::Type::byte_write);
            }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"
            std::memcpy(reinterpret_cast<void *>(addr), bytes.data(), bytes.size());
#pragma clang diagnostic pop
            FlushInstructionCache(GetCurrentProcess(),
                                  reinterpret_cast<void *>(addr),
                                  bytes.size());
            detail::unprotect(addr, bytes.size(), *old);
            return true;
        }
    } // namespace

    auto write(std::uintptr_t addr, const void *data, std::size_t size) -> bool {
        const auto *src = static_cast<const std::uint8_t *>(data);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
        return patch(addr, {src, size});
#pragma clang diagnostic pop
    }

    auto nop(std::uintptr_t addr, std::size_t count) -> bool {
#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
        const std::vector<std::uint8_t> bytes(count, op_nop);
        return patch(addr, bytes);
#elifdef PATCHFIX_ARCH_ARM64
        // Instructions are 4 aligned bytes; anything else would tear one.
        const auto encoding = std::bit_cast<std::array<std::uint8_t, 4>>(op_nop);
        if (addr % encoding.size() != 0 || count % encoding.size() != 0) {
            return false;
        }
        std::vector<std::uint8_t> bytes;
        bytes.reserve(count);
        for (std::size_t i = 0; i < count; i += encoding.size()) {
            bytes.insert(bytes.end(), encoding.begin(), encoding.end());
        }
        return patch(addr, bytes);
#else
#    error Unsupported architecture
#endif
    }

    auto ret(std::uintptr_t addr, std::uint16_t pop) -> bool {
#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
        if (pop == 0) {
            const std::array<std::uint8_t, 1> bytes {op_ret};
            return patch(addr, bytes);
        }
        const std::array<std::uint8_t, 3> bytes {op_retn,
                                                 static_cast<std::uint8_t>(pop & 0xFFU),
                                                 static_cast<std::uint8_t>(pop >> 8U)};
        return patch(addr, bytes);
#elifdef PATCHFIX_ARCH_ARM64
        // AArch64 has no callee-pops return, so only a plain one can be written.
        const auto bytes = std::bit_cast<std::array<std::uint8_t, 4>>(op_ret);
        if (pop != 0 || addr % bytes.size() != 0) {
            return false;
        }
        return patch(addr, bytes);
#else
#    error Unsupported architecture
#endif
    }
} // namespace mem
