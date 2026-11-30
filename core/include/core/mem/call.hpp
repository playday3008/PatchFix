#pragma once

#include <cstdint>

#include <utility>

namespace mem {
    /// Calls the function at `addr` as `Sig`, which may carry a calling convention, for example
    /// `int __thiscall(void *, int)`. No checks: `addr` must point at code with that signature.
    template<typename Sig, typename... Args>
    auto invoke(std::uintptr_t addr, Args &&...args) -> decltype(auto) {
        return reinterpret_cast<Sig *>(addr)(std::forward<Args>(args)...);
    }
} // namespace mem
