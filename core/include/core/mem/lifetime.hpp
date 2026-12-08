#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <type_traits>
#include <version>

#ifdef __cpp_lib_start_lifetime_as
#    include <memory>
#endif

namespace mem {
#pragma clang diagnostic push
#ifdef __cpp_lib_start_lifetime_as
// The library functions carry no lifetimebound, so clang cannot verify ours through them.
#    pragma clang diagnostic ignored "-Wlifetime-safety-lifetimebound-violation"
#endif
    /// Views the bytes at `p` as a `T` that nothing in this program constructed: a header in a
    /// mapped image, a record the kernel or a Win32 call wrote into a buffer. `p` must be aligned
    /// for `T` and hold `sizeof(T)` bytes, which keep their values. Uses `std::start_lifetime_as`
    /// where the library has it and a plain cast otherwise.
    template<typename T>
        requires std::is_implicit_lifetime_v<T>
    [[nodiscard]] auto start_lifetime_as(void *p [[clang::lifetimebound]]) noexcept -> T * {
#ifdef __cpp_lib_start_lifetime_as
        return std::start_lifetime_as<T>(p);
#else
        return static_cast<T *>(p);
#endif
    }

    /// As above, for read-only bytes.
    template<typename T>
        requires std::is_implicit_lifetime_v<T>
    [[nodiscard]] auto start_lifetime_as(const void *p [[clang::lifetimebound]]) noexcept
        -> const T * {
#ifdef __cpp_lib_start_lifetime_as
        return std::start_lifetime_as<T>(p);
#else
        return static_cast<const T *>(p);
#endif
    }

    /// As above, for a raw address.
    template<typename T>
        requires std::is_implicit_lifetime_v<T>
    [[nodiscard]] auto start_lifetime_as(std::uintptr_t addr) noexcept -> T * {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        return start_lifetime_as<T>(reinterpret_cast<void *>(addr));
    }

// Nor does std::span's constructor, which the array views return through.
#if __has_warning("-Wlifetime-safety-lifetimebound-violation")
#    pragma clang diagnostic ignored "-Wlifetime-safety-lifetimebound-violation"
#endif
    /// Views `count` contiguous `T` at `p`, as `start_lifetime_as` does for one.
    template<typename T>
        requires std::is_implicit_lifetime_v<T>
    [[nodiscard]] auto
        start_lifetime_as_array(void *p [[clang::lifetimebound]], std::size_t count) noexcept
        -> std::span<T> {
#ifdef __cpp_lib_start_lifetime_as
        T *const first = std::start_lifetime_as_array<T>(p, count);
#else
        T *const first = static_cast<T *>(p);
#endif
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
        return {first, count};
#pragma clang diagnostic pop
    }

    /// As above, for read-only bytes.
    template<typename T>
        requires std::is_implicit_lifetime_v<T>
    [[nodiscard]] auto
        start_lifetime_as_array(const void *p [[clang::lifetimebound]], std::size_t count) noexcept
        -> std::span<const T> {
#ifdef __cpp_lib_start_lifetime_as
        const T *const first = std::start_lifetime_as_array<T>(p, count);
#else
        const T *const first = static_cast<const T *>(p);
#endif
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
        return {first, count};
#pragma clang diagnostic pop
    }
#pragma clang diagnostic pop
} // namespace mem
