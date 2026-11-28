#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <expected>
#include <string>
#include <utility>
#include <vector>

#include <safetyhook/context.hpp>
#include <safetyhook/mid_hook.hpp>

#include "core/diagnostics/hook_context.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/diagnostics/seh_guard.hpp"
#include "core/mem/write.hpp"

namespace mem {
    using Registers = safetyhook::Context;

    class MidHook {
        safetyhook::MidHook inner_;

      public:
        MidHook()                                             = default;
        ~MidHook()                                            = default;
        MidHook(const MidHook &)                              = delete;
        auto operator=(const MidHook &) -> MidHook &          = delete;
        MidHook(MidHook &&other) noexcept                     = default;
        auto operator=(MidHook &&other) noexcept -> MidHook & = default;

        explicit MidHook(safetyhook::MidHook inner) noexcept : inner_(std::move(inner)) {}

        explicit operator bool() const { return static_cast<bool>(inner_); }

        void reset() { inner_.reset(); }
    };
} // namespace mem

namespace mem::detail {
    [[nodiscard]] auto create_mid_hook(std::uintptr_t addr, void (*callback)(Registers &))
        -> std::expected<safetyhook::MidHook, std::string>;

    template<diagnostics::HookCallback Functor>
    [[nodiscard]] auto make_mid_hook(std::uintptr_t addr) -> std::expected<MidHook, std::string> {
        auto result = create_mid_hook(addr, diagnostics::guarded_callback<Functor>);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        diagnostics::patch_registry::add(addr,
                                         result->original_bytes().size(),
                                         result->original_bytes(),
                                         diagnostics::hook_context::name(),
                                         diagnostics::patch_registry::Type::mid_hook);
        return MidHook(std::move(*result));
    }
} // namespace mem::detail

namespace mem::hook {
    template<diagnostics::HookCallback Functor>
    [[nodiscard]] auto make(std::uintptr_t addr) -> std::expected<MidHook, std::string> {
        return detail::make_mid_hook<Functor>(addr);
    }

    template<diagnostics::HookCallback Functor>
    [[nodiscard]] auto make(std::uintptr_t addr, std::uintptr_t end)
        -> std::expected<MidHook, std::string> {
        // Callers that pass an end emulate the instructions they erase. If the
        // erase fails the originals still run and the functor's emulation runs on
        // top, applying the transform twice, so refuse to install instead.
        const std::size_t         size = end > addr ? end - addr : 0;
        std::vector<std::uint8_t> saved(size);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"
        std::memcpy(saved.data(), reinterpret_cast<const void *>(addr), size);
#pragma clang diagnostic pop
        if (size != 0 && !nop(addr, size)) {
            return std::unexpected("MidHook: failed to erase the replaced instructions");
        }
        auto result = detail::make_mid_hook<Functor>(addr);
        // Without the hook nothing emulates the erased instructions, so put them back.
        if (!result && size != 0 && !write(addr, saved.data(), size)) {
            return std::unexpected(result.error() +
                                   "; restoring the erased instructions also failed");
        }
        return result;
    }
} // namespace mem::hook
