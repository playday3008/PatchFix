#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>

namespace mem::protect {
    /// How `mem::write`, `nop` and `ret` lift page protection. `nt_protect` calls
    /// `NtProtectVirtualMemory` with a real process handle, which VMProtect's hook forwards instead
    /// of denying writes over its CRC table; it has no `VirtualProtect` fallback.
    enum class Method : std::uint8_t {
        virtual_protect, ///< `VirtualProtect`; the default until `set_method` changes it.
        nt_protect,      ///< `NtProtectVirtualMemory` on a handle from `OpenProcess`.
    };

    /// Selects the method for every later patch; thread-safe. `nt_protect` resolves
    /// `NtProtectVirtualMemory` and opens the process handle here, once.
    void set_method(Method method);

    /// The method currently selected; thread-safe.
    auto method() -> Method;
} // namespace mem::protect

namespace mem::detail {
    /// Sets `new_protect`, a `PAGE_*` value, on `[addr, addr + size)` through the selected
    /// method. Returns the previous protection, or `std::nullopt` if the call failed or, under
    /// `nt_protect`, the function or process handle could not be obtained.
    auto protect(std::uintptr_t addr, std::size_t size, std::uint32_t new_protect)
        -> std::optional<std::uint32_t>;

    /// Puts back `old_protect`, as returned by `protect()`, on the same range through the method
    /// selected now. A failure is ignored.
    void unprotect(std::uintptr_t addr, std::size_t size, std::uint32_t old_protect);
} // namespace mem::detail
