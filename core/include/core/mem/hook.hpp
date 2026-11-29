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
    /// Register state a hook callback receives. Writes to it take effect when the hooked code
    /// resumes; see `safetyhook::Context` for the stack pointer exception.
    using Registers = safetyhook::Context;

    /// Owns an installed mid-function hook. Destroying it or calling `reset()` removes the hook.
    class MidHook {
        /// Installed hook; empty when default-built, moved from or reset.
        safetyhook::MidHook inner_;

      public:
        MidHook()                                             = default;
        ~MidHook()                                            = default;
        MidHook(const MidHook &)                              = delete;
        auto operator=(const MidHook &) -> MidHook &          = delete;
        MidHook(MidHook &&other) noexcept                     = default;
        auto operator=(MidHook &&other) noexcept -> MidHook & = default;

        /// Takes ownership of a hook SafetyHook has already installed.
        explicit MidHook(safetyhook::MidHook inner) noexcept : inner_(std::move(inner)) {}

        /// Whether this still owns an installed hook.
        explicit operator bool() const { return static_cast<bool>(inner_); }

        /// Removes the hook and frees its SafetyHook stub.
        void reset() { inner_.reset(); }
    };
} // namespace mem

namespace mem::detail {
    /// Creates a SafetyHook mid hook at `addr` that calls `callback`, without recording it in the
    /// patch registry. The error names the SafetyHook failure, and for an out-of-range RIP-relative
    /// instruction also says whether a near allocation at `addr` would succeed.
    [[nodiscard]] auto create_mid_hook(std::uintptr_t addr, void (*callback)(Registers &))
        -> std::expected<safetyhook::MidHook, std::string>;

    /// Installs `diagnostics::guarded_callback<Functor>` at `addr` and records the overwritten
    /// bytes in the patch registry as a `mid_hook` under the current thread's hook name. Shared
    /// body of both `hook::make` overloads.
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
    /// Installs `Functor` as a mid-function hook at `addr` and records it in the patch registry
    /// under the running hook's name. `Functor` runs under an SEH guard: a hardware fault other
    /// than a stack overflow writes a crash report and minidump and disables that callback for the
    /// rest of the session. The error names the SafetyHook failure.
    template<diagnostics::HookCallback Functor>
    [[nodiscard]] auto make(std::uintptr_t addr) -> std::expected<MidHook, std::string> {
        return detail::make_mid_hook<Functor>(addr);
    }

    /// Like the single-address overload, but first overwrites `[addr, end)` with NOPs so `Functor`
    /// can replace those instructions by emulating them. After a fault `Functor::replay` keeps
    /// emulating them. An `end` at or before `addr` erases nothing. Refuses to install if the erase
    /// fails, and puts the original bytes back if the hook then fails to install.
    template<diagnostics::ReplayingHookCallback Functor>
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
