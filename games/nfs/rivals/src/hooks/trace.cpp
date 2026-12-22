#include "games/nfs/rivals/hooks/trace.hpp"

#include <cstddef>
#include <cstdint>

#include <atomic>
#include <bit>
#include <chrono>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/diagnostics/minidump.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/callback_lock.hpp"
#include "games/nfs/rivals/entry_check.hpp"
#include "games/nfs/rivals/hooks/movie_player_lock.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        /// Shortest gap between two log lines for the same UI message type.
        constexpr std::int64_t k_ui_message_period_ms = 250;
        /// Gap between two lines reporting the main object's local server.
        constexpr std::int64_t k_server_period_ms = 1000;
        /// How long the main update may make no progress before the watchdog writes a dump.
        constexpr auto k_stall_limit = std::chrono::seconds(15);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_dispatch_hook;
        mem::MidHook g_shown_hook;
        mem::MidHook g_tab_hook;
        mem::MidHook g_area_hook;

        CallbackMutex<std::mutex> g_types_mutex;
#pragma clang diagnostic pop

        std::atomic<std::int64_t> g_server_last {0};

        auto now_ms() -> std::int64_t {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
        }

        /// Owns the watchdog thread. A `std::jthread` joins in its destructor, which would run
        /// under the loader lock at process detach, where a thread that still needs that lock
        /// (spdlog, a dump) can never finish; and on process exit the thread is already gone. So
        /// the destructor asks the thread to stop and gives up ownership, as `DllMain` does for
        /// the init thread.
        class WatchdogOwner {
          public:
            template<typename Fn>
            void start(Fn &&fn) {
                thread_ = std::make_unique<std::jthread>(std::forward<Fn>(fn));
            }

            WatchdogOwner()                                          = default;
            WatchdogOwner(const WatchdogOwner &)                     = delete;
            WatchdogOwner(WatchdogOwner &&)                          = delete;
            auto operator=(const WatchdogOwner &) -> WatchdogOwner & = delete;
            auto operator=(WatchdogOwner &&) -> WatchdogOwner &      = delete;
            ~WatchdogOwner() {
                if (thread_) {
                    thread_->request_stop();
                    std::ignore = thread_.release();
                }
            }

          private:
            std::unique_ptr<std::jthread> thread_;
        };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        WatchdogOwner g_watchdog;
#pragma clang diagnostic pop

        template<typename T>
        auto addr(const T *object) -> std::uintptr_t {
            return std::bit_cast<std::uintptr_t>(object);
        }

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // Reads a C string of at most 160 characters; `-` for a null pointer.
        auto cstr(std::uintptr_t ptr) -> std::string {
            if (ptr == 0) {
                return "-";
            }
            std::string out;
            for (std::uintptr_t i = 0; i < 160; ++i) {
                const auto c = mem::read<char>(ptr + i);
                if (c == '\0') {
                    break;
                }
                out.push_back(c);
            }
            return out;
        }

        // Class name of a reflected object, through its getType() in vtable slot 0.
        auto class_name(std::uintptr_t object) -> std::string {
            if (object == 0) {
                return "-";
            }
            using GetType   = std::uintptr_t (*)(std::uintptr_t);
            const auto type = reinterpret_cast<GetType>(
                mem::read<std::uintptr_t>(mem::read<std::uintptr_t>(object)))(object);
            return cstr(mem::read<std::uintptr_t>(mem::read<std::uintptr_t>(type)));
        }

        // Logs the menu root's state whenever it differs from the last state logged. Shares
        // g_types_mutex, since messages may be dispatched from more than one thread.
        void log_menu_root_changes() {
            struct State {
                // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
                std::uintptr_t root {};
                std::uint8_t   shown {};
                std::uint8_t   garage {};
                std::uint32_t  tab {};
                // NOLINTEND(misc-non-private-member-variables-in-classes)
                auto operator==(const State &) const -> bool = default;
            };
            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_types_mutex);
            static State                                      last;
            State                                             now {.root = menu_root()};
            if (now.root != 0) {
                const auto &root =
                    *mem::start_lifetime_as<const fb::ClientUIMenuRootWidgetEntity>(now.root);
                now.shown        = root.Shown;
                const void *data = root.Data;
                // The menu root's data is a UIMenuRootWidgetEntityData.
                now.garage =
                    data != nullptr
                        ? static_cast<std::uint8_t>(
                              mem::start_lifetime_as<const fb::UIMenuRootWidgetEntityData>(data)
                                  ->IsInGarage)
                        : 0;
                now.tab = root.Tab;
            }
            if (now == last) {
                return;
            }
            last = now;
            logger::get()->info(
                "[Trace] menu root {:#x} shown={} in_garage={} tab={} submenu={}",
                now.root,
                now.shown,
                now.garage,
                now.tab,
                now.root != 0
                    ? class_name(addr(
                          mem::start_lifetime_as<const fb::ClientUIMenuRootWidgetEntity>(now.root)
                              ->SubMenu))
                    : "-");
        }

        // Every Trace callback opens its CallbackScope first thing, and after a fault lets go of
        // the message type lock.
        struct TraceCallback {
            static void on_fault() { release_after_fault(); }
        };

        // UI widget setShown entry: widget in rcx, new state in dl. Logs real changes only.
        struct WidgetShown : TraceCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (!tracing()) {
                    return;
                }
                const std::uintptr_t widget = regs.rcx;
                const auto           shown  = static_cast<std::uint8_t>(regs.rdx & 0xFFU);
                if (mem::start_lifetime_as<const fb::ClientRaceUIWidgetEntity>(widget)->Shown ==
                    shown) {
                    return;
                }
                logger::get()->info("[Trace] widget {} {:#x} {}",
                                    class_name(widget),
                                    widget,
                                    shown != 0 ? "shown" : "hidden");
            }
        };

        // Menu root selectTab entry: root in rcx, submenu in rdx.
        struct MenuSelectTab : TraceCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (tracing()) {
                    logger::get()->info("[Trace] menu {:#x} select tab {}",
                                        regs.rcx,
                                        class_name(regs.rdx));
                }
            }
        };

        // Last log time per message type (TypeInfo), guarded by g_types_mutex; absent means the
        // type was never logged.
        auto last_logged() -> std::unordered_map<std::uintptr_t, std::int64_t> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<std::uintptr_t, std::int64_t> instance;
