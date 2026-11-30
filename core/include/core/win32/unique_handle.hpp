#pragma once

#include <type_traits>
#include <utility>

#include <Windows.h>

namespace win32 {
    /// `UniqueHandle` policy for APIs that fail with `nullptr`, such as `CreateEvent`.
    struct NullInvalid {};
    /// `UniqueHandle` policy for APIs that fail with `INVALID_HANDLE_VALUE`, such as `CreateFile`.
    struct NegativeOneInvalid {};

    /// Move-only owner of a `HANDLE`, closed with `CloseHandle`. `Policy` sets which value means
    /// "no handle"; pick the one the creating API returns on failure so that `operator bool` checks
    /// the result directly.
    template<typename Policy = NegativeOneInvalid>
    class UniqueHandle {
        /// The value `Policy` treats as "no handle".
        static auto invalid() noexcept -> HANDLE {
            if constexpr (std::is_same_v<Policy, NullInvalid>) {
                return nullptr;
            } else {
                return INVALID_HANDLE_VALUE;
            }
        }

        /// Owned handle, or `invalid()` when empty.
        HANDLE m_handle = invalid();

      public:
        UniqueHandle() noexcept = default;

        /// Takes ownership of `h`. Passing the policy's invalid value yields an empty owner.
        explicit UniqueHandle(HANDLE h) noexcept : m_handle(h) {}

        /// Closes the handle, if any.
        ~UniqueHandle() { reset(); }

        UniqueHandle(const UniqueHandle &)                     = delete;
        auto operator=(const UniqueHandle &) -> UniqueHandle & = delete;

        /// Takes the handle from `other`, leaving it empty.
        UniqueHandle(UniqueHandle &&other) noexcept
            : m_handle(std::exchange(other.m_handle, invalid())) {}

        /// Closes the current handle, then takes the one from `other` and leaves it empty.
        auto operator=(UniqueHandle &&other) noexcept -> UniqueHandle & {
            if (this != &other) {
                reset();
                m_handle = std::exchange(other.m_handle, invalid());
            }
            return *this;
        }

        /// Closes the handle, if any, and leaves this owner empty.
        void reset() noexcept {
            if (m_handle != invalid()) {
                CloseHandle(m_handle);
                m_handle = invalid();
            }
        }

        /// Gives up ownership without closing. The caller must close the returned handle.
        [[nodiscard]] auto release() noexcept -> HANDLE {
            return std::exchange(m_handle, invalid());
        }

        /// The handle, still owned by this object; `invalid()` when empty.
        [[nodiscard]] auto get() const noexcept -> HANDLE { return m_handle; }

        /// Whether a handle is held, judged by `Policy`.
        [[nodiscard]] explicit operator bool() const noexcept { return m_handle != invalid(); }
    };
} // namespace win32
