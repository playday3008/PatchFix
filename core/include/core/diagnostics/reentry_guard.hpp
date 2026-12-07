#pragma once

namespace diagnostics {
    /// Sets a re-entry flag for its lifetime, so a fault raised while handling a fault finds it set
    /// and reports nothing. A fault in a callee that a frame above catches unwinds the guard and
    /// clears the flag; whether a fault raised in the guard's own frame does is unspecified.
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
