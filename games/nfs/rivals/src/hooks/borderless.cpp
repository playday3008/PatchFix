#include "games/nfs/rivals/hooks/borderless.hpp"

#include <cstdint>

#include <atomic>
#include <optional>
#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/lifetime.hpp"
#include "core/win32/module.hpp"

#include "games/nfs/rivals/hooks/settings_override.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        // Window state: only the window's own thread, in its WndProc, reads or writes it.
        HWND g_hwnd    = nullptr;
        bool g_applied = false; ///< The window has the borderless style.
        /// A refit was asked for while the window was minimized; it runs once the window is
        /// restored.
        bool g_refit_pending = false;

        /// The window as the game had it before borderless was applied.
        struct SavedWindow {
            DWORD           style {};
            DWORD           ex_style {};
            WINDOWPLACEMENT placement {};
        };

        SavedWindow g_saved;

        // Set at install, read on any thread.
        std::atomic<HWND> g_posted_hwnd {nullptr}; ///< Window to post refits to, once seen.
        UINT              g_refit_message = 0;     ///< Registered message: reconcile the window.

        // Fullscreen setting: only the renderer's present touches the tracker; the profile save
        // reads what it publishes.
        TrackedSetting<bool>     g_fullscreen;
        std::atomic<bool>        g_forcing {false};      ///< Present holds Fullscreen off.
        std::atomic<std::int8_t> g_game_fullscreen {-1}; ///< The player's choice, -1 unknown.
        /// Value the game last passed to the renderer's setFullscreen, for present to record;
        /// -1 once recorded.
        std::atomic<std::int8_t> g_set_fullscreen {-1};
        /// DxDisplaySettings last seen by present, null before; read by the window's thread.
        std::atomic<const fb::DxDisplaySettings *> g_display_settings {nullptr};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_wndproc_hook;
        mem::MidHook g_present_hook;
        mem::MidHook g_save_hook;
        mem::MidHook g_set_fullscreen_hook;
