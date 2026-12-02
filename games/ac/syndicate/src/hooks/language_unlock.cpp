#include "games/ac/syndicate/hooks/language_unlock.hpp"

#include <cstdint>

#include "core/logger.hpp"

#include "core/mem/insn.hpp"

#include "games/ac/syndicate/language.hpp"
#include "games/ac/syndicate/registry.hpp"
#include "games/ac/syndicate/structs.hpp"

namespace hooks {
    using games::ac::syndicate::Language;
    using games::ac::syndicate::LanguageAvailability;
    using games::ac::syndicate::LanguageMask;
    using games::ac::syndicate::k_all_audio;
    using games::ac::syndicate::k_all_menu;
    using games::ac::syndicate::k_all_subtitle;

    namespace {
        using Tag = games::ac::syndicate::LanguageUnlockHook;

        template<typename T>
        auto global_at(std::uintptr_t disp_addr) -> T * {
            return reinterpret_cast<T *>(mem::insn::read_rel(disp_addr));
        }
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        // on_reload intentionally absent: the masks are widened once, at install.
        logger::get()->trace("Syndicate LanguageUnlockHook: installing");

        const auto &cfg = games::ac::syndicate::registry().config<Tag>();
        if (!cfg.unlock_all.get()) {
            logger::get()->info("Syndicate LanguageUnlockHook: UnlockAll=false, skipping");
            return true;
        }

        auto *menu     = global_at<LanguageAvailability>(addrs.menu_languages.value());
        auto *audio    = global_at<LanguageAvailability>(addrs.audio_languages.value());
        auto *subtitle = global_at<LanguageAvailability>(addrs.subtitle_languages.value());

        // The game loads its languages at startup, before this runs. The fallback writes English
        // and every shipped `localization.lang` has a non-empty menu mask.
        logger::get()->info("Syndicate LanguageUnlockHook: loaded menu languages 0x{:X}, "
                            "subtitles 0x{:X}, audio 0x{:X}",
                            menu->available,
                            subtitle->available,
                            audio->available);
        if (menu->available == 0) {
            logger::get()->warn("Syndicate LanguageUnlockHook: languages not loaded yet, skipping");
            return true;
        }

        const LanguageMask loctest =
            cfg.include_loctest.get() ? util::bitfield::bit(Language::LocTest) : 0;
        if (loctest != 0) {
            logger::get()->info("Syndicate LanguageUnlockHook: LocTest language included");
        }
        menu->available |= k_all_menu | loctest;
        subtitle->available |= k_all_subtitle | loctest;
        audio->available |= k_all_audio | loctest;

        logger::get()->trace("Syndicate LanguageUnlockHook: installed");
        return true;
    }
} // namespace hooks
