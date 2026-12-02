#include "games/ac/rogue/hooks/language_unlock.hpp"

#include <cstddef>
#include <cstdint>

#include <utility>

#include "core/logger.hpp"

#include "core/mem/call.hpp"
#include "core/mem/insn.hpp"

#include "games/ac/rogue/language.hpp"
#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

namespace hooks {
    using games::ac::rogue::Language;
    using games::ac::rogue::LanguageAvailability;
    using games::ac::rogue::LocalizationManager;
    using games::ac::rogue::LocSlot;
    using games::ac::rogue::k_all_menu;
    using games::ac::rogue::k_all_audio;

    namespace {
        using Tag = games::ac::rogue::LanguageUnlockHook;

        /// `GetLanguage` is `mov eax, [rip+disp32]; ret`: opcode and ModRM, then the disp32.
        constexpr std::size_t k_disp_offset = 2;

        LanguageAvailability *s_menu_languages = nullptr;
        std::uint32_t        *s_ui_language    = nullptr; ///< `g_uiLanguage`
        std::uint32_t        *s_language_index = nullptr; ///< `g_languageIndex`
        LocalizationManager **s_loc_manager    = nullptr; ///< Optional.
        std::uintptr_t        s_reload_slot    = 0;       ///< Optional.

        /// Written by `install`, which finishes before the INI watcher starts.
        bool     s_applied = false;
        Language s_current = Language::None;

        template<typename T>
        auto global_at(std::uintptr_t disp_addr) -> T * {
            return reinterpret_cast<T *>(mem::insn::read_rel(disp_addr));
        }

        /// Switches the UI language. With `reload`, also reloads the UI strings; text already on
        /// screen changes on the next load.
        void set_ui_language(Language lang, bool reload) {
            const auto index = std::to_underlying(lang);
            // The game resets a UI language missing from the mask to the fallback.
            s_menu_languages->available |= util::bitfield::bit(lang);
            // The install language also selects the font set and the subtitle list.
            *s_language_index = index;
            *s_ui_language    = index;
            s_current         = lang;

            auto *manager = s_loc_manager != nullptr ? *s_loc_manager : nullptr;
            if (reload && manager != nullptr && s_reload_slot != 0) {
                for (const auto slot : {LocSlot::ui, LocSlot::ui_secondary}) {
                    mem::invoke<void(LocalizationManager *, LocSlot, std::uint32_t, bool)>(
                        s_reload_slot,
                        manager,
                        slot,
                        index,
                        false);
                }
            }
            logger::get()->info("LanguageUnlockHook: UI language set to {}", index);
        }
    } // namespace

    void HookTraits<Tag>::on_reload(const Config &cfg) {
        const auto lang = cfg.ui_language.get();
        if (!s_applied || lang == s_current) {
            return;
        }
        if (lang == Language::None) {
            logger::get()->warn(
                "LanguageUnlockHook: cannot revert to the default language at runtime, restart "
                "required");
            return;
        }
        set_ui_language(lang, true);
    }

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("LanguageUnlockHook: installing");

        const auto &cfg        = games::ac::rogue::registry().config<Tag>();
        const bool  unlock_all = cfg.unlock_all.get();
        const auto  lang       = cfg.ui_language.get();
        if (!unlock_all && lang == Language::None) {
            logger::get()->info("LanguageUnlockHook: nothing enabled, skipping");
            return true;
        }

        const auto get_language = mem::insn::branch_target(addrs.get_ui_language_call.value());
        if (!get_language) {
            logger::get()->error("LanguageUnlockHook: no call to GetLanguage");
            return false;
        }
        s_ui_language         = global_at<std::uint32_t>(*get_language + k_disp_offset);
        s_menu_languages      = global_at<LanguageAvailability>(addrs.menu_languages.value());
        s_language_index      = global_at<std::uint32_t>(addrs.language_index.value());
        auto *audio_languages = global_at<LanguageAvailability>(addrs.audio_languages.value());
        if (addrs.loc_manager && addrs.loc_reload_call) {
            s_loc_manager = global_at<LocalizationManager *>(*addrs.loc_manager);
            s_reload_slot = mem::insn::branch_target(*addrs.loc_reload_call).value_or(0);
        }
        if (s_reload_slot == 0) {
            logger::get()->info(
                "LanguageUnlockHook: string reload not found, runtime switching unavailable");
        }

        // The game loads its languages at startup, before this runs. Both load paths write a
        // non-empty mask over the zero the image starts with. `GetGameId`, which derives the SKU
        // from the UI mask, has run by then too, so widening cannot change the reported region.
        logger::get()->info("LanguageUnlockHook: loaded menu languages 0x{:X}, audio 0x{:X}",
                            s_menu_languages->available,
                            audio_languages->available);
        if (s_menu_languages->available == 0) {
            logger::get()->warn("LanguageUnlockHook: languages not loaded yet, skipping");
            return true;
        }

        if (unlock_all) {
            s_menu_languages->available |= k_all_menu;
            audio_languages->available |= k_all_audio;
        }
        // The game builds its strings from these globals later, so no reload is needed here,
        // and none may run off the game thread while it is still loading.
        if (lang != Language::None) {
            set_ui_language(lang, false);
        }
        s_applied = true;

        logger::get()->trace("LanguageUnlockHook: installed");
        return true;
    }
} // namespace hooks