#pragma clang diagnostic pop
            return instance;
        }

        // Whether a message of `type` named `type_name` dispatched at `now` gets a log line: UI
        // messages at most every k_ui_message_period_ms, every other type only the first time.
        auto should_log(std::uintptr_t type, std::string_view type_name, std::int64_t now) -> bool {
            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_types_mutex);
            const auto [it, inserted] = last_logged().try_emplace(type, now);
            if (inserted) {
                return true;
            }
            if (!type_name.starts_with("UI") || now - it->second < k_ui_message_period_ms) {
                return false;
            }
            it->second = now;
            return true;
        }

        void log_server_now_and_then(std::int64_t now) {
            auto prev = g_server_last.load(std::memory_order_relaxed);
            if (now - prev < k_server_period_ms ||
                !g_server_last.compare_exchange_strong(prev, now, std::memory_order_relaxed)) {
                return;
            }
            const auto main = last_main();
            logger::get()->info(
                "[Trace] main {:#x} server={:#x} paused={}",
                main,
                main != 0 ? addr(mem::start_lifetime_as<const fb::GameMain>(main)->Server) : 0,
                main != 0 ? mem::start_lifetime_as<const fb::GameMain>(main)->Paused : 0xFF);
        }

        // Message manager immediate dispatch, message in rdx.
        struct MessageDispatch : TraceCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (!tracing()) {
                    return;
                }
                const auto           now     = now_ms();
                const std::uintptr_t message = regs.rdx;
                const auto           vtable  = mem::read<std::uintptr_t>(message);
                using GetType                = std::uintptr_t (*)(std::uintptr_t);
                const auto type =
                    reinterpret_cast<GetType>(mem::read<std::uintptr_t>(vtable))(message);
                const auto type_name =
                    cstr(mem::read<std::uintptr_t>(mem::read<std::uintptr_t>(type)));
                if (should_log(type, type_name, now)) {
                    logger::get()->info(
                        "[Trace] message {} category={:#x} type={:#x} tid={}",
                        type_name,
                        mem::start_lifetime_as<const fb::Message>(message)->Category,
                        mem::start_lifetime_as<const fb::Message>(message)->Type,
                        GetCurrentThreadId());
                }
                log_server_now_and_then(now);
                log_menu_root_changes();
            }
        };

        /// Bytes of a stale area entry logged, covering its bounding box (+0xE8) and tree node
        /// (+0x100).
        constexpr std::size_t k_area_entry_dump = 0x120;
        /// Bytes of an area entry's object the rebuild reads, up to its Value.
        constexpr std::size_t k_area_object_fields =
            offsetof(fb::AreaObject, Value) + sizeof(fb::AreaObject::Value);

        constexpr auto hex_digit(unsigned value) -> char {
            return static_cast<char>(value < 10 ? '0' + value : 'a' + (value - 10));
        }

        auto hex_bytes(std::uintptr_t addr, std::size_t size) -> std::string {
            std::string out;
            out.reserve(size * 3);
            for (std::size_t i = 0; i < size; ++i) {
                const auto byte = mem::read<std::uint8_t>(addr + i);
                if (i != 0) {
                    out.push_back(i % 16 == 0 ? '|' : ' ');
                }
                out.push_back(hex_digit(byte >> 4U));
                out.push_back(hex_digit(byte & 0xFU));
            }
            return out;
        }

        // NavPower area tree rebuild, before reading the object of the area entry in r14. Logs the
        // entry, once per entry, when that object is no longer committed: the game is about to
        // fault on it.
        struct AreaEntryLoad : TraceCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope                scope;
                static std::atomic<std::uintptr_t> last_entry {0};
                const std::uintptr_t               entry = regs.r14;
                const auto                         object =
                    addr(mem::start_lifetime_as<const fb::AreaEntry>(entry)->Object);
                if (!tracing() || readable(object, k_area_object_fields) ||
                    last_entry.exchange(entry, std::memory_order_relaxed) == entry) {
                    return;
                }
                const auto image  = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
                const auto vtable = mem::read<std::uintptr_t>(entry);
                logger::get()->warn(
                    "[Trace] stale area entry {:#x} (slot {} of {} in tree {:#x}, tid={}): object "
                    "{:#x} not committed, vtable {:#x} (exe+{:#x})",
                    entry,
                    static_cast<std::uint32_t>(regs.rbx),
                    mem::start_lifetime_as<const fb::AreaTree>(regs.rdi)->Count,
                    regs.rdi,
                    GetCurrentThreadId(),
                    object,
                    vtable,
                    vtable - image);
                if (readable(entry, k_area_entry_dump)) {
                    logger::get()->warn("[Trace] stale area entry bytes: {}",
                                        hex_bytes(entry, k_area_entry_dump));
                }
                logger::get()->flush();
            }
        };

        // Writes one minidump of every thread when the main update, counted by the pause hook,
        // stops advancing for k_stall_limit while tracing, and logs when it moves again.
        void watch_main_update(const std::stop_token &stop) {
            using clock      = std::chrono::steady_clock;
            auto last_frames = main_frame_count();
            auto last_change = clock::now();
            bool dumped      = false;
            while (!stop.stop_requested()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                const auto frames = main_frame_count();
                const auto now    = clock::now();
                if (frames != last_frames) {
                    if (dumped) {
                        logger::get()->warn(
                            "[Trace] main update moving again after {}s",
                            std::chrono::duration_cast<std::chrono::seconds>(now - last_change)
                                .count());
                    }
                    last_frames = frames;
                    last_change = now;
                    dumped      = false;
                    continue;
                }
                if (frames == 0 || dumped || now - last_change < k_stall_limit || !tracing()) {
                    continue;
                }
                dumped = true;
                logger::get()->warn("[Trace] main update stalled for {}s at frame {}, writing a "
                                    "minidump of all threads",
                                    k_stall_limit.count(),
                                    frames);
                log_movie_poll_state();
                logger::get()->flush();
                diagnostics::minidump::write(nullptr);
            }
        }
    } // namespace

    auto readable(std::uintptr_t addr, std::size_t size) -> bool {
        MEMORY_BASIC_INFORMATION info {};
        if (VirtualQuery(reinterpret_cast<const void *>(addr), &info, sizeof(info)) == 0) {
            return false;
        }
        constexpr DWORD k_readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                     PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                     PAGE_EXECUTE_WRITECOPY;
        const auto      end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
        return info.State == MEM_COMMIT && (info.Protect & k_readable) != 0 &&
               (info.Protect & PAGE_GUARD) == 0 && addr + size <= end;
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::TraceHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        if (!nr::entry_matches(addrs.message_dispatch.value(),
                               games::game_data<games::nfs::Rivals>::message_dispatch_entry)) {
            logger::get()->error("NFSRivals TraceHook: message dispatch entry not as expected");
            return false;
        }
        auto result = mem::hook::make<nr::MessageDispatch>(addrs.message_dispatch.value());
        if (!result) {
            logger::get()->error("NFSRivals TraceHook: {}", result.error());
            return false;
        }
        nr::g_dispatch_hook = std::move(*result);

        nr::resolve_menu_root(addrs.menu_root_clear.value());
        auto shown = mem::hook::make<nr::WidgetShown>(addrs.widget_set_shown.value());
        auto tab   = mem::hook::make<nr::MenuSelectTab>(addrs.menu_select_tab.value());
        if (!shown || !tab) {
            logger::get()->error("NFSRivals TraceHook: {}", !shown ? shown.error() : tab.error());
            nr::g_dispatch_hook.reset();
            return false;
        }
        nr::g_shown_hook = std::move(*shown);
        nr::g_tab_hook   = std::move(*tab);
        if (addrs.area_entry_load) {
            auto area = mem::hook::make<nr::AreaEntryLoad>(*addrs.area_entry_load);
            if (area) {
                nr::g_area_hook = std::move(*area);
            } else {
                logger::get()->warn("NFSRivals TraceHook: area entry probe: {}", area.error());
            }
        }
        nr::g_watchdog.start(nr::watch_main_update);
        logger::get()->info("NFSRivals TraceHook: installed ({})",
                            nr::registry().config<nr::TraceHook>().trace.get() ? "tracing"
                                                                               : "idle");
        return true;
    }
} // namespace hooks
