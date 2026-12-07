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
        std::uintptr_t        s_save_language  = 0;       ///< Optional.

        /// Written by `install`, which finishes before the INI watcher starts. `s_applied` means
        /// the language masks were loaded.
        bool     s_applied        = false;
        Language s_current        = Language::None;
        bool     s_warned_restart = false;

        template<typename T>
        auto global_at(std::uintptr_t disp_addr) -> T * {
            return reinterpret_cast<T *>(mem::insn::read_rel(disp_addr));
        }

        /// Switches the UI language, saves it as the game's own, and reloads the UI strings if
        /// they are loaded. Text already on screen changes on the next load.
        void set_ui_language(Language lang) {
            const auto index = std::to_underlying(lang);
            // The game resets a UI language missing from the mask to the fallback.
            s_menu_languages->available |= util::bitfield::bit(lang);
            // The install language also selects the font set and the subtitle list.
            *s_language_index = index;
            *s_ui_language    = index;
            s_current         = lang;

            // The options screen saves the install language only when the player applies a
            // change, so without this a later `None` would load whichever override it saw last.
            if (s_save_language != 0) {
                mem::invoke<void(std::uint32_t)>(s_save_language, index);
            }

            auto *manager = s_loc_manager != nullptr ? *s_loc_manager : nullptr;
            if (manager != nullptr && s_reload_slot != 0) {
                // Safe off the game thread: the callee locks the manager, swaps the tables under
                // refcounts and defers freeing the old ones.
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
        if (lang == s_current) {
            return;
        }
        if (!s_applied) {
            if (!s_warned_restart) {
                s_warned_restart = true;
                logger::get()->warn("LanguageUnlockHook: UILanguage changed, but the language "
                                    "tables were not loaded at launch; restart the game to apply");
            }
            return;
        }
        if (lang == Language::None) {
            // The current language is saved already, so `None` keeps it.
            s_current = lang;
            return;
        }
        set_ui_language(lang);
    }

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("LanguageUnlockHook: installing");

        const auto &cfg        = games::ac::rogue::registry().config<Tag>();
        const bool  unlock_all = cfg.unlock_all.get();
        const auto  lang       = cfg.ui_language.get();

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
        if (addrs.save_language_call) {
            s_save_language = mem::insn::branch_target(*addrs.save_language_call).value_or(0);
        }
        if (s_save_language == 0) {
            logger::get()->info("LanguageUnlockHook: language save not found, UILanguage applies "
                                "to this launch only");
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
        s_applied = true;

        if (!unlock_all && lang == Language::None) {
            logger::get()->info("LanguageUnlockHook: nothing enabled, skipping");
            return true;
        }

        const auto stock = s_menu_languages->available;
        if (unlock_all) {
            s_menu_languages->available |= k_all_menu;
            audio_languages->available |= k_all_audio;
        }
        if (lang != Language::None) {
            set_ui_language(lang);
        } else if (const auto saved = *s_language_index;
                   saved != *s_ui_language && saved != 0 &&
                   saved <= std::to_underlying(Language::LocTest) &&
                   !util::bitfield::has(stock, static_cast<Language>(saved))) {
            // The game read the saved language into `g_languageIndex` but reset `g_uiLanguage`
            // to the fallback, as the stock mask lacked it. The widened mask has it now.
            logger::get()->info("LanguageUnlockHook: restoring saved UI language {}", saved);
            set_ui_language(static_cast<Language>(saved));
            // Still `None` as configured, so other INI edits do not count as a switch.
            s_current = Language::None;
        }

        logger::get()->trace("LanguageUnlockHook: installed");
        return true;
    }
} // namespace hooks
