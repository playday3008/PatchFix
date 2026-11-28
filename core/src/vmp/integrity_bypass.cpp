#include "core/vmp/integrity_bypass.hpp"

#include <cstdint>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <stop_token>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <Windows.h>
#include <winternl.h>

#include <safetyhook/inline_hook.hpp>

#include "core/logger.hpp"

#include "core/mem/insn.hpp"
#include "core/win32/pe.hpp"

namespace vmp::integrity_bypass {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
    namespace {
        struct Sections {
            // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
            std::vector<win32::pe::Section>   vmp;
            std::optional<win32::pe::Section> text;
            // NOLINTEND(misc-non-private-member-variables-in-classes)

            [[nodiscard]] auto has_vmp() const -> bool { return !vmp.empty(); }

            [[nodiscard]] auto contains_vmp(std::uintptr_t addr) const -> bool {
                return std::ranges::any_of(vmp, [addr](const auto &s) -> bool {
                    return s.contains(addr);
                });
            }
        };

        auto find_sections(HMODULE hModule, std::string_view vmp_prefix) -> Sections {
            Sections result;
            for (auto &sec : win32::pe::sections(hModule)) {
                if (sec.name.starts_with(vmp_prefix)) {
                    result.vmp.push_back(std::move(sec));
                } else if (sec.name == ".text") {
                    result.text = std::move(sec);
                }
            }
            return result;
        }

        auto is_vmp_thread(LPTHREAD_START_ROUTINE start, const Sections &sections) -> bool {
            auto addr = reinterpret_cast<std::uintptr_t>(start);

            if (sections.contains_vmp(addr)) {
                return true;
            }

            MEMORY_BASIC_INFORMATION mbi {};
            if (VirtualQuery(reinterpret_cast<const void *>(addr), &mbi, sizeof(mbi)) == 0) {
                return false;
            }
            constexpr DWORD exec_mask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                        PAGE_EXECUTE_WRITECOPY;
            if ((mbi.Protect & exec_mask) == 0) {
                return false;
            }

            if (auto target = mem::insn::branch_target(addr)) {
                if (sections.contains_vmp(*target)) {
                    return true;
                }
            }

            return false;
        }

        std::atomic<bool> g_active {false};
        // Written once in install() before the inline hook is armed.
        // hk_create_thread can only run after the hook is live, and safetyhook's
        // InlineHook::create provides a full memory barrier, so this is safe.
        Sections               g_sections;
        safetyhook::InlineHook g_create_thread_hook;
        std::atomic<int>       g_blocked_count {0};

        // VMP's original param may leak,
        // but letting the integrity thread run would crash the process.
        auto WINAPI empty_thread(LPVOID /*param*/) -> DWORD {
            return 0;
        }

        auto WINAPI hk_create_thread(LPSECURITY_ATTRIBUTES  attrs,
                                     SIZE_T                 stack_size,
                                     LPTHREAD_START_ROUTINE start,
                                     LPVOID                 param,
                                     DWORD                  flags,
                                     LPDWORD                thread_id) -> HANDLE {
            if (is_vmp_thread(start, g_sections)) {
                auto addr = reinterpret_cast<std::uintptr_t>(start);
                logger::get()->info("[VMP] Blocked VMProtect thread at 0x{:X}", addr);
                start = &empty_thread;
                g_blocked_count.fetch_add(1, std::memory_order_relaxed);
            }
            return g_create_thread_hook
                .stdcall<HANDLE>(attrs, stack_size, start, param, flags, thread_id);
        }
    } // namespace
#pragma clang diagnostic pop

    auto active() -> bool {
        return g_active.load(std::memory_order_acquire);
    }

    auto install(HMODULE game_module, std::string_view vmp_section_prefix) -> bool {
        g_sections = find_sections(game_module, vmp_section_prefix);

        if (!g_sections.has_vmp()) {
            return false;
        }

        NtCurrentTeb()->ProcessEnvironmentBlock->BeingDebugged = 0;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wcast-function-type-strict"
        auto *ct = reinterpret_cast<decltype(CreateThread) *>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateThread"));
#pragma clang diagnostic pop

        if (ct == nullptr) {
            return false;
        }

        // Created disarmed: an armed hook would route CreateThread into
        // hk_create_thread before the result is moved into g_create_thread_hook,
        // and calling through a default-constructed hook returns a null HANDLE
        // without ever reaching the real CreateThread. Publish first, arm second.
        auto result = safetyhook::InlineHook::create(ct,
                                                     reinterpret_cast<void *>(&hk_create_thread),
                                                     safetyhook::InlineHook::StartDisabled);

        if (!result) {
            return false;
        }

        g_create_thread_hook = std::move(*result);

        if (!g_create_thread_hook.enable()) {
            g_create_thread_hook.reset();
            return false;
        }

        g_active.store(true, std::memory_order_release);
        return true;
    }

    void wait_for_unpack(const std::stop_token &stop) {
        if (!g_active.load(std::memory_order_acquire)) {
            return;
        }

        if (!g_sections.text.has_value()) {
            return;
        }
        const auto *text_byte =
            reinterpret_cast<volatile const std::uint8_t *>(g_sections.text->base);
        if (*text_byte != 0) {
            logger::get()->trace("[VMP] .text already unpacked");
            return;
        }

        logger::get()->trace("[VMP] Polling .text for unpack...");
        constexpr int timeout_seconds = 30;
        for (int i = 0; i < timeout_seconds * 100; ++i) {
            if (stop.stop_requested()) {
                logger::get()->warn("[VMP] Unpack wait cancelled");
                return;
            }
            if (*text_byte != 0) {
                logger::get()->info("[VMP] .text unpacked after ~{}ms", i * 10);
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        logger::get()->warn("[VMP] Unpack timeout after {}s", timeout_seconds);
    }

    void wait_for_integrity_thread(const std::stop_token &stop) {
        if (!g_active.load(std::memory_order_acquire)) {
            return;
        }

        constexpr int timeout_seconds = 30;
        for (int i = 0; i < timeout_seconds * 10; ++i) {
            if (stop.stop_requested()) {
                logger::get()->warn("[VMP] Integrity wait cancelled");
                return;
            }
            if (g_blocked_count.load(std::memory_order_relaxed) > 0) {
                logger::get()->info("[VMP] Integrity thread blocked after ~{}ms", i * 100);
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        logger::get()->warn("[VMP] No integrity thread caught after {}s", timeout_seconds);
    }

    void uninstall() {
        if (!g_active.load(std::memory_order_acquire)) {
            return;
        }

        g_create_thread_hook.reset();
        g_active.store(false, std::memory_order_release);
        logger::get()->info("[VMP] Hooks removed");
    }
} // namespace vmp::integrity_bypass
