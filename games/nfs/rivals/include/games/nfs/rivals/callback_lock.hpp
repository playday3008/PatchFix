#pragma once

#include <cassert>
#include <cstdint>

#include <vector>

namespace games::nfs::rivals {
    namespace detail {
        /// A lock this thread holds through a `CallbackMutex`.
        struct HeldLock {
            void *mutex {};
            void (*unlock)(void *) {};
            std::uint32_t depth {}; ///< `CallbackScope`s open on this thread when it was taken.
        };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunique-object-duplication"
        inline thread_local std::uint32_t t_callback_depth = 0;
#pragma clang diagnostic pop

        /// This thread's `CallbackMutex` locks, oldest first.
        inline auto held() -> std::vector<HeldLock> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wunique-object-duplication"
            thread_local std::vector<HeldLock> instance;
#pragma clang diagnostic pop
            return instance;
        }
    } // namespace detail

    /// Opens a hook callback whose `on_fault` calls `release_after_fault()`. It must be the
    /// callback's first statement, so that wherever the callback faults its scope is open.
    /// `release_after_fault()` asserts that a scope is open: that catches a missing scope, not one
    /// opened too late.
    class CallbackScope {
      public:
        CallbackScope() noexcept { ++detail::t_callback_depth; }
        ~CallbackScope() { --detail::t_callback_depth; }

        CallbackScope(const CallbackScope &)                     = delete;
        CallbackScope(CallbackScope &&)                          = delete;
        auto operator=(const CallbackScope &) -> CallbackScope & = delete;
        auto operator=(CallbackScope &&) -> CallbackScope &      = delete;
    };

    /// A `Mutex` whose every lock notes the `CallbackScope` it was taken in, so that
    /// `release_after_fault()` can unlock what a faulted callback held: SEH does not run the
    /// destructors of the lock guards it skips. A recursive mutex is unlocked once per lock taken.
    template<typename Mutex>
    class CallbackMutex {
      public:
        void lock() {
            mutex_.lock();
            detail::held().push_back(
                {.mutex = this, .unlock = &unlock_only, .depth = detail::t_callback_depth});
        }

        auto try_lock() -> bool {
            if (!mutex_.try_lock()) {
                return false;
            }
            detail::held().push_back(
                {.mutex = this, .unlock = &unlock_only, .depth = detail::t_callback_depth});
            return true;
        }

        void unlock() {
            auto &held = detail::held();
            for (auto it = held.end(); it != held.begin();) {
                --it;
                if (it->mutex == this) {
                    held.erase(it);
                    break;
                }
            }
            mutex_.unlock();
        }

      private:
        static void unlock_only(void *self) { static_cast<CallbackMutex *>(self)->mutex_.unlock(); }

        Mutex mutex_;
    };

    /// From the `on_fault` of a callback opened with `CallbackScope`, on the faulting thread:
    /// unlocks every `CallbackMutex` lock that callback, or one it ran, still holds, and closes its
    /// scope. Locks its callers hold, and locks taken outside any scope, stay held.
    inline void release_after_fault() {
        assert(detail::t_callback_depth > 0 && "on_fault without an open CallbackScope");
        // Locks are held in the order taken, and every lock taken since the faulting callback
        // opened its scope was taken at its depth or deeper; earlier ones are its callers' (a
        // nested callback that faulted before has already dropped its own).
        auto      &held  = detail::held();
        const auto depth = detail::t_callback_depth;
        while (!held.empty() && held.back().depth >= depth) {
            const detail::HeldLock lock = held.back();
            held.pop_back();
            lock.unlock(lock.mutex);
        }
        --detail::t_callback_depth;
    }
} // namespace games::nfs::rivals
