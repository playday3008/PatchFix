#pragma once

namespace diagnostics {
    /// Sets a re-entry flag for its lifetime, so a fault raised while handling a fault finds it set
    /// and reports nothing. An SEH fault that unwinds past the guard runs no destructor and leaves
    /// the flag set.
    class ReentryGuard {
      public:
        explicit ReentryGuard(bool &flag) noexcept : m_flag(&flag) { *m_flag = true; }
        ~ReentryGuard() { *m_flag = false; }
        ReentryGuard(const ReentryGuard &)                     = delete;
        ReentryGuard(ReentryGuard &&)                          = delete;
        auto operator=(const ReentryGuard &) -> ReentryGuard & = delete;
        auto operator=(ReentryGuard &&) -> ReentryGuard &      = delete;

      private:
        bool *m_flag;
    };
} // namespace diagnostics
