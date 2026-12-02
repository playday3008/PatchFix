#include "games/ac/syndicate/hooks/language_unlock.hpp"

#include <cstddef>
#include <cstdint>

#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"

#include "games/ac/syndicate/language.hpp"
#include "games/ac/syndicate/registry.hpp"

namespace hooks {
    using games::ac::syndicate::LanguageMask;
    using games::ac::syndicate::k_all_audio;
    using games::ac::syndicate::k_all_menu;
    using games::ac::syndicate::k_all_subtitle;
    using games::ac::syndicate::Language;

    namespace {
        using Tag = games::ac::syndicate::LanguageUnlockHook;

        constexpr std::uintptr_t k_bf_write_fallback_offset = 0x121;
        constexpr LanguageMask   k_loctest_bit = util::bitfield::bit(Language::LocTest);

        // The hook erases the three RIP-relative stores at the site and replays
        // them in the callback: a RIP-relative instruction pins the trampoline
        // within +/-2 GB of the image, and that range can be fully reserved by
        // the time hooks install.
        constexpr std::size_t k_replayed_stores_size = 18;

        std::uint32_t *s_menu_bf_global     = nullptr;
        std::uint32_t *s_subtitle_bf_global = nullptr;
        std::uint32_t *s_audio_bf_global    = nullptr;
        // Third replayed store (`mov [rip+disp32], eax`), next to the menu bitfield.
        std::uint32_t *s_eax_store_global = nullptr;

        LanguageMask s_eff_menu     = 0;
        LanguageMask s_eff_subtitle = 0;
        LanguageMask s_eff_audio    = 0;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_bf_hook;
#pragma clang diagnostic pop

        struct LangBitfieldPatch {
            [[maybe_unused]] static constexpr std::string_view name = "LanguageUnlock/Bitfield";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                regs.rdi = s_eff_menu;
                regs.rsi = s_eff_subtitle;
                regs.rbx = s_eff_audio;

                replay(regs);
            }

            /// Replays the erased `mov [menu_bf], edi`, `mov [audio_bf], ebx` and
            /// `mov [rip+disp32], eax`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                *s_menu_bf_global   = static_cast<std::uint32_t>(regs.rdi);
                *s_audio_bf_global  = static_cast<std::uint32_t>(regs.rbx);
                *s_eax_store_global = static_cast<std::uint32_t>(regs.rax);
            }
        };
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        // on_reload intentionally absent: one-time binary patches applied at install time.
        logger::get()->trace("Syndicate LanguageUnlockHook: installing");

        const auto &cfg             = games::ac::syndicate::registry().config<Tag>();
        const bool  unlock_all      = cfg.unlock_all.get();
        const bool  include_loctest = cfg.include_loctest.get();

        if (!unlock_all) {
            logger::get()->info("Syndicate LanguageUnlockHook: UnlockAll=false, skipping");
            return true;
        }

        const LanguageMask loctest = include_loctest ? k_loctest_bit : 0;
        s_eff_menu                 = k_all_menu | loctest;
        s_eff_subtitle             = k_all_subtitle | loctest;
        s_eff_audio                = k_all_audio | loctest;

        if (include_loctest) {
            logger::get()->info("Syndicate LanguageUnlockHook: LocTest language included");
        }

        auto lang_setup    = addrs.lang_setup.value();
        auto lang_bf_write = addrs.lang_bf_write.value_or(lang_setup + k_bf_write_fallback_offset);

        logger::get()->trace("Syndicate LanguageUnlockHook: lang_setup=0x{:X} lang_bf_write=0x{:X}",
                             lang_setup,
                             lang_bf_write);

        s_menu_bf_global =
            reinterpret_cast<std::uint32_t *>(mem::insn::read_rel(lang_bf_write + 2));
        s_audio_bf_global =
            reinterpret_cast<std::uint32_t *>(mem::insn::read_rel(lang_bf_write + 8));
        s_eax_store_global =
            reinterpret_cast<std::uint32_t *>(mem::insn::read_rel(lang_bf_write + 0x0E));
        s_subtitle_bf_global =
            reinterpret_cast<std::uint32_t *>(mem::insn::read_rel(lang_bf_write + 0x18));

        logger::get()->trace(
            "Syndicate LanguageUnlockHook: menu_bf=0x{:X} subtitle_bf=0x{:X} audio_bf=0x{:X}",
            reinterpret_cast<std::uintptr_t>(s_menu_bf_global),
            reinterpret_cast<std::uintptr_t>(s_subtitle_bf_global),
            reinterpret_cast<std::uintptr_t>(s_audio_bf_global));

        *s_menu_bf_global     = s_eff_menu;
        *s_subtitle_bf_global = s_eff_subtitle;
        *s_audio_bf_global    = s_eff_audio;

        auto hook_result =
            mem::hook::make<LangBitfieldPatch>(lang_bf_write,
                                               lang_bf_write + k_replayed_stores_size);
        if (!hook_result) {
            logger::get()->error("Syndicate LanguageUnlockHook: hook failed: {}",
                                 hook_result.error());
            return false;
        }
        g_bf_hook = std::move(*hook_result);

        logger::get()->trace("Syndicate LanguageUnlockHook: installed");
        return true;
    }
} // namespace hooks
