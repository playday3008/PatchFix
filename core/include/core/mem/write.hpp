#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <array>
#include <type_traits>

#include <Windows.h>

#include "core/diagnostics/hook_context.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/protect.hpp"

namespace mem::detail {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"

    // Unprotects the range, records it in the patch registry under the running
    // hook's name, lets fill write the new bytes, then restores protection.
    template<typename Fill>
    [[nodiscard]] auto patch(std::uintptr_t addr, std::size_t size, Fill fill) -> bool {
        auto old = protect(addr, size, PAGE_EXECUTE_READWRITE);
        if (!old) {
            return false;
        }
        auto hook_name = diagnostics::hook_context::name();
        if (!hook_name.empty()) {
            const auto *src = reinterpret_cast<const std::uint8_t *>(addr);
            diagnostics::patch_registry::add(addr,
                                             size,
                                             {src, size},
                                             hook_name,
                                             diagnostics::patch_registry::Type::byte_write);
        }
        fill(reinterpret_cast<void *>(addr));
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(addr), size);
        unprotect(addr, size, *old);
        return true;
    }

#pragma clang diagnostic pop
} // namespace mem::detail

namespace mem {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"

    [[nodiscard]] inline auto write(std::uintptr_t addr, const void *data, std::size_t size)
        -> bool {
        return detail::patch(addr, size, [&](void *dst) -> void { std::memcpy(dst, data, size); });
    }

    template<typename T>
        requires std::is_trivially_copyable_v<T>
    [[nodiscard]] inline auto write(std::uintptr_t addr, T value) -> bool {
        return detail::patch(addr, sizeof(T), [&](void *dst) -> void {
            std::memcpy(dst, &value, sizeof(T));
        });
    }

    template<typename T>
        requires std::is_trivially_copyable_v<T>
    inline auto read(std::uintptr_t addr) -> T {
        return *reinterpret_cast<const T *>(addr);
    }

    [[nodiscard]] inline auto nop(std::uintptr_t addr, std::size_t count) -> bool {
        return detail::patch(addr, count, [&](void *dst) -> void {
            std::memset(dst, insn::op_nop, count);
        });
    }

    [[nodiscard]] inline auto ret(std::uintptr_t addr, std::uint16_t pop = 0) -> bool {
        if (pop == 0) {
            return write<std::uint8_t>(addr, insn::op_ret);
        }
        const std::array<std::uint8_t, 3> bytes {insn::op_retn,
                                                 static_cast<std::uint8_t>(pop & 0xFFU),
                                                 static_cast<std::uint8_t>(pop >> 8U)};
        return write(addr, bytes.data(), bytes.size());
    }

#pragma clang diagnostic pop
} // namespace mem
