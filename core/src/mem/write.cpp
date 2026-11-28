#include "core/mem/write.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <array>
#include <span>
#include <vector>

#include <Windows.h>

#include "core/diagnostics/hook_context.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/protect.hpp"

namespace mem {
    namespace {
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
        const std::vector<std::uint8_t> bytes(count, insn::op_nop);
        return patch(addr, bytes);
    }

    auto ret(std::uintptr_t addr, std::uint16_t pop) -> bool {
        if (pop == 0) {
            const std::array<std::uint8_t, 1> bytes {insn::op_ret};
            return patch(addr, bytes);
        }
        const std::array<std::uint8_t, 3> bytes {insn::op_retn,
                                                 static_cast<std::uint8_t>(pop & 0xFFU),
                                                 static_cast<std::uint8_t>(pop >> 8U)};
        return patch(addr, bytes);
    }
} // namespace mem