#pragma clang diagnostic pop

        auto enabled() -> bool {
            auto &reg = registry();
            return reg.enabled<BorderlessHook>() && reg.config<BorderlessHook>().borderless.get();
        }

        auto monitor_rect(HMONITOR monitor) -> RECT {
            MONITORINFO info {};
            info.cbSize = sizeof(info);
            GetMonitorInfoW(monitor, &info);
            return info.rcMonitor;
        }

        auto monitor_rect(HWND hwnd) -> RECT {
            return monitor_rect(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
        }

        constexpr DWORD k_frame_styles    = DWORD {WS_CAPTION} | DWORD {WS_THICKFRAME} |
                                            DWORD {WS_SYSMENU} | DWORD {WS_MINIMIZEBOX} |
                                            DWORD {WS_MAXIMIZEBOX};
        constexpr DWORD k_frame_ex_styles = DWORD {WS_EX_DLGMODALFRAME} | DWORD {WS_EX_CLIENTEDGE} |
                                            DWORD {WS_EX_STATICEDGE} | DWORD {WS_EX_WINDOWEDGE};

        auto window_style(HWND hwnd, int index) -> DWORD {
            return static_cast<DWORD>(GetWindowLongPtrA(hwnd, index));
        }

        // Window rect for the saved window at `normal`'s position, with a client area of the
        // resolution the player chose, which may have changed while borderless; `normal` while
        // that resolution is not known.
        auto chosen_rect(const RECT &normal) -> RECT {
            const auto *const settings = g_display_settings.load(std::memory_order_relaxed);
            if (settings == nullptr) {
                return normal;
            }
            // The resolution the player chose in the options menu.
            const std::uint32_t width  = settings->FullscreenWidth;
            const std::uint32_t height = settings->FullscreenHeight;
            if (width == 0 || height == 0) {
                return normal;
            }
            RECT rect {
                .left   = 0,
                .top    = 0,
                .right  = static_cast<LONG>(width),
                .bottom = static_cast<LONG>(height),
            };
            if (AdjustWindowRectEx(&rect, g_saved.style, FALSE, g_saved.ex_style) == FALSE) {
                return normal;
            }
            return RECT {
                .left   = normal.left,
                .top    = normal.top,
                .right  = normal.left + (rect.right - rect.left),
                .bottom = normal.top + (rect.bottom - rect.top),
            };
        }

        // Puts back the styles and placement saved before borderless was applied, with the client
        // area sized to the resolution the player chose. The renderer rebuilds its windowed
        // buffers from that client area, and enters exclusive fullscreen from there if the player
        // chose it. The window stays minimized if it is, and is otherwise shown in its normal
        // state, even if it was captured minimized.
        void restore(HWND hwnd) {
            SetWindowLongPtrA(hwnd, GWL_STYLE, LONG_PTR {g_saved.style});
            SetWindowLongPtrA(hwnd, GWL_EXSTYLE, LONG_PTR {g_saved.ex_style});
            WINDOWPLACEMENT placement  = g_saved.placement;
            placement.flags            = 0;
            placement.rcNormalPosition = chosen_rect(placement.rcNormalPosition);
            placement.showCmd = IsIconic(hwnd) != FALSE ? SW_SHOWMINNOACTIVE : SW_SHOWNOACTIVATE;
            SetWindowPlacement(hwnd, &placement);
            SetWindowPos(hwnd,
                         nullptr,
                         0,
                         0,
                         0,
                         0,
                         SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                             SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }

        // Gives the window the borderless style and the monitor's rect, or, once borderless was
        // turned off, the style and placement the game had before.
        void refit(HWND hwnd) {
            g_refit_pending = false;
            if (!enabled()) {
                if (std::exchange(g_applied, false)) {
                    restore(hwnd);
                    logger::get()->info("NFSRivals BorderlessHook: window style given back");
                }
                return;
            }
            if (IsIconic(hwnd) != FALSE) {
                // Fitting a minimized window would move or restore it; wait for its restore.
                g_refit_pending = true;
                return;
            }
            if (!g_applied) {
                // The minimized and maximized states are put back by the placement; as style bits
                // they would only make the restored window claim a state it is not in.
                g_saved.style            = window_style(hwnd, GWL_STYLE) &
                                           ~(DWORD {WS_MINIMIZE} | DWORD {WS_MAXIMIZE});
                g_saved.ex_style         = window_style(hwnd, GWL_EXSTYLE);
                g_saved.placement.length = sizeof(WINDOWPLACEMENT);
                GetWindowPlacement(hwnd, &g_saved.placement);
            }
            g_applied            = true;
            const DWORD style    = (window_style(hwnd, GWL_STYLE) & ~k_frame_styles) |
                                   DWORD {WS_POPUP};
            const DWORD ex_style = window_style(hwnd, GWL_EXSTYLE) & ~k_frame_ex_styles;
            SetWindowLongPtrA(hwnd, GWL_STYLE, LONG_PTR {style});
            SetWindowLongPtrA(hwnd, GWL_EXSTYLE, LONG_PTR {ex_style});
            const RECT rect = monitor_rect(hwnd);
            SetWindowPos(hwnd,
                         nullptr,
                         rect.left,
                         rect.top,
                         rect.right - rect.left,
                         rect.bottom - rect.top,
                         SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            logger::get()->info("NFSRivals BorderlessHook: window fitted to {}x{} at ({}, {})",
                                rect.right - rect.left,
                                rect.bottom - rect.top,
                                rect.left,
                                rect.top);
        }

        // The game window's WndProc, before it handles a message; hwnd in rcx, message in edx,
        // wParam in r8, lParam in r9. Runs on the window's own thread.
        struct WindowMessage {
            [[maybe_unused]] static constexpr std::string_view name = "Borderless";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto *const hwnd = reinterpret_cast<HWND>(regs.rcx);
                if (g_hwnd == nullptr) {
                    if ((window_style(hwnd, GWL_STYLE) & DWORD {WS_CHILD}) != 0) {
                        return;
                    }
                    g_hwnd = hwnd;
                    g_posted_hwnd.store(hwnd, std::memory_order_relaxed);
                    PostMessageA(hwnd, g_refit_message, 0, 0);
                }
                if (hwnd != g_hwnd) {
                    return;
                }
                const auto message = static_cast<UINT>(regs.rdx);
                if (message == g_refit_message) {
                    refit(hwnd);
                    return;
                }
                if (g_refit_pending && message == WM_SIZE &&
                    static_cast<UINT>(regs.r8) != SIZE_MINIMIZED) {
                    g_refit_pending = false;
                    PostMessageA(hwnd, g_refit_message, 0, 0);
                }
                if (!g_applied || !enabled()) {
                    return;
                }
                switch (message) {
                    case WM_WINDOWPOSCHANGING:
                        pin(hwnd, regs.r9);
                        break;
                    case WM_STYLECHANGING:
                        strip_frame(regs.r8, regs.r9);
                        break;
                    case WM_DISPLAYCHANGE:
                        PostMessageA(hwnd, g_refit_message, 0, 0);
                        break;
                    default:
                        break;
                }
            }

            /// Where Windows puts a minimized window.
            static constexpr int k_minimized_position = -32000;

            // Keeps any move or resize of the window on the rect of a monitor, unless it is being
            // minimized: the one a pure move takes it to, so the window can still be moved
            // between monitors, and otherwise the one it is on.
            static void pin(HWND hwnd, std::uintptr_t lparam) {
                auto *const pos = reinterpret_cast<WINDOWPOS *>(lparam);
                if (IsIconic(hwnd) != FALSE || pos->x == k_minimized_position) {
                    return;
                }
                RECT current {};
                GetWindowRect(hwnd, &current);
                const int width  = current.right - current.left;
                const int height = current.bottom - current.top;
                RECT      rect {};
                if (borderless_follows_move((pos->flags & SWP_NOMOVE) != 0,
                                            (pos->flags & SWP_NOSIZE) != 0,
                                            pos->cx,
                                            pos->cy,
                                            width,
                                            height)) {
                    const RECT proposed {
                        .left   = pos->x,
                        .top    = pos->y,
                        .right  = pos->x + width,
                        .bottom = pos->y + height,
                    };
                    rect = monitor_rect(MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST));
                } else {
                    rect = monitor_rect(hwnd);
                }
                pos->x  = rect.left;
                pos->y  = rect.top;
                pos->cx = rect.right - rect.left;
                pos->cy = rect.bottom - rect.top;
                pos->flags &= ~static_cast<UINT>(SWP_NOMOVE | SWP_NOSIZE);
            }

            // Keeps a style change from putting the frame back.
            static void strip_frame(std::uintptr_t wparam, std::uintptr_t lparam) {
                auto *const styles = reinterpret_cast<STYLESTRUCT *>(lparam);
                if (static_cast<int>(wparam) == GWL_STYLE) {
                    styles->styleNew = (styles->styleNew & ~k_frame_styles) | DWORD {WS_POPUP};
                } else if (static_cast<int>(wparam) == GWL_EXSTYLE) {
                    styles->styleNew &= ~k_frame_ex_styles;
                }
            }
        };

        // Renderer's present, before it reads the display settings; renderer in rbx. Holds the
        // fullscreen setting off while borderless, so the renderer never enters exclusive mode.
        struct PresentStart {
            [[maybe_unused]] static constexpr std::string_view name = "Borderless";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto *const settings =
                    mem::start_lifetime_as<const fb::Renderer>(regs.rbx)->DisplaySettings;
                if (settings == nullptr) {
                    return;
                }
                g_display_settings.store(settings, std::memory_order_relaxed);
                // The menu's and Alt+Enter's choice counts even when it equals the forced value.
                if (const auto set = g_set_fullscreen.exchange(-1, std::memory_order_relaxed);
                    set >= 0) {
                    g_fullscreen.record(set != 0);
                }
                const bool on = enabled();
                // Each frame the renderer enters exclusive mode while Fullscreen is set and the
                // window is active, and leaves it otherwise. The options menu, Alt+Enter and the
                // profile load write it; it is saved to the profile.
                g_fullscreen.apply(settings->Fullscreen, on ? std::optional(false) : std::nullopt);
                std::int8_t game = -1;
                if (const auto seen = g_fullscreen.game()) {
                    game = *seen ? 1 : 0;
                }
                g_game_fullscreen.store(game, std::memory_order_relaxed);
                g_forcing.store(on, std::memory_order_relaxed);
            }
        };

        // Renderer's setFullscreen, before it writes the setting; the value in dl. The client's
        // fullscreen message and Alt+Enter set Fullscreen through it, so this sees the player's
        // choice even where the field does not change.
        struct SetFullscreen {
            [[maybe_unused]] static constexpr std::string_view name = "Borderless";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                g_set_fullscreen.store((regs.rdx & 0xFFU) != 0 ? 1 : 0, std::memory_order_relaxed);
            }
        };

        // Profile save, with the FullscreenEnabled value about to be written in r8b: the player's
        // own choice rather than the setting held off.
        struct SaveFullscreen {
            [[maybe_unused]] static constexpr std::string_view name = "Borderless";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_forcing.load(std::memory_order_relaxed) && (regs.r8 & 0xFFU) == 0 &&
                    g_game_fullscreen.load(std::memory_order_relaxed) == 1) {
                    regs.r8 = (regs.r8 & ~std::uintptr_t {0xFF}) | 1U;
                }
            }
        };

        // Makes the process DPI aware, so the window and its back buffer get the monitor's real
        // resolution on scaled Windows desktops. Only affects windows created afterwards.
        void make_dpi_aware() {
            auto *const user32 = GetModuleHandleW(L"user32.dll");
            auto *const set    = win32::module::proc<decltype(SetProcessDpiAwarenessContext)>(
                user32,
                "SetProcessDpiAwarenessContext");
            const bool aware = set != nullptr
                                   ? set(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) != FALSE
                                   : SetProcessDPIAware() != FALSE;
            logger::get()->info("NFSRivals BorderlessHook: DPI awareness {}",
                                aware ? "set" : "not set (already set, or the window exists)");
        }

        void post_refit() {
            auto *const hwnd = g_posted_hwnd.load(std::memory_order_relaxed);
            if (hwnd != nullptr) {
                PostMessageA(hwnd, g_refit_message, 0, 0);
            }
        }
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::BorderlessHook>::install(const Addrs &addrs) -> bool {
        namespace nr        = games::nfs::rivals;
        nr::g_refit_message = RegisterWindowMessageA("PatchFix.NFS.Rivals.BorderlessRefit");
        if (nr::g_refit_message == 0) {
            logger::get()->error("NFSRivals BorderlessHook: could not register the refit message");
            return false;
        }
        if (nr::enabled()) {
            nr::make_dpi_aware();
        }

        auto save = mem::hook::make<nr::SaveFullscreen>(addrs.profile_save_fullscreen.value());
        if (!save) {
            logger::get()->error("NFSRivals BorderlessHook: {}", save.error());
            return false;
        }
        auto present = mem::hook::make<nr::PresentStart>(addrs.renderer_present.value());
        if (!present) {
            logger::get()->error("NFSRivals BorderlessHook: {}", present.error());
            return false;
        }
        auto wndproc = mem::hook::make<nr::WindowMessage>(addrs.base_wndproc.value());
        if (!wndproc) {
            logger::get()->error("NFSRivals BorderlessHook: {}", wndproc.error());
            return false;
        }
        nr::g_save_hook    = std::move(*save);
        nr::g_present_hook = std::move(*present);
        nr::g_wndproc_hook = std::move(*wndproc);

        if (addrs.renderer_set_fullscreen) {
            if (auto set = mem::hook::make<nr::SetFullscreen>(*addrs.renderer_set_fullscreen)) {
                nr::g_set_fullscreen_hook = std::move(*set);
            } else {
                logger::get()->warn(
                    "NFSRivals BorderlessHook: setFullscreen hook failed ({}), turning "
                    "fullscreen off in the menu is not saved while borderless",
                    set.error());
            }
        } else {
            logger::get()->warn("NFSRivals BorderlessHook: setFullscreen not found, turning "
                                "fullscreen off in the menu is not saved while borderless");
        }

        logger::get()->info("NFSRivals BorderlessHook: installed (WndProc at 0x{:X})",
                            addrs.base_wndproc.value());
        return true;
    }

    void HookTraits<games::nfs::rivals::BorderlessHook>::on_reload(const Config & /*cfg*/) {
        games::nfs::rivals::post_refit();
    }

    void HookTraits<games::nfs::rivals::BorderlessHook>::on_disable() {
        games::nfs::rivals::post_refit();
    }
} // namespace hooks
